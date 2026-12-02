// framelink - zero-copy GPU frames between processes. Portable core.
//
// Windows shared D3D11 textures, Linux DMA-BUF, and Android AHardwareBuffer.
// One producer per consumer-owned channel; format/interop support is backend
// specific (see the enum comments and platform interop headers).
//
// The ring belongs to the CONSUMER. A consumer calls flCreateChannel and owns
// the endpoint pool; platform factories can also adopt externally allocated
// buffers. Producers flOpenProducer onto that existing endpoint. See the
// platform interop headers for external allocation and lifetime contracts.
//
//   consumer:  flCreateChannel -> flAcquireFrame / flRelease  -> flClose
//   producer:  flOpenProducer  -> flAcquireBuffer / flSubmit  -> flClose
//
// No platform type appears in this header. Turn an flImage into something you
// can draw with via the interop header for your platform (framelink_d3d11.h).
#pragma once
#include <stdint.h>

#if defined(_WIN32)
#  ifdef FL_EXPORTS
#    define FL_API __declspec(dllexport)
#  else
#    define FL_API __declspec(dllimport)
#  endif
#else
#  define FL_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Bumped on any wire-format change. Peers refuse each other on mismatch rather
// than misbehaving: shipping one side while an integrator builds the other is
// exactly how a silent version skew becomes someone else's afternoon.
#define FL_VERSION 6
// Maximum shared transport images; allocation defaults remain unchanged.
#define FL_MAX_POOL_SIZE 16

typedef struct flChannel flChannel;
typedef struct flImage flImage;

typedef enum flResult {
    FL_OK = 0,
    FL_TIMEOUT = 1,          // no frame/buffer within timeoutMs; not an error
    FL_DISCONNECTED = 2,     // peer went away; handle valid, must still flClose
    FL_VERSION_MISMATCH = 3,
    FL_FORMAT_UNSUPPORTED = 4,
    FL_ADAPTER_MISMATCH = 5, // producer and consumer are on different GPUs
    FL_ACCESS_DENIED = 6,
    FL_NOT_FOUND = 7,        // flOpenProducer: no such channel. It never creates.
    // The channel exists but already has a producer, or old frame storage is
    // still held / awaiting GPU retirement. Retry after the consumer releases it.
    // Distinct from NOT_FOUND
    // on purpose: a caller walking a set of slot channels needs to tell "taken"
    // from "no such channel", and reporting both as NOT_FOUND makes an
    // exhausted set indistinguishable from a misconfigured name.
    FL_BUSY = 11,
    FL_INVALID = 8,
    FL_OOM = 9,
    FL_INTERNAL = 10,
    // The GPU device was lost or reset (a fence completed with an error, or
    // the device reports removed). Terminal for this handle, like
    // FL_DISCONNECTED: no further frames are delivered; the handle stays
    // valid and must still be flClose'd. Recreate GPU objects before opening
    // a new channel. Never returned for a frame whose GPU work completed.
    // Android (Mali, measured): a GPU reset completes fences WITHOUT an error,
    // so FrameLink cannot see it and never returns this there; an abandoned
    // read retires as good and an unwritten frame can be delivered as valid.
    // Detect resets with your own GL/Vulkan robustness query (M6 decision 13).
    FL_DEVICE_LOST = 12,
} flResult;

FL_API const char* flResultString(flResult r); // never NULL, never allocates

typedef enum flFormat {
    FL_FORMAT_BGRA8 = 1,   // Android CPU mapping swizzles native RGBA storage
    FL_FORMAT_NV12 = 2,    // even dimensions; Android CPU view normalizes native YUV420
    FL_FORMAT_RGB10A2 = 3, // packed R10 G10 B10 A2; allocation support is device-dependent
    // RGBA byte order. Exists because Android's AHardwareBuffer has no BGRA
    // format: native storage there is RGBA8 (BGRA CPU views are swizzled). A portable
    // producer must write the mapped byte order the channel says, not assume BGRA.
    FL_FORMAT_RGBA8 = 4,
} flFormat;

