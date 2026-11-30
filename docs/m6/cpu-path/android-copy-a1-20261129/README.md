# Decision 16 (A1): what sets the Android frame copy — 2026-11-29

The Android burst diagnostic ([android-intake](../../fault-coverage/burst-transport/android-intake/README.md)) found the producer's copy into the ring taking about 4.2–4.9 ms per 1080p RGBA frame (8.3 MB, about 2 GB/s). A1 asked whether that is the device's memory bandwidth or the AHardwareBuffer mapping. **Diagnostic only; no product change.** Host: TCL 8483A (MT6768: 6x Cortex-A55 cpu0–5, 2x Cortex-A75 cpu6–7; Mali-G52), Android 15.

Probe: [`fl_ahb_copy_probe.cpp`](fl_ahb_copy_probe.cpp), built standalone with the NDK (`aarch64-linux-android33-clang++ -O2 -std=c++17 -static-libstdc++ ... -landroid -lnativewindow`; hash in `probe.sha256`). It copies a 1920x1080 RGBA frame row by row, as the sink's `copyPixels` does, between heap buffers or into an AHardwareBuffer locked for CPU write, as the producer does.

## Back to back (`back-to-back.txt`, 120 copies per case)

| Copy, one thread | Big core (A75) | Little core (A55) |
|---|---|---|
| heap → heap | 1.59 ms (5.2 GB/s) | 1.99 ms (4.2 GB/s) |
| heap → AHB, read hint `RARELY` | 1.89 ms | 1.98 ms |
| heap → AHB, read hint `OFTEN` (FrameLink's choice) | 1.61 ms | 2.01 ms |

- **The mapping is not the cost:** with the cached hint a copy into the AHB runs at heap speed. Lock plus unlock is under 0.1 ms.
- **More threads are slower** (2 and 4 threads: 2.3–4.1 ms): one core already saturates the copy; this is not a lever.

## Paced at 60 fps (`paced.txt`, `paced-hint-targets.txt`, 300 copies)

One lock, copy and unlock every 16.7 ms, from a source rewritten each frame, as a paced producer does:

| Paced copy | p50 | p95 |
|---|---|---|
| unpinned (the scheduler's choice) | **5.30 ms** | 5.48 ms |
| pinned to a little core | 5.36 ms | 5.78 ms |
| pinned to a big core | 2.50 ms | 2.67 ms |
| unpinned, `APerformanceHint` session, target 16.7 ms | 3.91 ms | 5.40 ms |
| unpinned, `APerformanceHint` session, target 4.0 ms | 2.55 ms | 3.63 ms |
| unpinned, `APerformanceHint` session, target 2.5 ms | **2.45 ms** | 2.84 ms |
| unpinned, `sched_setattr` uclamp_min 512 | refused (`EPERM` for the shell user) | |

## Findings

1. **The copy is set by where and how fast the thread runs, not by bandwidth or the mapping.** Paced once per frame, the copying thread looks lightly loaded, so the scheduler keeps it on a little core at a low clock: 5.3 ms. Back to back, the same little core clocks up and copies in 2.0 ms; a big core copies paced in 2.5 ms. The bench's 4.2–4.9 ms sits in this range.
2. **An `APerformanceHint` session on the copying thread halves it** when its target is the copy's budget (2.5 ms target: 2.45 ms p50, 2.84 ms p95), matching a big core without pinning. A target of one frame period helps little, because the work already fits it.
3. The API is NDK level 33 (Android 13); FrameLink's Android build targets 29, so a product use would load it at run time and do nothing below 33. uclamp needs privileges an app does not have.

## Not established

- The effect inside FrameLink's own copies (the producer sink's copy-in, the CPU receiver's copy-out) and on the burst drain and the CPU receiver's recovery margin (B1); this probe copies in isolation.
- Power and thermal cost of the hint over an 1800 s run.
- Other devices and Android versions.
