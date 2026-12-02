#include "framelink_trace.hpp"
// framelink Android backend. See framelink.h.
//
// The consumer allocates the ring as AHardwareBuffers and hands each one to
// the producer with AHardwareBuffer_sendHandleToUnixSocket - Android's blessed
// way to move a buffer between processes without Binder. Nothing is copied
// afterwards: the buffer the producer draws into is the exact allocation the
// consumer samples, the same guarantee every other backend makes.
//
// DIFFERENCES FROM THE LINUX BACKEND, all platform-driven:
//
// 1. Native AHB formats differ from public CPU views. BGRA maps through an
//    RGBA swizzle and NV12 through YUV420 plane normalization. GPU callers
//    must query the AHB native/external format rather than assuming bytes.
//
// 2. flImageMap/flImageUnmap are AHardwareBuffer_lock/unlock, and the unlock
//    is a CACHE BOUNDARY: CPU writes are not guaranteed visible to the GPU
//    until the buffer is unlocked. flSubmit/flEndSubmit therefore unmap
//    automatically if the producer left the buffer mapped - forgetting the
//    unlock must cost nothing, because the failure it causes (stale tiles on
//    some devices, none on others) is the worst kind to debug.
//
// 3. The producer is SINGLE-READER by construction. The Linux backend runs a
//    background thread for FrameReleased messages; here that thread would
//    race AHardwareBuffer_recvHandleFromUnixSocket - which does its own
//    recvmsg - and eat buffer handles off the socket. All producer-side
//    receives happen on the caller's thread instead: flAcquireBuffer drains
//    release messages non-blocking, flRequestGeometry reads until its RingDesc
//    arrives, processing releases inline. One channel, one calling thread -
//    which is how every producer is written anyway.
//
// Sync matches Linux: completion FDs via framelink_sync_fd.h. flSubmit means "I have finished
// writing" - true for a CPU producer (the auto-unlock flushes), and a GPU
// producer must have flushed. Slot recycling is monotonic (value V frees every
// submit <= V), the lesson the Linux backend learned from a bursty decoder.

#define FL_EXPORTS
#include "framelink.h"
#include "framelink_memory.h"
#include "fl_read_ledger.hpp"
#include "fl_buffer_refs.hpp"
#include "fl_arrival.hpp"
#include "fl_nv21.h"
#include <dlfcn.h>
#include "framelink_sync_fd.h"
#include "fl_sync_fd.hpp"
#include "fl_pending.hpp"
#include "fl_credit.hpp"
#include "framelink_ahb.h"

#ifdef __ANDROID__

#include <android/hardware_buffer.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "fl_ipc.h"
#include "fl_log.h"
#include "fl_protocol.h"
#include "fl_metadata.hpp"

struct flImage {
    AHardwareBuffer* ahb = nullptr;
    void* mapped = nullptr;
    void* nativeMapped = nullptr;
    uint64_t strideBytes = 0;
    flFormat format = FL_FORMAT_RGBA8;
    AHardwareBuffer_Planes lockedPlanes{};
    std::vector<uint8_t> nv12;
    bool nativeNv12 = false;
    uint32_t width = 0, height = 0;
};

struct LeaseCompletion {
    uint64_t token=0;
    uint64_t ordinal=0; // per-process completion count, for test fault injection
    int fd=-1;
    ~LeaseCompletion() { if(fd>=0)close(fd); }
};

struct flChannel {
    bool isConsumer = false;
    bool externalPool = false;
    bool delegated = false;
    int interruptFd = -1; // stable owning dup; shutdown wakes delegated handshake/pump
    std::string name;
    flChannelInfo info{};
    uint32_t flags = 0;
    uint32_t peerFeatures=0;
    fl::BufferReferences bufferReferences;
    flFrameMetadata slotMetadata[FL_MAX_POOL_SIZE]{};
    flFrameMetadata heldMetadata{};

    std::vector<flImage*> images;
    fl::SyncFds sync;
    uint32_t submittingSlot = UINT32_MAX; // exactly one begin/end transaction
    uint64_t submittingValue = 0;
    uint64_t readyValue = 0;

    // consumer
    fl::Channel peer;
    std::thread accept;
    std::atomic<bool> stop{false};
    std::atomic<bool> peerGone{false};
    // A fence completed with an error or the device reports removed (decision 13).
    // Sticky: every later frame or lease call returns FL_DEVICE_LOST.
    std::atomic<bool> deviceLost{false};
    std::mutex pendingMutex;
    fl::PendingFrames pending; // announced, not yet acquired
    fl::ConsumerCredit credit; // decision 16: opt-in producer credit
    fl::ReadLedger readers;
    std::array<LeaseCompletion,fl::ReadLedger::MaxReaders> leaseCompletions;
    bool frameHeld = false;
    uint64_t heldReady = 0;
    uint64_t retiredValue = 0; // completed consumer GPU reads; protects geometry changes
    // Live consumer-pool snapshots of this channel. While nonzero the ring is
    // pinned: no producer attach, no reallocation. Shared so a snapshot that
    // outlives the channel can still release its pin safely.
    std::shared_ptr<std::atomic<uint32_t>> poolPins = std::make_shared<std::atomic<uint32_t>>(0);
    uint32_t heldSlot = 0;
    uint64_t heldArrival=0;
    uint64_t sequence = 0;

    // producer (single-reader: no mutex needed, one calling thread by contract)
    fl::Channel link;
    fl::ProducerCredit producerCredit; // decision 16: bounded by the consumer's unread queue when required
    std::vector<uint64_t> slotSubmitValue; // last submit counter per slot
    uint64_t consumedValue = 0;            // everything <= this is free
};