typedef struct flChannelInfo {
    uint32_t version;
    uint32_t width, height;
    flFormat format;
    uint32_t poolSize;
    uint8_t  adapterLUID[8]; // the GPU the frames live on
    // Bumped every time the ring is allocated - at creation, and again on each
    // flRequestGeometry the consumer honours. A caller that has imported the
    // buffers into its own API (a Vulkan compositor, an encoder) must re-import
    // when this changes: the old flImages are gone, not resized.
    //
    // Watching width/height instead would work today and break quietly the
    // first time a ring is reallocated at the same size.
    uint64_t generation;
} flChannelInfo;

// Optional frame metadata; legacy flFrame ABI remains unchanged.
#define FL_FRAME_METADATA_VERSION 1u
#define FL_FRAME_HAS_DTS 0x1u
#define FL_FRAME_HAS_DURATION 0x2u
#define FL_FRAME_DISCONT 0x4u
typedef struct flFrameMetadata {
    uint32_t version, flags;
    int64_t dtsNs; // agreed nonnegative running time when HAS_DTS
    uint64_t durationNs;
    uint64_t streamGeneration; // nonzero; media generation, not ring allocation ID
    uint32_t reserved[2];
} flFrameMetadata;

// ---- consumer: owns the ring ------------------------------------------------

typedef struct flFrame {
    uint32_t slot;
    flImage* image;    // borrowed; valid until flRelease
    int64_t  ptsNs;    // -1 if the producer did not timestamp
    uint64_t sequence; // monotonic; a gap means frames were skipped
    // Internal release bookkeeping - pass the frame back to flRelease
    // unmodified. It identifies WHICH frame is being released, so the producer
    // is told this slot is free and not some later one that is still being read.
    uint64_t _readyValue;
} flFrame;

FL_API flResult flCreateChannel(const char* name, uint32_t width, uint32_t height,
                                flFormat format, uint32_t poolSize, flChannel** out);

// Channel flags for flCreateChannelEx.
//
// FL_MAP_CPU   - allocate so flImageMap works (Linux: forces a LINEAR buffer).
//                Costs GPU performance; needed by anything that reads pixels,
//                a v4l2loopback writer being the reason it exists.
// FL_GPU_SYNC  - "I own both fences." The consumer waits on the ready fence and
//                signals the consumed fence inside its OWN GPU submit:
//
//                  flSharedReadyFence()     -> wait at flFrame::_readyValue
//                  flSharedConsumedFence()  -> signal the same value when your
//                                              reads of that frame complete
//
//                framelink then neither blocks a thread in flAcquireFrame nor
//                signals anything itself, and flRelease becomes bookkeeping.
//
//                Linux/Android: use framelink_sync_fd.h instead of timeline
//                handles. flFrameReadySyncFd exposes readiness and
//                flReleaseSyncFd transfers read-completion back to the producer.
//
//                Both halves matter. Without the wait, a compositor consuming a
//                dozen channels would block its render thread a dozen times per
//                frame. Without owning the signal, framelink would free the
//                buffer from its own context while your GPU is still sampling
//                it - the producer would overwrite a frame mid-read.
#define FL_MAP_CPU  0x1
#define FL_GPU_SYNC 0x2
// Wait for ready normally, but retire storage explicitly after GPU reads.
// Linux/Android: flSignalConsumedSyncFd. Windows: shared consumed fence.
#define FL_DEFER_RELEASE 0x4
// Require GPU-renderable allocation (Android native YUV may reject this).
// Desktop rings already request rendering-capable storage. No CPU fallback.
#define FL_GPU_RENDER 0x8
// Opt-in receiver-local arrival age. Not media PTS or end-to-end latency.
// When disabled, receipt does not read the clock for this feature.
#define FL_TRACK_ARRIVAL 0x10
// Require negotiated metadata support and metadata on every published frame.
#define FL_REQUIRE_FRAME_METADATA 0x20
// Allocate so Vulkan on the ring's GPU can import it (framelink_vulkan.h).
// Linux: requests a layout the vendor's Vulkan driver accepts - on NVIDIA the
// default GPU allocation is a compressed layout only EGL can import - and falls
// back to the default allocation if the driver refuses. Windows and Android
// storage is always importable, so there it changes nothing. Adopted external
// storage (flCreateChannelFrom*) keeps its owner's layout. Not a guarantee:
// flVkImportImage still checks the exact buffer and usage.
#define FL_VULKAN_IMPORT 0x40

FL_API flResult flCreateChannelEx(const char* name, uint32_t width, uint32_t height,
                                  flFormat format, uint32_t poolSize, uint32_t flags,
                                  flChannel** out);

