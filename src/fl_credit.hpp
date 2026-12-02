#pragma once
// Producer credit (decision 16, A3): an opt-in bound on the producer by the
// consumer's unread queue. Without it the producer is bounded only by free
// slots, so a burst into a pool larger than the unread queue overwrites an
// unread frame. With it, the consumer reports each frame it takes (or
// discards) and its queue depth; the producer reserves a slot only while the
// frames it has submitted but the consumer has not taken stay below that
// depth. Otherwise it waits within its acquire
// timeout, and the caller's timeout policy (drop and count) applies.
//
// Report: consumer -> producer, after the ring handover and on every take,
// discard or depth change: a FrameTaken message on POSIX, a shared credit
// block on Windows. Values are the producer's ready values, which
// start at one per ring timeline; both sides reset at a new producer and at a
// reallocation, and the message order on the one socket keeps a stale value
// from crossing a reset. Negotiated as a required feature: a consumer that
// enables credit refuses a producer that cannot honour it.
#include "fl_protocol.h"
#include <atomic>
#include <cstdint>

namespace fl {

constexpr uint32_t ProducerCreditFeature = 2u;

#pragma pack(push, 4)
struct FrameTakenMsg {
    uint64_t takenValue; // every frame announced at or before this value is taken or discarded
    uint32_t depth;      // the consumer's unread queue depth
    uint32_t _pad;
};
#pragma pack(pop)

// Windows: the consumer's shared credit block, one per channel, handed to the
// producer with the ring (RingDescMsg::modifier, a POSIX-only field that older
// Windows peers leave zero). depth 0 means credit is off.
struct CreditBlock {
    std::atomic<uint64_t> taken{0};
    std::atomic<uint32_t> depth{0};
    uint32_t _pad = 0;
};
static_assert(std::atomic<uint64_t>::is_always_lock_free, "credit block is shared memory");

// Consumer side. Serialized by the channel's pendingMutex.
struct ConsumerCredit {
    bool enabled = false;
    uint64_t taken = 0;
    void reset() { taken = 0; }
    // Returns true when the value moved, so a message is due.
    bool note(uint64_t value) {
        if (value <= taken) return false;
        taken = value;
        return true;
    }
};

// Producer side. Used only on the producer's calling thread.
struct ProducerCredit {
    bool on = false;      // the consumer required credit at attach
    uint32_t depth = 1;   // the consumer's default receive queue until it says otherwise
    uint64_t taken = 0;
    void reset() { taken = 0; }
    // depth 0 turns credit off (the consumer disabled it); any other depth
    // turns it on, which also covers a consumer that enabled it after attach.
    void apply(const FrameTakenMsg& m) {
        if (m.takenValue > taken) taken = m.takenValue;
        on = m.depth != 0;
        if (m.depth) depth = m.depth;
    }
    // submitted: the producer's last ready value. Only submitted frames can
    // replace an unread one, so the producer's own reservations do not count:
    // a relay that pins every slot of its pool must still be able to reserve
    // them. A producer that acquires and submits one buffer at a time stays
    // within the queue exactly; one holding N reservations may exceed it by N-1.
    bool permits(uint64_t submitted) const {
        if (!on) return true;
        const uint64_t unread = submitted > taken ? submitted - taken : 0;
        return unread < depth;
    }
};

// Consumer: whether a credit report is due (the taken value moved, or force),
// and its content. Call with pendingMutex held, after the pending queue
// changed. The backend publishes it: a FrameTaken message on POSIX, a shared
// credit block on Windows (whose synchronous pipe cannot be written while its
// reader thread is blocked in a read).
template <class Channel> bool creditDue(Channel* ch, bool force, FrameTakenMsg& m) {
    if (!ch->credit.enabled) return false;
    const bool moved = ch->credit.note(ch->pending.discarded());
    if (!moved && !force) return false;
    m = {};
    m.takenValue = ch->credit.taken;
    m.depth = ch->pending.depth();
    return true;
}

} // namespace fl