namespace {

uint32_t ahbFormatFor(flFormat f) {
    return (f == FL_FORMAT_RGBA8 || f == FL_FORMAT_BGRA8) ? AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM :
           f == FL_FORMAT_RGB10A2 ? AHARDWAREBUFFER_FORMAT_R10G10B10A2_UNORM :
           f == FL_FORMAT_NV12 ? AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420 : 0;
}

// FL_MAP_CPU rings exist for CPU readers (and CPU writers). Allocation usage,
// not lock usage, selects the CPU mapping: on a Mali/MT6768 gralloc,
// CPU_READ_RARELY gives an uncached mapping (about 650 MB/s reads at 1080p
// RGBA) and CPU_READ_OFTEN a cached one (about 4 GB/s; docs/m6/cpu-path/
// cpu-consumer-20261118). Prefer the cached read hint; a device that does not
// support it for this description keeps the previous hint. Pixel contents and
// the lock/unlock coherency contract are unchanged.
uint64_t cpuRingUsage(AHardwareBuffer_Desc desc) {
    desc.usage |= AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    if (AHardwareBuffer_isSupported(&desc)) return AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    return AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_CPU_READ_RARELY;
}

void freeImage(flImage* img) {
    flImageUnmap(img);
    if (img->ahb) AHardwareBuffer_release(img->ahb);
    delete img;
}

flResult adoptRing(flChannel* ch, AHardwareBuffer* const* images, uint32_t count) {
    using GetId=int(*)(const AHardwareBuffer*,uint64_t*);
    auto getId=reinterpret_cast<GetId>(dlsym(RTLD_DEFAULT,"AHardwareBuffer_getId"));
    if(!getId)return FL_FORMAT_UNSUPPORTED;
    std::vector<uint64_t> ids;
    for(uint32_t i=0;i<count;i++) {
        if(!images[i])return FL_INVALID;
        uint64_t id=0;if(getId(images[i],&id))return FL_INVALID;
        for(auto previous:ids)if(previous==id)return FL_INVALID;
        AHardwareBuffer_Desc d{};AHardwareBuffer_describe(images[i],&d);
        if(d.width!=ch->info.width || d.height!=ch->info.height || d.layers!=1 ||
           d.format!=ahbFormatFor(ch->info.format))return FL_FORMAT_UNSUPPORTED;
        if((ch->flags & FL_GPU_RENDER) && !(d.usage & AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT))return FL_FORMAT_UNSUPPORTED;
        if((ch->flags & FL_MAP_CPU) && (!(d.usage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK) ||
           !(d.usage & AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK)))return FL_FORMAT_UNSUPPORTED;
        auto* image=new flImage();AHardwareBuffer_acquire(images[i]);image->ahb=images[i];
        image->format=ch->info.format;image->width=d.width;image->height=d.height;
        image->strideBytes=ch->info.format==FL_FORMAT_NV12?d.width:uint64_t(d.stride)*4;
        ch->images.push_back(image);ids.push_back(id);
    }
    ++ch->info.generation;
    return FL_OK;
}

// Allocate (or re-allocate) the ring.
bool reallocRing(flChannel* ch, uint32_t w, uint32_t h, uint32_t poolSize) {
    std::vector<flImage*> fresh; // preserve the old ring if allocation fails
    AHardwareBuffer_Desc desc{};
    desc.width = w;
    desc.height = h;
    desc.layers = 1;
    desc.format = ahbFormatFor(ch->info.format);
    desc.usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
    if(ch->flags & FL_GPU_RENDER)desc.usage |= AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT;
    if (ch->flags & FL_MAP_CPU)
        desc.usage |= cpuRingUsage(desc);
    for (uint32_t i = 0; i < poolSize; ++i) {
        auto* img = new flImage();
        if (AHardwareBuffer_allocate(&desc, &img->ahb) != 0 || !img->ahb) {
            delete img;
            for(auto* old:fresh)freeImage(old);
            return false;
        }
        AHardwareBuffer_Desc got{};
        AHardwareBuffer_describe(img->ahb, &got);
        img->format = ch->info.format;
        img->width = w; img->height = h;
        img->strideBytes = img->format == FL_FORMAT_NV12 ? w : (uint64_t)got.stride * 4;
        fresh.push_back(img);
    }
    for(auto* old:ch->images)freeImage(old);
    ch->images=std::move(fresh);
    ch->info.width=w;ch->info.height=h;++ch->info.generation;
    ch->readers.resetEpoch();ch->heldReady=ch->retiredValue=0;ch->sync.clear();
    return true;
}

// Hand the current ring to a producer: the RingDesc first (payload only), then
// each buffer through the platform's own handle-passing call. The stride
// travels in the desc so flImageMap agrees on both sides without a re-describe.
bool handOverRing(flChannel* ch, fl::Channel& link) {
    fl::RingDescMsg rd{};
    rd.generation = ch->info.generation;
    rd.width = ch->info.width;
    rd.height = ch->info.height;
    rd.format = (uint32_t)ch->info.format;
    rd.poolSize = (uint32_t)ch->images.size();
    for (size_t i = 0; i < ch->images.size(); ++i) rd.stride[i] = ch->images[i]->strideBytes;
    if (!link.send(fl::MsgType::RingDesc, rd)) return false;
    for (flImage* img : ch->images)
        if (AHardwareBuffer_sendHandleToUnixSocket(img->ahb, link.pollFd()) != 0) {
            FL_LOG_ERR("framelink: AHardwareBuffer_sendHandleToUnixSocket failed");
            return false;
        }
    return true;
}

// Producer: adopt a ring - the counterpart of handOverRing, on the SAME thread
// that received the RingDesc (single-reader; see the file header).
flResult importRing(flChannel* ch, const fl::RingDescMsg* rd) {
    if(!rd || !rd->generation || !rd->poolSize || rd->poolSize>fl::kMaxPool ||
       !rd->width || !rd->height || rd->width>8192 || rd->height>8192 ||
       !ahbFormatFor((flFormat)rd->format) ||
       (rd->format==FL_FORMAT_NV12 && ((rd->width|rd->height)&1)))return FL_INVALID;
    if(rd->generation==ch->info.generation && !ch->images.empty()) {
        // Refused resize: drain duplicated native handles, retain slot/fence
        // counters and outstanding ownership rather than resetting the ring.
        for(uint32_t i=0;i<rd->poolSize;i++) {
            AHardwareBuffer* duplicate=nullptr;
            if(AHardwareBuffer_recvHandleFromUnixSocket(ch->link.pollFd(),&duplicate)!=0 || !duplicate)
                return FL_DISCONNECTED;
            AHardwareBuffer_release(duplicate);
        }
        return FL_OK;
    }
    ch->sync.clear();
    for (flImage* img : ch->images) freeImage(img);
    ch->images.clear();
    for (uint32_t i = 0; i < rd->poolSize; ++i) {
        auto* img = new flImage();
        if (AHardwareBuffer_recvHandleFromUnixSocket(ch->link.pollFd(), &img->ahb) != 0 ||
            !img->ahb) {
            delete img;
            FL_LOG_ERR("framelink: AHardwareBuffer_recvHandleFromUnixSocket failed");
            return FL_DISCONNECTED;
        }
        AHardwareBuffer_Desc native{};AHardwareBuffer_describe(img->ahb,&native);
        if(native.width!=rd->width || native.height!=rd->height || native.layers!=1 ||
           native.format!=ahbFormatFor((flFormat)rd->format) ||
           rd->stride[i]!=(rd->format==FL_FORMAT_NV12 ? rd->width : uint64_t(native.stride)*4)) {
            freeImage(img);return FL_INVALID;
        }
        img->strideBytes = rd->stride[i];
        img->format = (flFormat)rd->format;
        img->width = rd->width; img->height = rd->height;
        ch->images.push_back(img);
    }
    ch->slotSubmitValue.assign(rd->poolSize, 0);
    ch->consumedValue = 0;
    ch->readyValue = 0;
    ch->producerCredit.reset(); // the consumer resets its taken value with the ring
    ch->info.generation = rd->generation;
    ch->info.width = rd->width;
    ch->info.height = rd->height;
    ch->info.format = (flFormat)rd->format;
    ch->info.poolSize = rd->poolSize;
    return FL_OK;
}

// Producer: apply one already-received control message. Called from whichever
// producer entry point happened to be reading the socket.
void applyRelease(flChannel* ch, const fl::Message& msg) {
    if (msg.type == fl::MsgType::FrameTaken) {
        if (msg.payload.size() == sizeof(fl::FrameTakenMsg)) ch->producerCredit.apply(*msg.as<fl::FrameTakenMsg>());
        for (int fd : msg.fds) close(fd);
        return;
    }
    if (msg.type != fl::MsgType::FrameReleased) return;
    const auto* fr = msg.as<fl::FrameReadyMsg>();
    if (!fr) return;
    // Monotonic: releasing value V frees the skipped frames before V too.
    ch->sync.releases.push_back({fr->readyValue,msg.fds.empty()?-1:msg.fds[0]});
    for(size_t i=1;i<msg.fds.size();i++)close(msg.fds[i]);
    ch->sync.advance(ch->consumedValue);
}

// Producer: drain any queued control messages without blocking.
void drainProducerMessages(flChannel* ch) {
    for (;;) {
        pollfd pfd{ch->link.pollFd(), POLLIN, 0};
        if (poll(&pfd, 1, 0) <= 0 || !(pfd.revents & (POLLIN | POLLHUP | POLLERR))) return;
        auto msg = ch->link.recv();
        if (!msg) return;
        applyRelease(ch, *msg);
    }
}

// Consumer: publish producer credit (fl_credit.hpp) on the producer's socket.
// pendingMutex held; peer is the attached producer.
bool publishCredit(flChannel* ch, const fl::FrameTakenMsg& m) {
    return !ch->peer.connected() || ch->peer.send(fl::MsgType::FrameTaken, m);
}
bool creditPeerAttached(flChannel* ch) { return ch->peer.connected(); }
bool sendCredit(flChannel* ch, bool force) {
    fl::FrameTakenMsg m{};
    return !fl::creditDue(ch, force, m) || publishCredit(ch, m);
}

void acceptLoop(flChannel* ch, fl::Channel delegated) {
    struct Gone {flChannel* ch;~Gone(){ch->peerGone=true;}} gone{ch};
    // One listener for the channel's whole life - FL_BUSY depends on it (the
    // Linux backend's lesson; see fl::Listener).
    fl::Listener lst;
    if(!ch->delegated)lst=fl::Listener::create(ch->name);
    if (!ch->delegated && !lst.valid()) {
        FL_LOG_ERR("framelink: cannot listen on '%s'", ch->name.c_str());
        return;
    }
    while (!ch->stop.load()) {
        fl::Channel link = ch->delegated ? std::move(delegated) : lst.accept();
        if (ch->stop.load()) return;
        if (!link.connected()) {if(ch->delegated)return;continue;}

        fl::HelloMsg hello{};
        hello.version = FL_VERSION;
        {std::lock_guard<std::mutex> hold(ch->pendingMutex);hello._pad=fl::localFeatures(ch->flags,ch->credit.enabled);}
        hello.pid = (uint32_t)getpid();
        if (!link.send(fl::MsgType::Hello, hello)) continue;
        auto peer = link.recv();
        const auto* ph = peer && peer->type==fl::MsgType::Hello && peer->payload.size()==sizeof(fl::HelloMsg) ? peer->as<fl::HelloMsg>() : nullptr;
        if(peer && !peer->fds.empty()) {
            for(int fd:peer->fds)close(fd);
            continue;
        }
        if (!ph || ph->version != FL_VERSION || !fl::compatibleFeatures(hello._pad,ph->_pad)) {
            FL_LOG_ERR("framelink: refusing producer - speaks version %u, we speak %u",
                       ph ? ph->version : 0u, (unsigned)FL_VERSION);
            continue;
        }

        {
            std::lock_guard<std::mutex> hold(ch->pendingMutex);
            ch->sync.advance(ch->retiredValue);
            if(ch->poolPins->load() || !ch->readers.empty() || ch->frameHeld || ch->retiredValue<ch->heldReady || !ch->pending.all([](const fl::PendingFrame& f){return fl::fenceReady(f.fence);})) {
                link.send(fl::MsgType::Busy);
                continue;
            }
            // A new producer starts its timeline at one. Old release values
            // must never authorize reuse on the replacement timeline.
            ch->pending.resetTimeline();ch->credit.reset();ch->sync.clear();
            ch->readers.resetEpoch();ch->heldReady=ch->retiredValue=0;ch->peerFeatures=ph->_pad;
            ++ch->info.generation;
            if (!handOverRing(ch, link)) continue;
            // Credit goes on the new link directly: peer is not set yet.
            if(ch->credit.enabled){fl::FrameTakenMsg m{};m.depth=ch->pending.depth();if(!link.send(fl::MsgType::FrameTaken,m))continue;}
        }

        ch->peerGone = false;
        FL_LOG("framelink: producer pid %u attached to '%s'", link.peerPid(), ch->name.c_str());
        {
            std::lock_guard<std::mutex> hold(ch->pendingMutex);
            ch->peer = std::move(link);
        }

        for (;;) {
            // The producer AND the listener: extras get Busy NOW, not when the
            // current producer next sends.
            pollfd fds[2] = {{ch->peer.pollFd(), POLLIN, 0}, {lst.pollFd(), POLLIN, 0}};
            if (poll(fds, 2, -1) < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (ch->stop.load()) return;
            if (fds[1].revents & POLLIN) {
                fl::Channel extra = lst.accept();
                if (extra.connected()) extra.send(fl::MsgType::Busy);
            }
            if (!(fds[0].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            auto msg = ch->peer.recv();
            if (!msg || msg->type == fl::MsgType::Bye) break;
            if (msg->type == fl::MsgType::RequestGeometry) {
                const auto* g = msg->as<fl::GeometryMsg>();
                std::lock_guard<std::mutex> geometryLock(ch->pendingMutex);
                ch->sync.advance(ch->retiredValue);
                // A snapshot pins the pool: answer with the current ring, like a busy one.
                if (ch->poolPins->load() || ch->frameHeld || ch->retiredValue < ch->heldReady) { if (!handOverRing(ch, ch->peer)) break; continue; }
                if (!ch->externalPool && g && g->width && g->height && g->width <= 8192 && g->height <= 8192 &&
                    (g->format == (uint32_t)ch->info.format) &&
                    (ch->info.format != FL_FORMAT_NV12 || !((g->width | g->height) & 1)) &&
                    (g->width != ch->info.width || g->height != ch->info.height)) {
                    ch->pending.clear(); // stale: the old ring is going away
                    const uint32_t pool = (uint32_t)ch->images.size();
                    if (!reallocRing(ch, g->width, g->height, pool)) {
                        FL_LOG_ERR("framelink: reallocation to %ux%u failed", g->width,
                                   g->height);
                        // Same ring and timeline: the cleared frames count as taken.
                        if(!handOverRing(ch,ch->peer)||!sendCredit(ch,true))break;
                        continue;
                    }
                    FL_LOG("framelink: '%s' reallocated to %ux%u at the producer's request",
                           ch->name.c_str(), g->width, g->height);
                    // A new ring restarts the producer's ready values.
                    ch->pending.resetTimeline();ch->credit.reset();
                    if (!handOverRing(ch, ch->peer) || !sendCredit(ch, true)) break;
                    continue;
                }
                if (!handOverRing(ch, ch->peer)) break;
                continue;
            }
            if (msg->type != fl::MsgType::FrameReady && msg->type!=fl::MsgType::FrameReadyMetadata) continue;
            flFrameMetadata metadata{};
            const auto* fr=fl::decodeFrame(*msg,(ch->flags&FL_REQUIRE_FRAME_METADATA)!=0,metadata);
            if(!fr || fr->slot>=ch->images.size()){for(int fd:msg->fds)close(fd);break;}
            std::lock_guard<std::mutex> hold(ch->pendingMutex);
            // Oldest-first, bounded by flSetReceiveQueue (default 1: latest-frame-
            // wins). A full queue replaces its oldest frame; a slow consumer must
            // never stall the producer.
            if(fltrace::enabled())fltrace::record({"ipc.frame_received",fltrace::clockNs(),0,
                fltrace::id(ch->name.c_str()),ch->sequence+1,fr->readyValue,fr->slot,fr->ptsNs,ch->pending.size()==ch->pending.depth()?1:0});
            fl::PendingFrame frame;
            frame.slot=fr->slot;frame.ready=fr->readyValue;frame.pts=fr->ptsNs;frame.metadata=metadata;
            frame.sequence=++ch->sequence;
            frame.fence=msg->fds.empty()?-1:msg->fds[0];
            for(size_t i=1;i<msg->fds.size();i++)close(msg->fds[i]);
            if(ch->flags & FL_TRACK_ARRIVAL)frame.arrival=fl::arrivalNowNs();
            ch->pending.push(frame);
            if(!sendCredit(ch,false))break; // a replaced frame is discarded: credit moves
        }
        ch->peerGone = true;
        if (ch->stop.load() || ch->delegated) return;
    }
}

} // namespace

extern "C" {

FL_API const char* flResultString(flResult r) {
    switch (r) {
        case FL_OK: return "ok";
        case FL_TIMEOUT: return "timeout";
        case FL_DISCONNECTED: return "peer disconnected";
        case FL_VERSION_MISMATCH: return "protocol version mismatch";
        case FL_FORMAT_UNSUPPORTED: return "format unsupported";
        case FL_ADAPTER_MISMATCH: return "producer and consumer on different GPUs";
        case FL_ACCESS_DENIED: return "access denied";
        case FL_NOT_FOUND: return "channel not found";
        case FL_INVALID: return "invalid argument";
        case FL_OOM: return "out of memory";
        case FL_INTERNAL: return "internal error";
        case FL_BUSY: return "channel already has a producer";
        case FL_DEVICE_LOST: return "GPU device lost or reset";
    }
    return "unknown";
}

// One GPU on a phone; the LUID means nothing here.
FL_API flResult flCreateChannelOnAdapter(const char* name, uint32_t width, uint32_t height,
                                         flFormat format, uint32_t poolSize, uint32_t flags,
                                         const uint8_t*, flChannel** out) {
    fltrace::Scope trace("flCreateChannelOnAdapter",fltrace::id(name));
    if(trace.active){trace.event.sequence=((uint64_t)width<<32)|height;trace.event.fence=format;trace.event.slot=poolSize;trace.event.pts=flags;}

    return trace.result(flCreateChannelEx(name, width, height, format, poolSize, flags, out));
}

static flResult createChannel(const char* name, uint32_t width, uint32_t height,
                                  flFormat format, uint32_t poolSize, uint32_t flags,
                                  flChannel** out, fl::Channel delegated, bool fromFd, AHardwareBuffer* const* externalImages=nullptr) {
    fltrace::Scope trace("flCreateChannelEx",fltrace::id(name));
    if(trace.active){trace.event.sequence=((uint64_t)width<<32)|height;trace.event.fence=format;trace.event.slot=poolSize;trace.event.pts=flags;}

    if(out)*out=nullptr;
    if (!name || !out || !width || !height || width>8192 || height>8192) return trace.result(FL_INVALID);
    if (!ahbFormatFor(format)) return trace.result(FL_FORMAT_UNSUPPORTED); // unsupported public format
    if (format == FL_FORMAT_NV12 && ((width | height) & 1)) return trace.result(FL_INVALID);
    if (!poolSize || poolSize > fl::kMaxPool) return trace.result(FL_INVALID);

    if(!externalImages && (flags & FL_GPU_RENDER)) {
        AHardwareBuffer_Desc desc{};desc.width=width;desc.height=height;desc.layers=1;
        desc.format=ahbFormatFor(format);
        desc.usage=AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE|AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT;
        if(flags & FL_MAP_CPU)desc.usage|=cpuRingUsage(desc);
        if(!AHardwareBuffer_isSupported(&desc))return trace.result(FL_FORMAT_UNSUPPORTED);
    }
    auto* ch = new flChannel();
    ch->isConsumer = true;
    ch->delegated=fromFd;
    ch->name = name;
    ch->flags = flags;
    ch->info.version = FL_VERSION;
    ch->info.width = width;
    ch->info.height = height;
    ch->info.format = format;
    ch->info.poolSize = poolSize;

    ch->externalPool=externalImages!=nullptr;
    flResult allocation=externalImages?adoptRing(ch,externalImages,poolSize):
        (reallocRing(ch,width,height,poolSize)?FL_OK:FL_OOM);
    if(allocation!=FL_OK){flClose(ch);return trace.result(allocation);}

    if(fromFd) {
        ch->interruptFd=fcntl(delegated.pollFd(),F_DUPFD_CLOEXEC,0);
        if(ch->interruptFd<0){flClose(ch);return trace.result(FL_INTERNAL);}
    }
    try {ch->accept=std::thread(acceptLoop,ch,std::move(delegated));}
    catch(...){flClose(ch);return trace.result(FL_INTERNAL);}
    *out = ch;
    return trace.result(FL_OK);
}

FL_API flResult flCreateChannelEx(const char* name, uint32_t width, uint32_t height,
                                  flFormat format, uint32_t poolSize, uint32_t flags,
                                  flChannel** out) {
    return createChannel(name,width,height,format,poolSize,flags,out,fl::Channel{},false);
}

FL_API flResult flCreateChannelFromSocketFd(int fd, uint32_t width, uint32_t height,
    flFormat format, uint32_t poolSize, uint32_t flags, uint32_t timeout, flChannel** out) {
    auto link=fl::Channel::adoptConnectedFd(fd,timeout); // owns even on failure
    if(out)*out=nullptr;
    if(!link.connected())return FL_INVALID;
    return createChannel("broker-video",width,height,format,poolSize,flags,out,std::move(link),true);
}

FL_API flResult flCreateChannelFromHardwareBuffers(const char* name, uint32_t width,
    uint32_t height, flFormat format, uint32_t poolSize, uint32_t flags,
    AHardwareBuffer* const* images, flChannel** out) {
    if(out)*out=nullptr;
    if(!images || (flags & ~(FL_MAP_CPU|FL_GPU_SYNC|FL_DEFER_RELEASE|FL_GPU_RENDER|FL_TRACK_ARRIVAL|FL_REQUIRE_FRAME_METADATA|FL_VULKAN_IMPORT)))return FL_INVALID;
    return createChannel(name,width,height,format,poolSize,flags,out,fl::Channel{},false,images);
}
FL_API flResult flCreateChannelFromSocketFdWithHardwareBuffers(int fd, uint32_t width,
    uint32_t height, flFormat format, uint32_t poolSize, uint32_t flags, uint32_t timeout,
    AHardwareBuffer* const* images, flChannel** out) {
    auto link=fl::Channel::adoptConnectedFd(fd,timeout); // consume even on validation failure
    if(out)*out=nullptr;
    if(!link.connected() || !images || (flags & ~(FL_MAP_CPU|FL_GPU_SYNC|FL_DEFER_RELEASE|FL_GPU_RENDER|FL_TRACK_ARRIVAL|FL_REQUIRE_FRAME_METADATA|FL_VULKAN_IMPORT)))return FL_INVALID;
    return createChannel("broker-external-video",width,height,format,poolSize,flags,out,std::move(link),true,images);
}

FL_API flResult flCreateChannel(const char* name, uint32_t width, uint32_t height,
                                flFormat format, uint32_t poolSize, flChannel** out) {
    return flCreateChannelEx(name, width, height, format, poolSize, 0, out);
}

static flResult openProducer(const char* name, fl::Channel link, flChannel** out) {
    fltrace::Scope trace("flOpenProducer",fltrace::id(name));

    if(out)*out=nullptr;
    if (!name || !out) return trace.result(FL_INVALID);
    auto* ch = new flChannel();
    ch->name = name;
    ch->link = std::move(link);
    if (!ch->link.connected()) {
        delete ch;
        return trace.result(FL_NOT_FOUND);
    }

    auto helloMsg = ch->link.recv();
    if(helloMsg && !helloMsg->fds.empty()) {
        for(int fd:helloMsg->fds)close(fd);
        delete ch;return trace.result(FL_INVALID);
    }
    if (helloMsg && helloMsg->type == fl::MsgType::Busy) {
        delete ch;
        return trace.result(FL_BUSY);
    }
    const auto* srv = helloMsg && helloMsg->type == fl::MsgType::Hello && helloMsg->payload.size()==sizeof(fl::HelloMsg)
                          ? helloMsg->as<fl::HelloMsg>()
                          : nullptr;
    if (!srv) {
        delete ch;
        return trace.result(FL_DISCONNECTED);
    }
    if (srv->version != FL_VERSION) {
        FL_LOG_ERR("framelink: channel '%s' speaks version %u, we speak %u", name,
                   srv->version, (unsigned)FL_VERSION);
        delete ch;
        return trace.result(FL_VERSION_MISMATCH);
    }
    if(!fl::compatibleFeatures(fl::localFeatures(0),srv->_pad)){delete ch;return trace.result(FL_VERSION_MISMATCH);}
    ch->peerFeatures=srv->_pad;
    ch->producerCredit.on=(srv->_pad&(fl::ProducerCreditFeature<<16))!=0;
    fl::HelloMsg mine{};
    mine.version = FL_VERSION;
    mine._pad=fl::localFeatures(0);
    mine.pid = (uint32_t)getpid();
    if (!ch->link.send(fl::MsgType::Hello, mine)) {
        delete ch;
        return trace.result(FL_INTERNAL);
    }

    auto ring = ch->link.recv();
    if(ring && !ring->fds.empty()) {
        for(int fd:ring->fds)close(fd);
        delete ch;return trace.result(FL_INVALID);
    }
    if(ring && ring->type==fl::MsgType::Busy){delete ch;return trace.result(FL_BUSY);}
    const auto* rd = ring && ring->type == fl::MsgType::RingDesc
                         ? ring->as<fl::RingDescMsg>()
                         : nullptr;
    if (!rd || rd->poolSize == 0 || rd->poolSize > fl::kMaxPool) {
        delete ch;
        return trace.result(FL_DISCONNECTED);
    }
    ch->info.version = FL_VERSION;
    if (importRing(ch, rd) != FL_OK) {
        flClose(ch);
        return trace.result(FL_DISCONNECTED);
    }
    *out = ch;
    return trace.result(FL_OK);
}

FL_API flResult flOpenProducer(const char* name, flChannel** out) {
    if(out)*out=nullptr;
    if(!name || !out)return FL_INVALID;
    return openProducer(name,fl::Channel::connect(name,300),out);
}

FL_API flResult flOpenProducerFromSocketFd(int fd, uint32_t timeout, flChannel** out) {
    auto link=fl::Channel::adoptConnectedFd(fd,timeout);
    if(out)*out=nullptr;
    if(!link.connected())return FL_INVALID;
    return openProducer("broker-video",std::move(link),out);
}

FL_API flResult flRequestGeometry(flChannel* ch, uint32_t width, uint32_t height,
                                  flFormat format) {
    fltrace::Scope trace("flRequestGeometry",fltrace::id(ch?ch->name.c_str():nullptr));

    if (!ch || ch->isConsumer || !width || !height) return trace.result(FL_INVALID);
    if (!ch->link.connected()) return trace.result(FL_DISCONNECTED);
    if(!ch->bufferReferences.empty())return trace.result(FL_BUSY);
    for(uint64_t value:ch->slotSubmitValue)
        if(value==UINT64_MAX)return trace.result(FL_BUSY);
    fl::GeometryMsg g{};
    g.width = width;
    g.height = height;
    g.format = (uint32_t)format;
    if (!ch->link.send(fl::MsgType::RequestGeometry, g)) return trace.result(FL_DISCONNECTED);
    // The consumer always answers with a RingDesc - the current ring if it
    // declined. We are the only reader (see the file header), so anything else
    // arriving first is a release to apply inline, never a message to lose.
    for (;;) {
        auto reply = ch->link.recv();
        if (!reply) return trace.result(FL_DISCONNECTED);
        if (reply->type == fl::MsgType::FrameReleased || reply->type == fl::MsgType::FrameTaken) {
            applyRelease(ch, *reply);
            continue;
        }
        const auto* rd = reply->type == fl::MsgType::RingDesc ? reply->as<fl::RingDescMsg>()
                                                              : nullptr;
        if (!rd || rd->poolSize == 0 || rd->poolSize > fl::kMaxPool) return trace.result(FL_DISCONNECTED);
        return trace.result(importRing(ch, rd));
    }
}

FL_API flResult flAcquireBuffer(flChannel* ch, flBuffer* out, uint32_t timeoutMs) {
    fltrace::Scope trace("flAcquireBuffer",fltrace::id(ch?ch->name.c_str():nullptr));

    if (!ch || ch->isConsumer || !out) return trace.result(FL_INVALID);
    if (!ch->link.connected()) return trace.result(FL_DISCONNECTED);
    for (uint32_t waited = 0;; waited += 2) {
        drainProducerMessages(ch);
        // Same order as Windows and Linux: a release the consumer sent before
        // it went away still frees its slot (the relay's proof of final
        // completion); the disconnect is reported only when no slot is free.
        const bool gone=!ch->link.connected();
        ch->sync.advance(ch->consumedValue);
        // Producer credit: stay within the consumer's unread queue. readyValue
        // includes a frame between begin and end submit, which is in flight.
        const bool credited=ch->producerCredit.permits(ch->readyValue);
        for (size_t i = 0; credited && i < ch->images.size(); ++i) {
            if (ch->slotSubmitValue[i] <= ch->consumedValue && !ch->bufferReferences.busy((uint32_t)i)) {
                // Pin until flEndSubmit records the real value (the sentinel is
                // unreachable by the consumer - it can only release submitted
                // values). Acquiring and never submitting leaks the slot.
                ch->slotSubmitValue[i] = UINT64_MAX;ch->slotMetadata[i]={};
                out->slot = (uint32_t)i;
                out->image = ch->images[i];
                if(trace.active){trace.event.slot=out->slot;}
                return trace.result(FL_OK);
            }
        }
        if (gone) return trace.result(FL_DISCONNECTED);
        if (waited >= timeoutMs) return trace.result(FL_TIMEOUT);
        usleep(2000);
    }
}

FL_API flResult flCancelBuffer(flChannel* ch, const flBuffer* buf) {
    if(!ch || ch->isConsumer || !buf || buf->slot>=ch->images.size() ||
       buf->image!=ch->images[buf->slot] || ch->slotSubmitValue[buf->slot]!=UINT64_MAX)
        return FL_INVALID;
    // After begin, GPU work may already target the reserved signal value.
    if(ch->submittingValue && ch->submittingSlot==buf->slot)return FL_BUSY;
    // Caller promises no outstanding CPU/GPU access. No implicit GPU wait.
    flImageUnmap(buf->image);
    ch->slotSubmitValue[buf->slot]=0;
    return FL_OK;
}

FL_API flResult flBeginSubmit(flChannel* ch, const flBuffer* buf, uint64_t* signalValue) {
    fltrace::Scope trace("flBeginSubmit",fltrace::id(ch?ch->name.c_str():nullptr));

    if (!ch || ch->isConsumer || !buf || !signalValue ||
        buf->slot >= ch->images.size() || buf->image != ch->images[buf->slot] ||
        ch->slotSubmitValue[buf->slot] != UINT64_MAX) return trace.result(FL_INVALID);
    if (!ch->link.connected()) return trace.result(FL_DISCONNECTED);
    if (ch->submittingValue) return trace.result(FL_BUSY);
    if((ch->peerFeatures&(fl::FrameMetadataFeature<<16))&&!ch->slotMetadata[buf->slot].version)return trace.result(FL_FORMAT_UNSUPPORTED);
    // UINT64_MAX is the reserved-slot sentinel, never a publishable fence value.
    if (ch->readyValue >= UINT64_MAX-1) return trace.result(FL_INVALID);
    ch->submittingSlot = buf->slot;
    ch->submittingValue = ++ch->readyValue;
    *signalValue = ch->submittingValue;
    if(trace.active)trace.event.fence=*signalValue;
    return trace.result(FL_OK);
}

FL_API flResult flEndSubmit(flChannel* ch, const flBuffer* buf, uint64_t signalValue,
                            int64_t ptsNs) {
    fltrace::Scope trace("flEndSubmit",fltrace::id(ch?ch->name.c_str():nullptr));
    if(trace.active && buf){trace.event.slot=buf->slot;trace.event.pts=ptsNs;}
    if(trace.active)trace.event.fence=signalValue;

    if (!ch || ch->isConsumer || !buf || buf->slot >= ch->images.size() ||
        buf->image != ch->images[buf->slot] || ch->slotSubmitValue[buf->slot] != UINT64_MAX ||
        !signalValue || signalValue != ch->submittingValue ||
        buf->slot != ch->submittingSlot) return trace.result(FL_INVALID);
    if (!ch->link.connected()) return trace.result(FL_DISCONNECTED);
    // The cache boundary: a mapped buffer's CPU writes are not GPU-visible
    // until unlocked. Automatic, so forgetting cannot produce the
    // works-on-one-device failure mode.
    flImageUnmap(buf->image);
    ch->slotSubmitValue[buf->slot] = signalValue;
    ch->submittingValue = 0; ch->submittingSlot = UINT32_MAX;
    fl::FrameReadyMsg fr{};
    fr.slot = buf->slot;
    fr.readyValue = signalValue;
    fr.ptsNs = ptsNs;
    return trace.result(fl::sendFrame(ch->link,fr,ch->slotMetadata[buf->slot]) ? FL_OK : FL_DISCONNECTED);
}

FL_API flResult flSubmit(flChannel* ch, const flBuffer* buf, int64_t ptsNs) {
    fltrace::Scope trace("flSubmit",fltrace::id(ch?ch->name.c_str():nullptr));
    if(trace.active && buf){trace.event.slot=buf->slot;trace.event.pts=ptsNs;}

    uint64_t v = 0;
    flResult r = flBeginSubmit(ch, buf, &v);
    return trace.result(r == FL_OK ? flEndSubmit(ch, buf, v, ptsNs) : r);
}

FL_API flResult flSharedConsumedFence(flChannel*, void**) {
    return FL_FORMAT_UNSUPPORTED; // use framelink_sync_fd.h for native completion FDs
}

FL_API flResult flSharedReadyFence(flChannel*, void**) {
    return FL_FORMAT_UNSUPPORTED; // use framelink_sync_fd.h
}

FL_API flResult flAcquireFrame(flChannel* ch, flFrame* out, uint32_t timeoutMs) {
    fltrace::Scope trace("flAcquireFrame",fltrace::id(ch?ch->name.c_str():nullptr));

    if (!ch || !ch->isConsumer || !out) return trace.result(FL_INVALID);
    for (uint32_t waited = 0;; waited += 2) {
        {
            std::lock_guard<std::mutex> hold(ch->pendingMutex);
            if (ch->deviceLost.load()) return trace.result(FL_DEVICE_LOST);
            // A ready fence completed with an error means the producer's GPU
            // work was abandoned by a reset: never deliver that frame.
            const fl::FenceState readyState=ch->pending.empty() ? fl::FenceState::Pending :
                fl::fenceState(ch->pending.front().fence,ch->pending.front().ready,0);
            if (!ch->frameHeld && readyState==fl::FenceState::Error) {
                ch->deviceLost=true;
                return trace.result(FL_DEVICE_LOST);
            }
            if (!ch->pending.empty() && !ch->frameHeld &&
                ((ch->flags & FL_GPU_SYNC) || readyState==fl::FenceState::Signaled)) {
                const fl::PendingFrame f=ch->pending.pop();
                ch->credit.note(f.ready);sendCredit(ch,true);
                ch->sync.held=f.fence;
                ch->frameHeld=true;ch->heldArrival=f.arrival;
                ch->heldReady=f.ready;ch->heldSlot=f.slot;ch->heldMetadata=f.metadata;
                out->slot = f.slot;
                out->image = ch->images[f.slot];
                out->ptsNs = f.pts;
                out->sequence = f.sequence;
                out->_readyValue = f.ready;
                if(trace.active){trace.event.slot=out->slot;trace.event.sequence=out->sequence;trace.event.fence=out->_readyValue;trace.event.pts=out->ptsNs;}
                return trace.result(FL_OK);
            }
        }
        if (ch->peerGone.load()) return trace.result(FL_DISCONNECTED);
        if (waited >= timeoutMs) return trace.result(FL_TIMEOUT);
        usleep(2000);
    }
}

FL_API flResult flReleaseSyncFd(flChannel* ch, const flFrame* frame, int consumedFd) {
    fltrace::Scope trace("flRelease",fltrace::id(ch?ch->name.c_str():nullptr));
    if(trace.active && frame){trace.event.sequence=frame->sequence;trace.event.fence=frame->_readyValue;trace.event.slot=frame->slot;trace.event.pts=frame->ptsNs;}

    if (!ch || !ch->isConsumer || !frame || frame->slot >= ch->images.size()) return trace.result(FL_INVALID);
    fl::FrameReadyMsg fr{};
    fr.slot = frame->slot;
    fr.readyValue = frame->_readyValue;
    std::lock_guard<std::mutex> hold(ch->pendingMutex);
    if(!ch->readers.empty())return FL_BUSY;
    if (!ch->frameHeld || ch->heldReady != frame->_readyValue || ch->heldSlot != frame->slot)
        return trace.result(FL_INVALID);
    int localFd=consumedFd>=0?dup(consumedFd):-1;
    if(consumedFd>=0 && localFd<0)return trace.result(FL_INTERNAL);
    ch->sync.releases.push_back({frame->_readyValue,localFd});
    ch->sync.advance(ch->retiredValue);
    ch->frameHeld = false;
    if(ch->sync.held>=0)close(ch->sync.held);ch->sync.held=-1;
    if (!ch->peer.connected()) return trace.result(FL_OK);
    return trace.result(ch->peer.sendWithFds(fl::MsgType::FrameReleased, &fr, sizeof(fr), consumedFd>=0?&consumedFd:nullptr, consumedFd>=0?1:0) ? FL_OK : FL_DISCONNECTED);
}

// Decision 3 (Jon, 2026-12-02): is the held frame's content confirmed? For
// FL_GPU_SYNC consumers, after their own GPU work that read the frame has
// completed. An errored ready fence (a reset abandoned the producer's work) is
// device loss, as at acquire.
FL_API flResult flFrameConfirmed(flChannel* ch, const flFrame* frame) {
    if (!ch || !ch->isConsumer || !frame) return FL_INVALID;
    std::lock_guard<std::mutex> hold(ch->pendingMutex);
    if (ch->deviceLost.load()) return FL_DEVICE_LOST;
    if (!ch->frameHeld || frame->_readyValue != ch->heldReady || frame->slot != ch->heldSlot) return FL_INVALID;
    switch (fl::fenceState(ch->sync.held, frame->_readyValue, 0)) {
        case fl::FenceState::Error: ch->deviceLost = true; return FL_DEVICE_LOST;
        case fl::FenceState::Pending: return FL_BUSY;
        default: return FL_OK;
    }
}

FL_API flResult flRelease(flChannel* ch, const flFrame* frame) {
    if(ch && (ch->flags & (FL_GPU_SYNC|FL_DEFER_RELEASE))) {
        if(!ch->isConsumer || !frame)return FL_INVALID;
        std::lock_guard<std::mutex> hold(ch->pendingMutex);
    if(!ch->readers.empty())return FL_BUSY;
        if(!ch->frameHeld || frame->_readyValue!=ch->heldReady || frame->slot!=ch->heldSlot)return FL_INVALID;
        ch->frameHeld=false;
        if(ch->sync.held>=0)close(ch->sync.held);ch->sync.held=-1;
        return FL_OK;
    }
    return flReleaseSyncFd(ch,frame,-1);
}
FL_API flResult flSignalConsumedSyncFd(flChannel* ch,uint64_t value,int fd) {
    if(!ch || !ch->isConsumer || !(ch->flags & (FL_GPU_SYNC|FL_DEFER_RELEASE)))return FL_INVALID;
    std::lock_guard<std::mutex> hold(ch->pendingMutex);
    if(!ch->readers.empty())return FL_BUSY;
    if(value>ch->heldReady)return FL_INVALID;
    int localFd=fd>=0?dup(fd):-1;
    if(fd>=0 && localFd<0)return FL_INTERNAL;
    ch->sync.releases.push_back({value,localFd});
    ch->sync.advance(ch->retiredValue);
    fl::FrameReadyMsg message{};message.readyValue=value;
    return ch->peer.sendWithFds(fl::MsgType::FrameReleased,&message,sizeof(message),
        fd>=0?&fd:nullptr,fd>=0?1:0)?FL_OK:FL_DISCONNECTED;
}
FL_API flResult flFrameReadySyncFd(flChannel* ch,const flFrame* frame,int* fd) {
    if(!ch || !ch->isConsumer || !frame || !fd)return FL_INVALID;
    std::lock_guard<std::mutex> hold(ch->pendingMutex);
    if(!ch->frameHeld || frame->_readyValue!=ch->heldReady || frame->slot!=ch->heldSlot)return FL_INVALID;
    if(ch->deviceLost.load() || fl::fenceState(ch->sync.held,frame->_readyValue,0)==fl::FenceState::Error) {
        ch->deviceLost=true;return FL_DEVICE_LOST;
    }
    *fd=ch->sync.held;return FL_OK;
}
FL_API flResult flSubmitSyncFd(flChannel* ch,const flBuffer* buffer,int fd,int64_t pts) {
    fltrace::Scope trace("flSubmitSyncFd",fltrace::id(ch?ch->name.c_str():nullptr));
    if(trace.active){trace.event.pts=pts;trace.event.slot=buffer?buffer->slot:0;}
    if(!ch || ch->isConsumer || !buffer || buffer->slot>=ch->images.size() || buffer->image!=ch->images[buffer->slot])return FL_INVALID;
    if(!ch->link.connected())return FL_DISCONNECTED;
    uint64_t value=0;
    flResult begun=flBeginSubmit(ch,buffer,&value);
    if(begun!=FL_OK)return trace.result(begun);
    flImageUnmap(buffer->image);
    ch->slotSubmitValue[buffer->slot]=value;
    ch->submittingValue=0;ch->submittingSlot=UINT32_MAX;
    if(trace.active)trace.event.fence=value;
    fl::FrameReadyMsg fr{};fr.slot=buffer->slot;fr.readyValue=value;fr.ptsNs=pts;
    return trace.result(fl::sendFrame(ch->link,fr,ch->slotMetadata[buffer->slot],fd)?FL_OK:FL_DISCONNECTED);
}


static void releaseLeaseReadyFence(flChannel* ch) {
    if(ch->sync.held>=0)close(ch->sync.held);ch->sync.held=-1;
}
static flResult retireReadLeases(flChannel* ch,uint64_t value) {
    // Readers completed synchronously before this call; no deferred fence here.
    fl::FrameReadyMsg message{};message.readyValue=value;
    if(ch->peer.connected() && !ch->peer.sendWithFds(fl::MsgType::FrameReleased,
        &message,sizeof(message),nullptr,0))return FL_DISCONNECTED;
    ch->retiredValue=value;
    return FL_OK;
}
static flResult pollLeaseCompletions(flChannel* ch) {
    for(auto& pending:ch->leaseCompletions) if(pending.token) {
        pollfd p{pending.fd,POLLIN,0};
        int result=poll(&p,1,0);
        if(result<0) {if(errno==EINTR)continue;return FL_INTERNAL;}
        if(!result)continue;
        if(p.revents & (POLLERR|POLLHUP|POLLNVAL))return FL_INTERNAL;
        if(p.revents & POLLIN) {
            // Completed with an error (a GPU reset): the read is over, so the
            // storage still retires, but the consumer is told the device was lost.
            if(fl::fenceState(pending.fd,0,pending.ordinal)==fl::FenceState::Error)ch->deviceLost=true;
            auto r=ch->readers.finishDeferred(pending.token);if(r!=FL_OK)return r;
            close(pending.fd);pending.fd=-1;pending.token=0;
        }
    }
    return FL_OK;
}
FL_API flResult flCompleteReadLeaseSyncFd(flChannel* ch,uint64_t token,int fd) {
    if(!ch || !ch->isConsumer || fd<0)return FL_INVALID;
    std::lock_guard<std::mutex> lock(ch->pendingMutex);
    flFrame frame{};uint64_t generation=0;
    if(ch->readers.get(token,frame,generation)!=FL_OK)return FL_INVALID;
    for(auto& pending:ch->leaseCompletions) if(!pending.token) {
        int owned=fcntl(fd,F_DUPFD_CLOEXEC,0);if(owned<0)return FL_INVALID;
        auto r=ch->readers.defer(token);if(r!=FL_OK){close(owned);return r;}
        static std::atomic<uint64_t> completions{0};
        pending.fd=owned;pending.token=token;pending.ordinal=++completions;return FL_OK;
    }
    return FL_BUSY;
}

static bool metadataReservation(flChannel* ch,const flBuffer* buffer) {
    return buffer && buffer->slot<ch->images.size() && buffer->image==ch->images[buffer->slot] && ch->slotSubmitValue[buffer->slot]==UINT64_MAX;
}
#include "fl_read_api.inc"

FL_API flResult flQuery(flChannel* ch, flChannelInfo* out) {
    if (!ch || !out) return FL_INVALID;
    *out = ch->info;
    return FL_OK;
}

FL_API void flClose(flChannel* ch) {
    fltrace::Scope trace("flClose",fltrace::id(ch?ch->name.c_str():nullptr));
    if (!ch) return;
    if (ch->isConsumer) {
        ch->stop = true;
        if(ch->delegated) {
            if(ch->interruptFd>=0)shutdown(ch->interruptFd,SHUT_RDWR);
        } else { fl::Channel poke = fl::Channel::connect(ch->name, 100); }
        if (ch->accept.joinable()) ch->accept.join();
    } else {
        if (ch->link.connected()) ch->link.send(fl::MsgType::Bye);
    }
    if(ch->interruptFd>=0)close(ch->interruptFd);
    for (flImage* img : ch->images) freeImage(img);
    delete ch;
}

// ---- AHardwareBuffer interop -------------------------------------------------

FL_API flResult flImageMemoryInfo(flChannel* ch, flImage* img, flMemoryResourceInfo* out, size_t size) {
    if(!ch || !img || !out || size!=sizeof(*out)) return FL_INVALID;
    if(out->version!=FL_MEMORY_INFO_VERSION) return FL_VERSION_MISMATCH;
    bool member=false; for(auto* image:ch->images) if(image==img) member=true;
    if(!member || !img->ahb) return FL_INVALID;
    AHardwareBuffer_Desc d{}; AHardwareBuffer_describe(img->ahb,&d);
    flMemoryResourceInfo r{}; r.version=FL_MEMORY_INFO_VERSION;
    r.resourceType=FL_MEMORY_AHB; r.logicalFormat=img->format;
    r.width=d.width; r.height=d.height; r.nativeFormat=d.format;
    r.nativeUsage=d.usage; r.generation=ch->info.generation;
    r.knownFields=FL_MEMORY_INFO_NATIVE_USAGE | FL_MEMORY_INFO_DIRECT_USAGE;
    if(d.usage & AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE) r.directUsage|=FL_MEMORY_GPU_SAMPLE;
    if(d.usage & AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT) r.directUsage|=FL_MEMORY_GPU_RENDER;
    if(img->format!=FL_FORMAT_NV12 || img->mapped) {
        r.knownFields|=FL_MEMORY_INFO_MAP_OPERATIONS;
        if(img->format==FL_FORMAT_BGRA8 || (img->format==FL_FORMAT_NV12 && !img->nativeNv12))
            r.mapOperations=FL_MEMORY_COPY | FL_MEMORY_CONVERT;
    }
    if(img->mapped) {
        r.knownFields|=FL_MEMORY_INFO_MAPPED_USAGE;
        r.mappedUsage=FL_MEMORY_CPU_READ | FL_MEMORY_CPU_WRITE;
    }
    // AHB descriptors expose neither a portable GPU identity nor GPU plane
    // offsets/modifiers. Do not substitute normalized/locked CPU plane layouts.
    r.syncTransport=FL_MEMORY_SYNC_CPU_WAIT | FL_MEMORY_SYNC_FD;
    r.handleTransport=FL_MEMORY_HANDLE_AHB;
    r.interopCapabilities=FL_MEMORY_INTEROP_RING_IMPORT | FL_MEMORY_INTEROP_BORROW_NATIVE;
    if(ch->externalPool)r.interopCapabilities|=FL_MEMORY_INTEROP_EXTERNAL_POOL;
    if(fltrace::enabled()) {
        fltrace::Event e{};e.op="image.memory_resource";e.start=fltrace::clockNs();
        e.object=(uint64_t)(uintptr_t)img;e.details=fltrace::Memory|fltrace::Generation;
        e.knownFields=r.knownFields;e.generation=r.generation;e.resource=r.resourceType;e.usage=r.directUsage;e.operations=r.mapOperations;
        if(r.knownFields&FL_MEMORY_INFO_DEVICE) {e.details|=fltrace::Device;e.deviceKind=r.deviceIdKind;
            for(unsigned i=0;i<8;i++){e.deviceLo|=(uint64_t)r.deviceId[i]<<(8*i);e.deviceHi|=(uint64_t)r.deviceId[i+8]<<(8*i);}}
        fltrace::record(e);
    }
    *out=r; return FL_OK;
}

FL_API AHardwareBuffer* flImageAHardwareBuffer(flImage* img) {
    return img ? img->ahb : nullptr;
}

FL_API flResult flImageMap(flImage* img, void** pixels, uint64_t* stride) {
    fltrace::Scope trace("flImageMap",(uint64_t)(uintptr_t)img);

    if (!img || !pixels) return trace.result(FL_INVALID);
    if (img->format == FL_FORMAT_NV12) return trace.result(FL_FORMAT_UNSUPPORTED);
    if (img->mapped) {
        *pixels = img->mapped;
        if (stride) *stride = img->strideBytes;
        return trace.result(FL_OK);
    }
    void* p = nullptr;
    if (AHardwareBuffer_lock(img->ahb,
                             AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN |
                                 AHARDWAREBUFFER_USAGE_CPU_READ_RARELY,
                             -1, nullptr, &p) != 0 ||
        !p)
        return trace.result(FL_FORMAT_UNSUPPORTED); // not allocated with FL_MAP_CPU
    if (img->format == FL_FORMAT_BGRA8) {
        try { img->nv12.resize((size_t)img->strideBytes * img->height); }
        catch (...) { AHardwareBuffer_unlock(img->ahb, nullptr); return trace.result(FL_OOM); }
        img->nativeMapped = p;
        auto* dst = img->nv12.data();
        for (unsigned y = 0; y < img->height; ++y)
            for (unsigned x = 0; x < img->width; ++x) {
                size_t i = y * img->strideBytes + x * 4;
                const auto* src = (const uint8_t*)p;
                dst[i] = src[i+2]; dst[i+1] = src[i+1]; dst[i+2] = src[i]; dst[i+3] = src[i+3];
            }
        fltrace::payload("image.cpu_bgra_read",(uint64_t)(uintptr_t)img,(uint64_t)img->width*img->height*4,FL_MEMORY_COPY|FL_MEMORY_CONVERT);
        p = dst;
    }
    img->mapped = p;
    *pixels = p;
    if (stride) *stride = img->strideBytes;
    return trace.result(FL_OK);
}

FL_API flResult flImageMapPlanes(flImage* img, flMappedImage* out) {
    fltrace::Scope trace("flImageMapPlanes", (uint64_t)(uintptr_t)img);
    if (!img || !out) return trace.result(FL_INVALID);
    *out = {};
    if (img->format == FL_FORMAT_NV12) {
        // Android YUV420 may be planar or NV21. Normalize the public CPU view
        // to NV12; the AHB interop handle retains its native external format.
        if (!img->mapped) {
            try { img->nv12.resize((size_t)img->width * img->height * 3 / 2); }
            catch (...) { return trace.result(FL_OOM); }
            int lockResult;
            {
            fltrace::Scope lockTrace("image.ahb_lock_planes", (uint64_t)(uintptr_t)img);
            lockResult = AHardwareBuffer_lockPlanes(img->ahb,
                    AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_CPU_READ_RARELY,
                    -1, nullptr, &img->lockedPlanes);
            }
            if (lockResult != 0) return trace.result(FL_FORMAT_UNSUPPORTED);
            if (img->lockedPlanes.planeCount != 3) {
                AHardwareBuffer_unlock(img->ahb, nullptr);
                return trace.result(FL_FORMAT_UNSUPPORTED);
            }
            const auto& yPlane = img->lockedPlanes.planes[0];
            const auto& uPlane = img->lockedPlanes.planes[1];
            const auto& vPlane = img->lockedPlanes.planes[2];
            img->nativeNv12 = yPlane.pixelStride == 1 && uPlane.pixelStride == 2 &&
                vPlane.pixelStride == 2 && uPlane.rowStride == vPlane.rowStride &&
                (uintptr_t)vPlane.data == (uintptr_t)uPlane.data + 1;
            img->mapped = img->nativeNv12 ? yPlane.data : img->nv12.data();
            if (!img->nativeNv12) {
            fltrace::Scope normalizeTrace("image.yuv_normalize", (uint64_t)(uintptr_t)img);
            if (!fl::readNv21(img->lockedPlanes.planes,
                    img->width, img->height, img->nv12.data())) for (unsigned p = 0; p < 3; ++p) {
                const auto& plane = img->lockedPlanes.planes[p];
                auto* dst = img->nv12.data() + (p ? (size_t)img->width * img->height + p - 1 : 0);
                for (unsigned y = 0; y < (p ? img->height / 2 : img->height); ++y)
                    for (unsigned x = 0; x < (p ? img->width / 2 : img->width); ++x)
                        dst[(size_t)y * img->width + x * (p ? 2 : 1)] =
                            ((const uint8_t*)plane.data)[(size_t)y * plane.rowStride + x * plane.pixelStride];
            }
            }
            if(!img->nativeNv12)fltrace::payload("image.cpu_yuv_read",(uint64_t)(uintptr_t)img,(uint64_t)img->width*img->height*3/2,FL_MEMORY_COPY|FL_MEMORY_CONVERT);
        }
        out->planes = 2;
        if (img->nativeNv12) {
            out->plane[0] = {img->lockedPlanes.planes[0].data, img->lockedPlanes.planes[0].rowStride,
                            img->width, img->height};
            out->plane[1] = {img->lockedPlanes.planes[1].data, img->lockedPlanes.planes[1].rowStride,
                            img->width, img->height / 2};
            return trace.result(FL_OK);
        }
        out->plane[0] = {img->mapped, img->width, img->width, img->height};
        out->plane[1] = {img->nv12.data() + (size_t)img->width * img->height,
                        img->width, img->width, img->height / 2};
        return trace.result(FL_OK);
    }
    void* pixels = nullptr;
    uint64_t stride = 0;
    flResult r = flImageMap(img, &pixels, &stride);
    if (r != FL_OK) return trace.result(r);
    out->planes = 1;
    out->plane[0] = {pixels, stride, img->width * 4, img->height};
    return trace.result(FL_OK);
}

FL_API void flImageUnmap(flImage* img) {
    fltrace::Scope trace("flImageUnmap",(uint64_t)(uintptr_t)img);
    if (!img || !img->mapped) return;
    if (img->format == FL_FORMAT_BGRA8) {
        auto* dst = (uint8_t*)img->nativeMapped;
        const auto* src = (const uint8_t*)img->mapped;
        for (unsigned y = 0; y < img->height; ++y)
            for (unsigned x = 0; x < img->width; ++x) {
                size_t i = y * img->strideBytes + x * 4;
                dst[i] = src[i+2]; dst[i+1] = src[i+1]; dst[i+2] = src[i]; dst[i+3] = src[i+3];
            }
        fltrace::payload("image.cpu_bgra_write",(uint64_t)(uintptr_t)img,(uint64_t)img->width*img->height*4,FL_MEMORY_COPY|FL_MEMORY_CONVERT);
        img->nativeMapped = nullptr;
    }
    if (img->format == FL_FORMAT_NV12 && !img->nativeNv12) {
        fltrace::Scope writeTrace("image.yuv_writeback", (uint64_t)(uintptr_t)img);
        if (!fl::writeNv21(img->lockedPlanes.planes, img->width, img->height,
                          img->nv12.data())) for (unsigned p = 0; p < 3; ++p) {
            const auto& plane = img->lockedPlanes.planes[p];
            const auto* src = img->nv12.data() + (p ? (size_t)img->width * img->height + p - 1 : 0);
            for (unsigned y = 0; y < (p ? img->height / 2 : img->height); ++y)
                for (unsigned x = 0; x < (p ? img->width / 2 : img->width); ++x)
                    ((uint8_t*)plane.data)[(size_t)y * plane.rowStride + x * plane.pixelStride] =
                        src[(size_t)y * img->width + x * (p ? 2 : 1)];
        }
        fltrace::payload("image.cpu_yuv_write",(uint64_t)(uintptr_t)img,(uint64_t)img->width*img->height*3/2,FL_MEMORY_COPY|FL_MEMORY_CONVERT);
    }
    {
        fltrace::Scope unlockTrace("image.ahb_unlock", (uint64_t)(uintptr_t)img);
        AHardwareBuffer_unlock(img->ahb, nullptr);
    }
    img->mapped = nullptr;
}

// Owned consumer-pool export: the counterpart of flSnapshotD3D11ConsumerPool
// and flSnapshotDmabufConsumerPool. Each slot holds its own reference to the
// exact original AHardwareBuffer.
struct flAHardwareBufferPoolSnapshot {
    flChannelInfo info{};
    std::vector<AHardwareBuffer*> buffers;
    std::shared_ptr<std::atomic<uint32_t>> pins;
    ~flAHardwareBufferPoolSnapshot() {
        for(auto* b:buffers)if(b)AHardwareBuffer_release(b);
        if(pins)--*pins;
    }
};

FL_API flResult flSnapshotAHardwareBufferConsumerPool(flChannel* ch, flAHardwareBufferPoolSnapshot** out) {
    fltrace::Scope trace("flSnapshotAHardwareBufferConsumerPool", fltrace::id(ch ? ch->name.c_str() : nullptr));
    if(out)*out=nullptr;
    if(!ch || !ch->isConsumer || !out)return trace.result(FL_INVALID);
    // The listener thread changes the ring (attach, reallocation) under this lock.
    std::lock_guard<std::mutex> hold(ch->pendingMutex);
    if(ch->stop.load() || !ch->info.generation || ch->images.size()!=ch->info.poolSize)return trace.result(FL_DISCONNECTED);
    auto snapshot=std::make_unique<flAHardwareBufferPoolSnapshot>();
    snapshot->info=ch->info;
    for(auto* image:ch->images) {
        if(!image || !image->ahb)return trace.result(FL_INTERNAL);
        AHardwareBuffer_acquire(image->ahb);snapshot->buffers.push_back(image->ahb);
    }
    snapshot->pins=ch->poolPins;
    ++*snapshot->pins;
    *out=snapshot.release();
    return trace.result(FL_OK);
}

FL_API flResult flQueryAHardwareBufferPoolSnapshot(const flAHardwareBufferPoolSnapshot* snapshot, flChannelInfo* out) {
    if(!snapshot || !out)return FL_INVALID;
    *out=snapshot->info;
    return FL_OK;
}

FL_API AHardwareBuffer* flAHardwareBufferPoolSnapshotBuffer(const flAHardwareBufferPoolSnapshot* snapshot, uint32_t slot) {
    if(!snapshot || slot>=snapshot->buffers.size())return nullptr;
    return snapshot->buffers[slot];
}

FL_API void flReleaseAHardwareBufferPoolSnapshot(flAHardwareBufferPoolSnapshot* snapshot) { delete snapshot; }

} // extern "C"

#endif // __ANDROID__
