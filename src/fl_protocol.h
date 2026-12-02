// framelink wire format.
//
// Owned by framelink rather than borrowed. The spike reused vkrender's
// vkr::proto because that put the already-proven transport under test, but the
// names (ClientHello, PoolDesc) describe a compositor's relationships, not a
// frame channel's, and a library cannot ship depending on an application's
// protocol.
//
// Deliberately small: a consumer owns the ring, so there is nothing to
// negotiate. The consumer states what it allocated and the producer accepts it
// or disconnects.
#pragma once
#include <stdint.h>
#include "framelink.h"

namespace fl {

constexpr uint32_t kMagic = 0x314B4C46; // "FLK1" little-endian
constexpr uint32_t kMaxPool = FL_MAX_POOL_SIZE;

enum class MsgType : uint32_t {
    Hello = 1,      // consumer -> producer: version + adapter
    RingDesc = 2,   // consumer -> producer: the buffers, duplicated in
    FrameReady = 3, // producer -> consumer: slot N is drawn
    // POSIX only. Windows recycles slots through the shared consumed fence,
    // which the producer can poll; without a shared fence the consumer has to
    // say so explicitly.
    FrameReleased = 4,
    // Producer -> consumer: "I intend to send this geometry". The consumer
    // answers with a fresh RingDesc if it reallocated, or Busy-style refusal by
    // simply not changing anything.
    RequestGeometry = 5,
    // Consumer -> producer: a producer is already attached to this channel.
    Busy = 6,
    FrameReadyMetadata = 8, // opt-in feature: frame identity plus exact media metadata
    SharedCpuHello = 9, // explicit CPU-only control extension; never legacy negotiation
    SharedCpuPool = 10, // FCP1 descriptors and one FD per allocation
    SharedCpuAccepted = 11, // FCA1 positive acceptance of imported pool
    SharedCpuReady = 12, // FCF1 completed CPU writes, exact slot/sequence
    SharedCpuReleased = 13, // FCR1 completed CPU reads, exact slot/sequence
    SharedCpuReadyMetadata = 14, // FCM1 exact CPU frame plus media metadata
    SharedCpuEos = 15, // FCE1 ordered terminal marker; leases still drain
    SharedCpuAuthNonce = 16, // Windows explicit authenticated CPU pipe profile
    SharedCpuAuthProof = 17, // directional HMAC of configuration/nonces/processes
    FrameTaken = 18, // consumer -> producer: producer credit (fl_credit.hpp), opt-in feature
    Bye = 7,        // either way: orderly shutdown
};

#pragma pack(push, 4)

struct MsgHeader {
    uint32_t magic;
    MsgType type;
    uint32_t payloadSize;
};

// First message on every connection, so a version mismatch is refused before
// any handle is duplicated into another process.
struct HelloMsg {
    uint32_t version;    // FL_VERSION of the sender
    uint32_t pid;
    uint32_t luidValid;  // nonzero if adapterLUID is meaningful
    uint32_t _pad; // feature word: support low16, required high16 (legacy zero)
    uint8_t  adapterLUID[8];
};

struct RingDescMsg {
    uint32_t width, height;
    uint32_t format;   // flFormat
    uint32_t poolSize;
    uint64_t generation; // flChannelInfo::generation - which ring this is

    // Windows: NT handles already duplicated into the receiving process, plus
    // a shared timeline fence pair.
    uint64_t texture[kMaxPool];
    uint64_t readyFence;    // producer signals, consumer waits
    uint64_t consumedFence; // consumer signals, producer waits

    // POSIX: the buffers themselves arrive as SCM_RIGHTS fds alongside this
    // message - an fd cannot be sent as a number - and these describe how to
    // interpret them. These legacy single-plane fields remain for Android;
    // Linux uses the plane arrays below.
    uint64_t stride[kMaxPool];
    uint64_t offset[kMaxPool];
    uint64_t modifier; // DRM format modifier, same for every slot
    uint32_t fourcc;   // DRM_FORMAT_*
    uint32_t _pad;
    // v4 Linux: all plane FDs, slot-major/plane-major, each independently owned.
    uint32_t planeCount[kMaxPool];
    uint64_t planeStride[kMaxPool][4];
    uint64_t planeOffset[kMaxPool][4];
};

struct GeometryMsg {
    uint32_t width, height;
    uint32_t format; // flFormat
    uint32_t _pad;
};

struct FrameReadyMsg {
    uint32_t slot;
    uint32_t _pad;
    uint64_t readyValue; // the ready-fence value that covers this frame
    int64_t  ptsNs;      // -1 when the producer does not timestamp
};

struct FrameReadyMetadataMsg {
    FrameReadyMsg frame;
    flFrameMetadata metadata;
};
static_assert(sizeof(FrameReadyMetadataMsg)==64,"metadata wire size");

#pragma pack(pop)

} // namespace fl