// Create the ring on a SPECIFIC GPU, named by its adapter LUID. Pass NULL to
// let framelink choose, which is what the two calls above do.
//
// This is not a tuning knob. A consumer that draws with its own device - a
// Vulkan compositor importing these buffers, say - MUST allocate them on the
// GPU that device is on, and "the first adapter DXGI enumerates" is not that
// GPU on any laptop with both an integrated and a discrete one. Getting it
// wrong fails the import if you are lucky.
//
// Take the LUID from whatever API you will draw with:
//   Vulkan   VkPhysicalDeviceIDProperties::deviceLUID
//   D3D11    IDXGIAdapter::GetDesc().AdapterLuid
//
// Producers have always done this - they open on the LUID the consumer
// advertises, which is what makes FL_ADAPTER_MISMATCH a refusal rather than a
// crash. This closes the same hole on the consumer's side.
//
// Ignored where it means nothing: on Linux the ring comes from a DRM render
// node, and the node IS the adapter choice.
FL_API flResult flCreateChannelOnAdapter(const char* name, uint32_t width, uint32_t height,
                                         flFormat format, uint32_t poolSize, uint32_t flags,
                                         const uint8_t adapterLUID[8], flChannel** out);

FL_API flResult flAcquireFrame(flChannel*, flFrame* out, uint32_t timeoutMs);
FL_API flResult flRelease(flChannel*, const flFrame*);
// Is the held frame's content confirmed written by the producer? (1.0)
// An FL_GPU_SYNC consumer gets a frame before it is ready and waits on the
// ready fence on its own queue. If the producer dies mid-frame, its device
// going away releases that wait (Windows: the shared fence reads UINT64_MAX)
// although its writes may never have run. Call this after your GPU work that
// read the frame has completed, and discard the frame unless it returns FL_OK.
// Consumers without FL_GPU_SYNC never receive such a frame (acquire refuses it).
//   FL_OK           - the producer's writes completed; the content is valid
//   FL_BUSY         - the ready fence has not completed yet (call after your wait)
//   FL_DISCONNECTED - the producer died before confirming the frame: discard it
//   FL_DEVICE_LOST  - our device was lost, or a reset abandoned the producer's work
//   FL_INVALID      - not the frame currently held on this channel
FL_API flResult flFrameConfirmed(flChannel*, const flFrame*);

// Consumer: keep up to `frames` announced but unread frames, oldest first. The
// default, 1, is latest-frame-wins: a new frame replaces the unread one. A
// deeper queue absorbs a briefly late reader (a scheduling hiccup) without a
// skip; when it is full the oldest unread frame is replaced and flFrame::sequence
// shows the gap. The producer never waits on it unless producer credit is enabled
// (flSetProducerCredit). The ring must leave room for
// the frame being read and the one being drawn: above 1, frames + 2 <= pool size.
// Shrinking discards the oldest unread frames. FL_INVALID otherwise.
#define FL_MAX_RECEIVE_QUEUE 16
FL_API flResult flSetReceiveQueue(flChannel*, uint32_t frames);

// Consumer, opt-in (default off): bound the producer by this receive queue.
// The consumer reports each frame it takes or discards; the producer's
// flAcquireBuffer then reserves a slot only while its submitted-but-untaken
// frames stay below the queue depth, and otherwise waits within its timeout
// (FL_TIMEOUT: the caller's drop policy applies). The producer's own
// reservations do not count, so one that holds N reserved buffers at once may
// exceed the queue by N-1; one that acquires and submits one at a time cannot.
// With credit a ring larger than the queue absorbs a producer burst instead of
// replacing unread frames. Enabled before a producer attaches, a producer that
// cannot honour it is refused; enabled with one attached that cannot,
// FL_VERSION_MISMATCH. enable is 0 or 1; FL_INVALID otherwise.
FL_API flResult flSetProducerCredit(flChannel*, uint32_t enable);

// ---- producer: attaches ------------------------------------------------------

typedef struct flBuffer {
    uint32_t slot;
    flImage* image; // borrowed; valid until flClose
} flBuffer;

