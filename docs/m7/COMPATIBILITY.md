# FrameLink 1.0.0: compatibility and migration notes (M7.1)

## Version numbers

| Number | Value | What it governs |
|---|---|---|
| Release version | **1.0.0** | The source release, the CMake project version, the GStreamer plugin version (`gst-inspect-1.0 framelink`). |
| `FL_VERSION` (`framelink.h`) | **6** | The producer/consumer handshake. Peers must have the same `FL_VERSION`; a peer with another value is refused at connect. 1.0.0 interoperates with every FrameLink build at `FL_VERSION` 6, including pre-release revisions back to `a50841a`. |
| Linux soname | `libframelink.so.1` | New in 1.0.0 (pre-release builds had `libframelink.so.0.1.0`). Applications linked against a pre-release build must be relinked; source compatibility is unchanged. |
| Session wire features | bit 2 (producer credit) | Negotiated at connect without changing `FL_VERSION`. A consumer that enables credit refuses a producer that lacks it. |

## Compatibility promise (from the API freeze at `679fd97376`)

**Kept for all 1.x releases:**
- every exported name and signature;
- every struct layout and enum value in the public headers;
- GStreamer element names, properties, signals and their defaults.

The public headers are:
- `framelink.h`, `framelink_memory.h`, `framelink_session.h`, `framelink_slots.h`, `framelink_shared_cpu.h`, `framelink_shared_cpu_channel.h`, `framelink_vulkan.h`;
- on Windows: `framelink_d3d11.h`, `framelink_shared_cpu_win.h`;
- on Linux: `framelink_dmabuf.h`, `framelink_sync_fd.h`;
- on Android: `framelink_ahb.h`, `framelink_sync_fd.h`;
- the session library's `framelink_session_transport.h`, `framelink_session_context.h` and `framelink_memory_policy.h`.

A breaking change needs a new `FL_VERSION` and a documented migration.

**Not promised:**
- export ordinals;
- internal or uninstalled headers (`*_internal.h`);
- the test, bench and validation tools under `test/`, `tools/` and `samples/`.

`framelink_trace.hpp` is a C++ convenience header with no stability promise in 1.0.

**Pairing:** the GStreamer plugin (`gstframelink`) and the session library (`framelink_gst_session`) must come from the same build. They ship together.

Export lists are checked in CI against `tools/exports/{windows,linux}.txt`. Windows exports are `framelink.dll` 90, `framelink_gst_session.dll` 50 and `gstframelink.dll` 2. Linux exports are `libframelink.so` 85, `libframelink_gst_session.so` 48 and `libgstframelink.so` 2. The one export added since `679fd97376` is `flFrameConfirmed` (decision 3, below).

## Migrating from pre-release revisions

All API changes since the first freeze (`060c54e4`, 2026-11-17) are additive. The full list is in the [API freeze record](../m6/API_FREEZE_CANDIDATE.md). An application written against `060c54e4` builds unchanged.

Behaviour changes that callers can see:

| Change | Since | What to do |
|---|---|---|
| **A producer that dies mid-frame (decision 3, 1.0).** On Windows, `flAcquireFrame` no longer delivers frames whose ready fence reads `UINT64_MAX` (the producer's device is gone). It returns `FL_DISCONNECTED` instead. Before this change, a frame the producer never wrote could be delivered as valid. | 1.0 | Nothing for consumers without `FL_GPU_SYNC`. Frames that were in flight when the producer died are dropped, as for any peer death. |
| **New `flFrameConfirmed(channel, frame)`** (additive). `FL_GPU_SYNC` consumers receive a frame before it is ready and wait on their own queue. A producer that dies mid-frame releases that wait without its writes. | 1.0 | `FL_GPU_SYNC` consumers call it once their reads of the frame have completed, and discard the frame unless it returns `FL_OK`. Vulkan: `flVkFrameConfirmed`. |
| `FL_DEVICE_LOST` (12) is returned when the GPU device is reset or removed (Windows and Linux). On Android, resets are not visible to fences; detect them with your GL/Vulkan context's robustness query. | decision 13 | Treat it as "recreate your GPU objects and reconnect". It is distinct from `FL_DISCONNECTED`, which means the peer went away. |
| Coordinated GStreamer sources enable producer credit. A stalled consumer now gets counted, marked drops instead of the fatal "frame replaced before it was read". | decision 16 | Count drops from the consumer's discontinuity marks if you need them. No change is needed otherwise. |
| A peer's failure reaches the other side with one stable error message and a reason code (`fl_gst_session_peer_failure`). Every FrameLink flow error posts its own GStreamer error. | decisions 8–10 | Match on the stable messages ("FrameLink producer failed: …", "FrameLink peer closed or failed") instead of GStreamer's generic flow error. |
| `flVkImportImage` imports NV12 per plane on Linux by default. `FL_VK_IMPORT_COMBINED` requests the combined two-plane image, which reads wrong chroma on NVIDIA Linux at 4K. | 2026-11-30 | No change is needed. Use a fresh import per frame for CPU-written linear rings ([VULKAN.md](../VULKAN.md)). |
| `framelinkavsrc` registers `gpu-readback` on every platform. Where it is unavailable, setting it to true refuses to start. | 2026-11-19 | One pipeline description works everywhere. Do not set it on Windows or Android. |
| `flReconfigure` was removed before the freeze. Session epoch and cancellable calls are public (`fl_gst_session_open_local_av_epoch`, …). | 2026-11-19 | Reconnect with a new generation instead of reconfiguring. |
| A plugin from the `060c54e4` era does not load against a newer session library. | 2026-11-19 | Rebuild both together. |

## Deferred, not in 1.0

- **D2/D3:** the overload default and the copy fallback for a future convenience entry point. 1.0 adds no such entry point; profiles stay explicit, and CPU readback is opt-in.
- **`flReportDeviceLost`:** an application-reported device loss, added when a consumer needs it.
