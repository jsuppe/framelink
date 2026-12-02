# NV12 chroma reading zeros through a kept Vulkan import (NVIDIA Linux) — 2026-11-30

The M6 roadmap's "NV12 per-plane chroma check". The 6a record ([renderer-identity-6a](../renderer-identity-6a/README.md)) and decision 11 found that at NV12 4K30 a long-lived Vulkan import of a FrameLink ring slot read the chroma plane as zeros past its first 64 KiB, while the CPU and a fresh import read it correctly. They attributed this to the **per-plane** import, whose chroma image binds at an offset and so cannot be dedicated; `framelink_vulkan.h` and [VULKAN.md](../../VULKAN.md) carry it as a known limit with the advice to re-import per-plane NV12 each frame. Jon chose to investigate the trigger, then (2026-11-30) to make the per-plane import the Linux default. Host: RTX 3090, driver 580.178.04 (`gpu.txt`); revision `e4d3f9e3`. **Diagnostic only; no product change.**

## Result

**On this driver, `flVkImportImage`'s default NV12 import reads wrong chroma at 4K in the second and third slots a device imports, on every frame, and the per-plane import does not.** The default takes the combined path (one dedicated `G8_B8R8_2PLANE_420` image), because the driver can import linear NV12 that way. In each Vulkan device:

| Import, in the order made | Chroma read through the kept import |
|---|---|
| 1st | correct |
| 2nd | correct in its first rows, zeros below (64 of 144 sampled texels right, 80 zero) |
| 3rd | all zeros |
| 4th and later | correct |

The CPU holds the right chroma, and a fresh import made later (the 4th or later in the device) reads it correctly; a fresh import made as the 3rd reads zeros. Luma is always correct. 1080p is not affected. The per-plane import (`FL_VK_IMPORT_PLANES`) and two separate buffers read correctly in every case.

The relay harness that saw the zeros in decision 11 and 6a imports with `TRANSFER_SRC` and default flags, which on this driver is the combined path. **The earlier attribution to the per-plane import was wrong**; the 6a record carries a correction.

## Programs

- **[`fl_nv12_import_probe.cpp`](fl_nv12_import_probe.cpp)**, through FrameLink: an `FL_MAP_CPU | FL_VULKAN_IMPORT` NV12 channel; a producer writing luma and chroma with `flImageMapPlanes`, in batches of pool − 2 frames that stay unread so they land in distinct slots; a consumer keeping one `flVkImportImage` import per slot with the relay harness's settings (`TRANSFER_SRC`, `FL_VK_IMPORT_NO_VIEW`), reading back a grid of luma and chroma texels (including chroma rows past the first 64 KiB) every frame.
- **[`nv12_import_repro.cpp`](nv12_import_repro.cpp)**, without FrameLink by default: linear GBM NV12 buffers as FrameLink allocates them, imported and kept, read back each round; `per-plane`, `combined` and `separate` (two buffers) imports. Options isolate each difference from the probe: `--reverse`, `--nondedicated`, `--dummy K`, `--lazy`, `--interleave`, `--release`, `--legacy` (no synchronization2), `--transfer-only`, `--plane-barrier`, and, built with `-DWITH_FRAMELINK`, `--framelink-ring` (FrameLink-allocated slots), `--fl-extensions` and `--fl-import` (FrameLink's own `flVkImportImage`). On a bad read it checks the CPU and a fresh import.

Build: `g++ -O1 -std=c++17 nv12_import_repro.cpp -I/usr/include/libdrm -lgbm -lvulkan` (add `-DWITH_FRAMELINK -Iinclude -lframelink` for the FrameLink options); the probe `-Iinclude -lframelink -lvulkan`. Hashes: `binaries.sha256`.

## Evidence

**Through FrameLink** (`nv12-fl-probe-slots.log`, 4K unless stated):

| Import | Pool | Slots imported | Result |
|---|---|---|---|
| default (combined) | 4 | 2 | **15/30 frames bad** (slot 1) |
| default (combined) | 7 | 5 | **12/30 bad** (slots 1 and 2) |
| `FL_VK_IMPORT_COMBINED` | 7 | 5 | **17/42 bad** (slots 1 and 2) |
| default (combined) | 16 | 14 | **6/42 bad** (slots 1 and 2) |
| `FL_VK_IMPORT_PLANES` | 4, 7 | 2, 5 | pass |
| default and planes, 1080p | 7 | 5 | pass |

**Without FrameLink** (`standalone-first.log`, `nv12-repro-*.log`, `nv12-trigger-*.log`): the combined import fails the same way at 4K with 2 to 14 buffers and passes at 1080p; per-plane and separate pass everywhere. The failing imports follow import order, not allocation (`--reverse`: the 2nd and 3rd imported buffers fail; `--dummy`: unchanged). Not the cause: dedicated versus not, write before or after import, all imports up front versus each before its first read, interleaved write–import–read, release barriers, legacy barriers without synchronization2, transfer-only usage, the barrier's aspect, FrameLink-allocated buffers, FrameLink's device extensions, or FrameLink's own `flVkImportImage` (all still fail).

**Correction to this record's first version** (`1c51fae3`): it reported FrameLink's own ring reading correctly in 15 probe runs. That probe produced and consumed one frame at a time, so every frame reused slot 0 and only one import was ever made (`nv12-fl-probe.log`, `nv12-fl-probe-wide.log`). Those runs say nothing about later imports.

## Change (Jon, 2026-11-30)

`flVkImportImage` imports NV12 per plane on Linux whenever both planes can be imported for the requested usage; combined only with `FL_VK_IMPORT_COMBINED` or when the planes cannot be. The header comments and [VULKAN.md](../../VULKAN.md) now name the limit on the combined import. New test `vulkan_nv12-slots` (Linux; skips elsewhere): a CPU-written 4K NV12 ring, pool 7, frames in batches of 5 so 5 slots are imported and kept, every frame compared byte for byte; it passes (5 per-plane imports, 20 frames), and its negative control `FL_VK_NEGATIVE=combined-nv12` fails (frame 4, slot 3: chroma `0,0` at row 17). Suites at `e5f609d9` (`suites/`): Linux 206/206 (1 skip), Android 153/155 (2 skips, one this Linux-only test), Windows 200/200 (this test skipped).

## Not established

- Why the driver's 2nd and 3rd combined NV12 imports in a device read this way, and why from 4K; whether the boundary is the chroma plane's size or offset.
- Other drivers and GPUs; Android and Windows do not use this path (Windows refuses NV12 for Vulkan; Android imports NV12 as an external format).