// Attaches to an EXISTING channel; FL_NOT_FOUND otherwise. Geometry is the
// consumer's, so read it from flQuery rather than asking for it here - the same
// reason an Android producer does not choose a Surface's size.
FL_API flResult flOpenProducer(const char* name, flChannel** out);
FL_API flResult flAcquireBuffer(flChannel*, flBuffer* out, uint32_t timeoutMs);
// Attach to a reserved producer buffer BEFORE BeginSubmit. All submit paths
// preserve it. Unsupported peer rejects without consuming the reservation;
// reacquisition clears metadata. Absent DTS/duration fields must be zero.
FL_API flResult flSetFrameMetadata(flChannel*, const flBuffer*, const flFrameMetadata*);
// Query exact held frame before flRelease/flLeaseFrame. Legacy absence is
// FL_NOT_FOUND. Invalid/absent cases leave output unchanged.
FL_API flResult flGetFrameMetadata(flChannel*, const flFrame*, flFrameMetadata*);

// Return an acquired buffer without publishing. Caller must finish ALL access
// first; cancellation does not wait for external GPU work. Returns FL_BUSY after
// flBeginSubmit, FL_INVALID for a non-reserved buffer. Invalidates that borrow.
FL_API flResult flCancelBuffer(flChannel*, const flBuffer*);

// Pin a RESERVED producer allocation against reuse while local native-memory
// references remain. Register before publication, alongside serialized producer
// calls. Up to 256 references/channel; tokens are local, opaque and single-use.
// Does NOT grant write permission after submission or replace readiness/remote
// consumed fences. Cancellation does not discard pins. Geometry changes return
// FL_BUSY until all pins are released. Output unchanged on failure.
FL_API flResult flRetainBufferReference(flChannel*, const flBuffer*, uint64_t* reference);
// Release after ALL local CPU/GPU access through this reference has completed.
// May run concurrently with producer calls/other releases, but NEVER with close.
// The caller must keep the channel alive until every reference is released.
FL_API flResult flReleaseBufferReference(flChannel*, uint64_t reference);


// Submit, having drawn with the channel's own D3D11 device. framelink signals
// readiness for you.
FL_API flResult flSubmit(flChannel*, const flBuffer*, int64_t ptsNs); // -1 = no pts

// Submit, having drawn with your OWN GPU API - Vulkan, D3D12, Metal.
//
// flSubmit signals the ready fence from framelink's D3D11 context, which orders
// nothing if your writes came from a different device: a Vulkan producer that
// used it would hand consumers half-drawn frames. Instead:
//
//   1. flSharedReadyFence() once, and import the handle as a timeline
//      semaphore (Vulkan: VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT).
//   2. flBeginSubmit() -> the value to signal for this acquired frame.
//      Only one begin/end transaction may be open per channel (FL_BUSY otherwise).
//      flEndSubmit must use that exact buffer/value; invalid calls do not release
//      the reservation. Finish submitted GPU work before closing the channel.
//   3. queue your own work, signalling that value as part of it.
//   4. flEndSubmit() to publish the frame.
//
// The vkrender renderer is exactly this case: it composites with Vulkan and
// signals the imported semaphore inside its frame submit.
// The channel's fences, for callers doing their own GPU synchronisation.
// Borrowed - do not close them.
//   ready    - the producer signals it; an FL_GPU_SYNC consumer waits on it
//   consumed - an FL_GPU_SYNC consumer signals it; the producer waits on it
//              before reusing a slot
FL_API flResult flSharedReadyFence(flChannel*, void** handle);
FL_API flResult flSharedConsumedFence(flChannel*, void** handle);
FL_API flResult flBeginSubmit(flChannel*, const flBuffer*, uint64_t* signalValue);
FL_API flResult flEndSubmit(flChannel*, const flBuffer*, uint64_t signalValue, int64_t ptsNs);

// State what this producer intends to send. The consumer MAY reallocate the
// ring to match and MAY refuse; either way flQuery afterwards is the truth, so
// callers must re-read it rather than assume.
//
// This is not the producer taking ownership back. It mirrors
// ANativeWindow_setBuffersGeometry on a BufferQueue, where buffers belong to
// the consumer and the producer may still say what it is about to draw -
// consumer-owned means the producer does not ALLOCATE, not that it is mute.
//
// A geometry request returns FL_BUSY while the producer has an acquired but
// unsubmitted buffer; replacing storage would invalidate that reservation.
//
// Needed because real producers differ and cannot be predicted: a mirroring
// iPad sends 752x1080 while a laptop sends 1920x1080 into the same slot.
FL_API flResult flRequestGeometry(flChannel*, uint32_t width, uint32_t height,
                                  flFormat format);

