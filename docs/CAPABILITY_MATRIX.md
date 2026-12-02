# FrameLink 1.0.0 capability matrix

This is the release capability scope (M7.1, decision 17). Each platform advertises only what it qualified, on the hosts named below, at `679fd97376`, the frozen API that 1.0.0 is built from. Nothing here carries over to other GPUs, drivers, OS builds or devices. A **limit** is a recorded failure that Jon judged acceptable for release; the failure itself stands. Sources: the [M6 acceptance review](m6/EVIDENCE_REVIEW_20261201.md) and [PLATFORM_LIMITS.md](m6/PLATFORM_LIMITS.md). Since that freeze, 1.0.0 changes one behaviour and adds one export, both for decision 3: a Windows producer that dies mid-frame no longer delivers its unwritten frame, and `flFrameConfirmed` lets `FL_GPU_SYNC` consumers check a frame ([compatibility](m7/COMPATIBILITY.md)). The suites pass at the release candidate ([M7.3](m7/clean-install/README.md)).

**Qualification hosts:**
- **Windows:** Windows 11 build 26300, NVIDIA RTX 5090, driver 32.0.16.1714, same adapter for both peers.
- **Linux:** NVIDIA RTX 3090.
- **Android:** a Mali-G52 tablet.

**Primary profile:** zero added delay. Pool 2, unread queue 1, output queue 1, latency 0.

**Gates (M6.2b):**
- zero video and audio arrivals over the frame period (17 ms at 60 fps, 34 ms at 30 fps);
- complete video and PCM;
- the exact A/V offset;
- memory growth ≤ 64 kB/min;
- flat handles and threads.

## Transport paths

| Path | Windows | Linux | Android |
|---|---|---|---|
| **Native GPU transport, two processes** (one allocation, no payload copy) | D3D11 shared textures, retained device owner: NV12 1080p60, NV12 4K30 and BGRA 4K30 pass 1800 s. **BGRA 1080p60 supported** under the host-scheduling assumption (single timing events). 4K30 under a 200 ms producer burst drops 3 counted frames: a **limit** | DMA-BUF: BGRA and NV12 at 1080p60 and 4K30 pass 1800 s | AHardwareBuffer: RGBA at 1080p60 and 4K30 pass 1800 s |
| **Negotiated shared CPU** (copy into shared memory) | BGRA and NV12: 4K30 pass; 1080p60 **supported** under the host-scheduling assumption (one miss each in 108,000) | BGRA and NV12 at 1080p60 and 4K30 pass | BGRA 1080p60, NV12 1080p60 and NV12 4K30 pass; BGRA 4K30 one late frame in 54,000: a **limit** |
| **CPU receiver from a GPU ring** | Not offered; use the shared-CPU path | GPU-staged BGRA 1080p60 and 4K30: no misses; consumer memory grows in 1–3.5 MB steps over the gate, a **limit**. NV12 not supported | RGBA 1080p60 and 4K30: 3 late frames per 30 min, a **limit**. At 4K30 bursts drop one counted frame, a **limit** |
| **Native two-hop relay with PCM** (producer → relay → consumer, no copy) | Native relay qualified. Decoded relay: 1080p60 short functional only; 4K30 **not qualified** | Qualified 40/40 with NVDEC. Rate cells: NV12 and BGRA at 1080p60 and 4K30 pass 1800 s | Qualified 40/40 with MediaCodec. Rate: RGBA and NV12 1080p30 and NV12 1080p60 pass; RGBA 1080p60 **not qualified** (one late audio block) |
| **GStreamer elements and A/V bins** (`framelinksink`/`src`, `framelinkavsink`/`avsrc`, bins) | Yes | Yes | Yes (GStreamer for Android) |
| **Vulkan import** (`framelink_vulkan.h`) | Yes; NV12 refused | Yes; NV12 imported per plane by default. CPU-written linear rings need a fresh import per frame | Yes |

## Reliability

| Behaviour | Windows | Linux | Android |
|---|---|---|---|
| Restart and reconnect, 100+ cycles, bounded growth | Native through the retained device owner (200 cycles, gated on 100–199); shared CPU. The legacy fresh-device reconnect **fails**: use the owner | Native and shared CPU | Native and shared CPU |
| Faults: endpoint death, consumer stalls, producer bursts, audio underruns, malformed metadata | Declared outcomes, explicit loss; limits above. A producer that dies mid-frame: its unwritten frame is refused (`FL_DISCONNECTED`); `FL_GPU_SYNC` consumers confirm with `flFrameConfirmed` ([decision 3](m7/decision3/README.md)) | Declared outcomes, explicit loss | Declared outcomes, explicit loss; limits above |
| GPU device loss | `FL_DEVICE_LOST` on context reset, whole-device reset and adapter removal | `FL_DEVICE_LOST` on context reset. The driver refuses a whole-device reset of the primary GPU | Not reported: Mali resets are invisible to fences. Detect them with the app's GL/Vulkan robustness query |
| Overload policy | Explicit per profile: counted, marked ring-full drops under producer credit. The default for a future convenience entry point (D2) is deferred | Same | Same |

## Observability

| Capability | Windows | Linux | Android |
|---|---|---|---|
| Opt-in tracing, measured overhead, loss detection | Yes | Yes | Yes |
| Frame identity through GPU completion and present submission, PCM and A/V offset (with vkrender as the consumer) | NV12 1080p60 | BGRA and NV12 1080p60 | NV12 720p60 and BGRA 360p60; the in-APK test producer is the limit |

## Not established by any test

- physical scanout;
- acoustic or physical lip sync;
- cold display wake and suspend/resume;
- audio route unplug;
- cross-adapter use;
- cross-host (remote) negotiation;
- fan-out to several consumers of one channel (use separate channels).

On Windows, a display power change during a stream stalls the NVIDIA driver for 50–180 ms. Holding the display awake while presenting avoids idle display-off, but it does not prevent this.
