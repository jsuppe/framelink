# NV12 chroma reading zeros through a kept Vulkan import (NVIDIA Linux) — 2026-11-30

The M6 roadmap's "NV12 per-plane chroma check". The 6a record ([renderer-identity-6a](../renderer-identity-6a/README.md)) and decision 11 found that at NV12 4K30 a long-lived Vulkan import of a FrameLink ring slot read the chroma plane as zeros past its first 64 KiB in the first frames, while the CPU and a fresh import read it correctly. They attributed this to the **per-plane** import, whose chroma image binds at an offset and so cannot be dedicated, and `framelink_vulkan.h` and [VULKAN.md](../../VULKAN.md) carry that as a known limit with the advice to re-import per-plane NV12 each frame. This check tested that attribution. Host: RTX 3090, driver 580.178.04 (`gpu.txt`); revision `e4d3f9e3`. **Diagnostic only; no product change.**

## Two programs

- **[`nv12_import_repro.cpp`](nv12_import_repro.cpp)**, no FrameLink: linear GBM NV12 buffers as FrameLink's `FL_MAP_CPU` rings allocate them (GBM refuses `RENDERING | LINEAR` for NV12, so linear only, as FrameLink falls back to), written on the CPU, imported once and kept, then read back on the GPU each round (a grid of luma and chroma texels, including chroma rows past the first 64 KiB). Three imports:
  - `per-plane`: FrameLink's `FL_VK_IMPORT_PLANES` path (R8 luma dedicated at offset 0; R8G8 chroma as a second, non-dedicated import of the same buffer, bound at the chroma offset);
  - `combined`: one `G8_B8R8_2PLANE_420` image over the buffer, dedicated (FrameLink's default when the driver can import it, which it can here);
  - `separate`: luma and chroma in two buffers, each dedicated at offset 0.
  On a bad read it also checks the chroma on the CPU and through a fresh import.
- **[`fl_nv12_import_probe.cpp`](fl_nv12_import_probe.cpp)**, through FrameLink: an `FL_MAP_CPU | FL_VULKAN_IMPORT` NV12 channel, a producer writing luma and chroma with `flImageMapPlanes`, a consumer keeping one `flVkImportImage` import per slot with the relay harness's settings (`TRANSFER_SRC`, `FL_VK_IMPORT_NO_VIEW`), and the same readback every frame. Default, `FL_VK_IMPORT_PLANES` and `FL_VK_IMPORT_COMBINED`.

Build: `g++ -O1 -std=c++17 nv12_import_repro.cpp -I/usr/include/libdrm -lgbm -lvulkan`; the probe also `-Iinclude -lframelink`. Hashes: `binaries.sha256`.

## Results

**Standalone** (`standalone-first.log`, `nv12-repro-matrix.log`, `nv12-repro-lazy.log`, `nv12-repro-flags.log`, `nv12-repro-wide.log`):

| Import | 1080p, 2 and 7 buffers | 4K, 2, 4, 7 and 14 buffers |
|---|---|---|
| per-plane | pass | pass |
| separate | pass | pass |
| combined (dedicated) | pass | **fail, every run and round**: buffer 1 reads chroma zeros below its first rows (64/144 texels right, 80 zero), buffer 2 reads all chroma zeros; buffer 0 and buffers 3–13 are right; luma always right |

The combined failure is the same with the buffers filled before or after import, imported up front or each just before its first read, and with sampled or transfer-only usage. On every bad read the CPU holds the right chroma (144/144) and a fresh import of the same buffer reads it right (144/144) (`standalone-cpu-and-fresh.log`). The kept import stays wrong in every later round.

**Through FrameLink** (`nv12-fl-probe.log`, `nv12-fl-probe-wide.log`): every case correct. 4K and 1080p, pool 4, 24 frames; 4K with pools 2, 4 and 7, 120 frames, default (which takes the combined path) and per-plane.

## Findings

1. **The zeros are a combined-import effect, not a per-plane one.** Without FrameLink, a kept dedicated `G8_B8R8_2PLANE_420` import of linear NV12 at 4K reads chroma zeros past its first rows for two buffers of each set, with the same signature as 6a and decision 11: the storage is right, a fresh import is right, the kept import stays wrong. The per-plane import, and two separate buffers, read correctly in every case.
2. **The earlier attribution was wrong.** The relay harness that saw the zeros imports with `TRANSFER_SRC` and default flags; on this driver that is the combined path (the FrameLink probe with the same settings reports "path combined"). The 6a record, VULKAN.md and the `framelink_vulkan.h` comment name the per-plane import instead. The 6a record carries a correction; the guidance in VULKAN.md and `framelink_vulkan.h` (which tells applications to re-import per-plane NV12) goes to Jon, because what it should advise is a choice.
3. **FrameLink's own ring did not show it** in 15 probe runs (in one process), so the trigger that made the relay's ring hit it in its first frames, and these two standalone buffers hit it permanently, is not established. Where it applied it was the combined import, which FrameLink chooses by default for NV12.

## Not established

- Why the combined import goes wrong, why for those buffers, and why FrameLink's ring (in one process) avoided it while the relay's did not.
- Whether other drivers or GPUs do this.