// ---- both --------------------------------------------------------------------

// CPU plane access preserves each plane's actual pitch and offset. Pointers
// remain valid until flImageUnmap; map/unmap brackets DMA-BUF cache ownership.
// NV12: plane0 width bytes x height rows; plane1 width bytes x height/2 rows (UV).
// Linux requires linear storage. Windows uses a staging copy; Android normalizes
// native YUV420 to NV12 and swizzles BGRA to/from native RGBA. No implicit GPU
// completion: acquire/release and external-API synchronization still apply.
typedef struct flMappedPlane {
    void* pixels;
    uint64_t stride;
    uint32_t rowBytes, rows;
} flMappedPlane;
typedef struct flMappedImage {
    uint32_t planes;
    flMappedPlane plane[4];
} flMappedImage;
FL_API flResult flImageMapPlanes(flImage*, flMappedImage* out);

// CPU access to a buffer's pixels, for producers that draw with the CPU and
// consumers that must read bytes (an encoder, a v4l2loopback writer). Only
// valid on a channel created with FL_MAP_CPU; FL_FORMAT_UNSUPPORTED otherwise,
// because a tiled or device-local buffer cannot be meaningfully addressed
// byte-wise. Windows maps staging storage (a GPU copy, not zero-copy) and uploads
// producer writes on unmap. Android BGRA and NV12 may use CPU conversion.
//
// On Android the map/unmap pair is also the CACHE BOUNDARY
// (AHardwareBuffer_lock/unlock): writes are not guaranteed visible to the GPU
// until the buffer is unlocked, so flSubmit/flEndSubmit unmap automatically if
// the producer left the buffer mapped.
// NV12 requires flImageMapPlanes; this single-plane API refuses NV12.
FL_API flResult flImageMap(flImage*, void** pixels, uint64_t* stride);
FL_API void     flImageUnmap(flImage*);

// Local consumer creation flags, not remote capabilities or negotiated policy.
// Producer channels reject this query; output is unchanged on failure.
// Useful when transferring an owning consumer to an adapter that requires
// deferred release. Does not mutate flags or establish native import support.
FL_API flResult flQueryConsumerFlags(flChannel*, uint32_t* flags);
FL_API flResult flQuery(flChannel*, flChannelInfo* out);
FL_API void     flClose(flChannel*);

// No enumeration API. A consumer knows the name it created; a producer is
// configured with the name to attach to. Adding discovery later is easy,
// removing it is not.

// Snapshot opt-in trace to FRAMELINK_TRACE.<pid>.csv. Control thread only.
FL_API flResult flTraceFlush(void);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
extern "C" {
#endif
// Optional bounded downstream read leases. Channel must use FL_DEFER_RELEASE,
// not FL_GPU_SYNC. Acquire normally, then transfer its held frame to a lease.
// At most FL_MAX_POOL_SIZE frames and 256 readers are retained per channel.
// Do not mix manual consumed-fence signalling with leases. Serialize these calls
// with other channel operations. All leases MUST finish/collect before flClose.
FL_API flResult flLeaseFrame(flChannel*, const flFrame*, uint64_t* lease);
FL_API flResult flRetainReadLease(flChannel*, uint64_t lease, uint64_t* retained);
FL_API flResult flReadLeaseFrame(flChannel*, uint64_t lease, flFrame*, uint64_t* generation);
// Call only AFTER this reader's CPU/GPU access is actually complete. This does
// not wait on a GPU fence. Consumes token exactly once; borrowed image then expires.
FL_API flResult flCompleteReadLease(flChannel*, uint64_t lease);
// Publish only the completed prefix; later completions cannot release earlier
// readers. Retry backend retirement failure here, not by completing a token twice.
FL_API flResult flCollectReadLeases(flChannel*);
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
extern "C" {
#endif
// Age since the receiver accepted this frame announcement, including readiness
// wait. Requires FL_TRACK_ARRIVAL and a currently held unmodified flFrame.
FL_API flResult flFrameAgeNs(flChannel*, const flFrame*, uint64_t* ageNs);
#ifdef __cplusplus
}
#endif
