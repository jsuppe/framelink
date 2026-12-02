# FrameLink 1.0.0

FrameLink moves video frames and PCM audio between processes on one machine. It hands over GPU allocations instead of copying pixels, and keeps the original timestamps and the A/V offset. 1.0.0 is a **source release** for Windows, Linux and Android: a tag, these notes, the capability matrix and the evidence behind it. No prebuilt binaries.

## What is in 1.0

- **C API** (`framelink.h` and the public headers listed in [COMPATIBILITY.md](COMPATIBILITY.md)): channels, rings, fences, read leases, shared-CPU channels, Vulkan import.
- **GStreamer elements:** `framelinksink` and `framelinksrc` for video, `framelinkaudiosink` and `framelinkaudiosrc` for PCM, and the A/V bins `framelinkavsink` and `framelinkavsrc`.
- **The session library**, `framelink_gst_session`: current-user rendezvous, authentication, negotiation, clock mapping.
- **Examples:** `framelink_gst_av`, with `--profile primary` for the qualified zero-added-delay profile, the C API samples, the Windows D3D decoder and the native relay.

## What each platform is qualified for

Each platform advertises only what it qualified, on named hosts: Windows with an RTX 5090, Linux with an RTX 3090, Android on a Mali-G52 tablet. The full scope is in the **[capability matrix](../CAPABILITY_MATRIX.md)**. In short:

| | Windows | Linux | Android |
|---|---|---|---|
| Native GPU transport (no payload copy) | D3D11, NV12 and BGRA | DMA-BUF, BGRA and NV12 | AHardwareBuffer, RGBA |
| Shared-CPU transport | BGRA, NV12 | BGRA, NV12 | BGRA, NV12 |
| Native relay with PCM | Yes; decoded relay short functional only | Yes, with NVDEC | Yes, with MediaCodec |
| GStreamer elements and A/V bins | Yes | Yes | Yes |
| Vulkan import | Yes (NV12 refused) | Yes | Yes |

Qualification: 1800 s cells at 1080p60 and 4K30, against the frame period with zero misses, complete video and PCM, the exact A/V offset, memory growth ≤ 64 kB/min, and flat handles and threads.

## Getting started

- [INSTALL.md](../INSTALL.md): build, install, `find_package(framelink)` and pkg-config. Checked from a clean checkout on all three platforms ([M7.3](clean-install/README.md)).
- [Integration guide](../GUIDE.md): choosing a path, the example per platform, deployment, sizing, diagnostics and troubleshooting.

## Compatibility

- **Versions:** release version 1.0.0; handshake `FL_VERSION` 6. 1.0.0 interoperates with every build at `FL_VERSION` 6.
- **Linux soname:** `libframelink.so.1`. Applications linked against a pre-release build must be relinked; source compatibility is unchanged.
- **Promised for all 1.x:** every exported name, signature, struct layout and enum value, and every element name, property and default. See [COMPATIBILITY.md](COMPATIBILITY.md) for migrating from pre-release revisions.

**Changes since the API freeze (`679fd97376`):**
- **Producer death on Windows (decision 3).** A producer that dies mid-frame no longer has its unwritten frame delivered as valid. `flAcquireFrame` returns `FL_DISCONNECTED` instead.
- **New `flFrameConfirmed`** (and `flVkFrameConfirmed`). `FL_GPU_SYNC` consumers call it after their reads complete, and discard the frame unless it returns `FL_OK`.
- **The example producer opens its connection before streaming** (`connect-timeout-ms`). A lazy open on Windows costs about 160 ms at startup ([diagnosis](source-drift/README.md)).

## Known limits

This list covers two kinds of item, with details in [PLATFORM_LIMITS.md](../m6/PLATFORM_LIMITS.md) and the [capability matrix](../CAPABILITY_MATRIX.md):
- **Limits:** recorded failures that Jon judged acceptable for 1.0. The failures themselves stand.
- **Not qualified:** configurations 1.0 does not advertise.

**Windows:**
- **4K30 native under a 200 ms producer burst** drops 3 counted frames.
- **1080p60 is supported under a host-scheduling assumption.** Native BGRA 1080p60 and shared-CPU 1080p60 had single timing events in 30-minute runs.
- **Decoded relay** is qualified at 1080p60 as a short functional run only; 4K30 is not qualified.
- **The legacy fresh-device reconnect fails.** Reconnect through the retained device owner.
- **A display power change** during a stream stalls the NVIDIA driver for 50–180 ms.

**Linux:**
- **The GPU-staged CPU receiver** (BGRA 1080p60 and 4K30): consumer memory grows in 1–3.5 MB steps over the memory gate.
- **The driver refuses a whole-device reset** of the primary GPU, so only context resets report `FL_DEVICE_LOST`.

**Android:**
- **CPU receiver** (RGBA 1080p60 and 4K30): 3 late frames per 30 minutes. At 4K30, bursts drop one counted frame.
- **Shared-CPU BGRA 4K30:** one late frame in 54,000.
- **Native relay RGBA 1080p60** is not qualified (one late audio block).
- **GPU resets** are not reported (Mali). Use your context's robustness query.

**Not established by any test:**
- physical scanout;
- acoustic lip sync;
- cold display wake and suspend/resume;
- audio route unplug;
- cross-adapter use;
- cross-host negotiation;
- fan-out of one channel to several consumers.

**Deferred:** the overload default for a future convenience entry point (D2/D3), and `flReportDeviceLost`.

## Evidence

- [Requirements to tests](REQUIREMENTS_TESTS.md): each capability, the CTest tests that guard it and its qualification evidence.
- [M6 acceptance review](../m6/EVIDENCE_REVIEW_20261201.md), with its correction for decisions 3, 4 and 7.
- **M7 records:**
  - [decision 3](decision3/README.md)
  - [decision 4](decision4/README.md)
  - [decision 7, sinks that hold frames](sink-hold/README.md)
  - [the startup stall](source-drift/README.md)
  - [the primary-profile example](examples/README.md)
  - [clean install](clean-install/README.md)
