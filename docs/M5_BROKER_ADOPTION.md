# Broker-to-GIO connected stream seam

This increment connects trusted platform session discovery to the existing
playback receiver without changing desktop private-directory rendezvous.
It is **not yet the Android cross-app A/V demo**.

`PlaybackOptions::sessionProvider` is optional. When supplied, both `resolve`
and `connect` callbacks are required. The adapter must outlive `runPlayback`.

- `resolve` supplies a fresh broker lease and endpoint key on each retry.
  The port is unused by this path. Never recycle a revoked lease/key.
- `connect` returns a full owning `GSocketConnection` reference, with separate
  byte-stream connections for control (`C`) and GDP audio (`A`).
- The playback receiver still authenticates each connection. Audio HMAC keys
  remain derived from the negotiated session identity and generation.
- Android JNI can detach a ParcelFileDescriptor and pass the owned descriptor
  to `av::adoptConnectedStreamFd`. This helper consumes the descriptor on every
  success/failure path, rejects non-stream or unconnected descriptors, sets
  close-on-exec and finite socket I/O timeouts. Do not pass a borrowed `getFd()`.
- Broker death/revoke should **shutdown** retained descriptor duplicates;
  closing a duplicate alone does not interrupt the adopted connection.
- Callbacks must obey their passed timeout. This is a synchronous API, not a
  mechanism that can forcibly interrupt an arbitrary blocking callback.
- AHB native handle transfer remains on a different channel; the Binder spike's
  SOCK_SEQPACKET pair cannot directly carry GDP's byte-stream protocol.

## Verified by this increment

Linux GIO adoption tests cover byte transfer, descriptor rejection/cleanup,
explicit shutdown revocation, peer-death EOF, mutual authentication, rotated
lease key rejection and wrong-role rejection. Desktop receiver/producer builds
prove the optional API does not require a provider for existing callers.

## Remaining integration

A real Android adapter must allocate/delegate separate STREAM pairs, implement
lease ownership/death/generation tracking, run the existing producer protocol
on the other ends, and bridge video channel ownership. No SELinux or filesystem
permission relaxation is involved. The producer now offers `runBrokerProducer(ProducerOptions, error)` for one
lease/session. Its provider returns server ends and applies the existing server
HMAC handshake, including the session-derived audio key. Desktop CLI listener
behavior is unchanged. Production JNI wiring of the two adapters remains next. The receiver remains on its existing video channel;
this seam does not by itself adopt FrameLink video-ring handles.

## Producer provider increment

`runBrokerProducer` validates options, resolves one lease, then consumes C/A
server endpoints through the same `SessionProvider` contract. It is synchronous;
the broker must shutdown retained descriptor duplicates on cancellation/revoke.
No new authentication protocol or PCM framing is introduced. FrameLink video
still uses its existing channel path; this API alone does not bypass Android's
cross-UID pathname restrictions.

`broker_producer_stream` runs the actual 20-frame producer/receiver protocol on
two Unix STREAM pairs, verifies session/clock/end callbacks, and proves a wrong
root key fails before session admission. This is a Linux integration test using
the regular video ring, not an Android cross-app playback claim.

The signed Binder spike now delegates **two distinct STREAM pairs** independently
of its AHB SEQPACKET grant. C/A identity, replacement, stale-owner revoke, remote
owner death and shutdown EOF are device-tested. Its native role-byte exchange is
only a lease test; it does not pretend to be the authenticated GDP protocol.
Production APK JNI still needs fresh secret provisioning, provider binding and
the FrameLink video channel bridge before M5 cross-app A/V is complete.
