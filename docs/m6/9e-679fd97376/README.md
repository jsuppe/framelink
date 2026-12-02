# 9e on Linux and Android: the gates that changed, on `679fd97376`

Scope (Jon, 2026-12-01, [decision](../decisions-20261126.md#9e-and-android-9d-2026-12-01)): only what changed since each gate's evidence (producer credit, the Android copy hint, the NV12 per-plane import, loopback test listeners). Rerun here: suites, the fault campaign with growth, lifecycle, renderer identity. The rate cells are [M6.2e](../m62e-679fd97376/README.md), on the same revision. Kept on their recorded revisions: trace overhead and loss (6b), the native relay qualification and 1800 s relay cells.

Revision: the frozen `679fd97376` product code (`git diff 679fd97376..HEAD` of `src gst include test samples CMakeLists.txt` is empty; the runs are at `56545e5c`, docs only). vkrender PR #25 at `f2a8965`, pinned to `679fd973`, built against a clean FrameLink worktree at that revision. Drivers: [`run_linux.sh`](run_linux.sh), [`run_android.sh`](run_android.sh), each phase in order, Linux and Android in parallel on 2026-12-01 (17:06–21:56 and 17:06–20:40 UTC). Binary hashes: `*-binaries.sha256`; raw files (CSVs, traces) are hashed in `*/raw-sha256.txt` and kept off the repository. Every failure stands.

| Phase | Linux (RTX 3090) | Android (Mali-G52 tablet) |
|---|---|---|
| Suite | **206/206** | **153/155** (2 known skips) |
| Faults, native | BGRA 1080p60, BGRA 4K30, NV12 4K30, NV12 1080p60 (element): **75/75 each** | RGBA 1080p60 (element), RGBA 4K30: **75/75 each** |
| Faults, copy-out receiver | GPU-staged BGRA 1080p60 and 4K30: **70/70 each** | CPU RGBA 1080p60 **70/70**; CPU RGBA 4K30 **60/70** |
| Growth across faults, 100 cycles | **9/9** (native, shared CPU, GPU-staged; 1.3–3.2 KB/cycle) | **6/6** (native, CPU; 0.3–2.7 KB/cycle) |
| Lifecycle, 100 cycles | native **8/8**, shared CPU **8/8** (≤ 3.04 KB/cycle) | native **4/4**, shared CPU **8/8** (≤ 3.24 KB/cycle) |
| Held leases, 100 cycles | pass (0.005 KB/cycle) | pass (3.5 KB/cycle) |
| Renderer identity, 5 s | 1080p60 BGRA **5/5**, NV12 **5/5** | set 1 **0/5** (lock screen); set 2 **5/5** (below) |

**Android CPU 4K30, 60/70.** All 10 failures are one counted ring-full drop (359/360 submitted) under a 5-frame burst or a 50/200 ms audio stall, with recovery inside its limit. This is the Android CPU 4K30 limit Jon recorded in decision 16 ([PLATFORM_LIMITS.md](../PLATFORM_LIMITS.md)); b1 at `f1c78089` was 57/70.

**Linux renderer:** 300/300 identities matched through present submission in every capture, PCM complete; A/V offset at present submission p50 20.1–35.5 ms (max 28.2–44.3 ms), as in the 2026-11-27 dedicated-import record (29.8–35.7 ms).

**Android renderer, 0/5.** NV12 1280x720@60 ×3 and BGRA 640x360@60 ×2, latency 100 ms (the cells that passed on 2026-11-27). The tablet showed its secure lock screen when the phase started (20:35 UTC, after 3.5 h of bench runs; stay-awake on USB was on). The renderer started and its input was ready, the producer service reported `FAIL process deadline`, the renderer did not exit, and no traces were written. A test-host condition, recorded as failures.

**Android renderer, set 2, 5/5** (22:18–22:20 UTC, after Jon unlocked the tablet; the lock state was checked before each capture and was off). Same cells and APK: 300/300 identities matched through present submission in each, PCM complete; A/V offset p50 17.2–22.1 ms (max 30.7–35.3 ms), as on 2026-11-27 (19.4–22.7 ms). Set 1's failures stand; set 2 is a separate set under the corrected host condition, not a rerun over them. Files: [`android/renderer-set2/`](android/renderer-set2/).

## Shared-CPU 1800 s cells (2026-12-01 22:22 UTC, about 2 h)

These cells were missing from the first 9e and M6.2e passes and were run afterwards on the same builds (`tools/m6_bench_matrix.py --set shared-primary --seconds 1800`), Linux and Android in parallel, with the tablet unlocked at the start. They are gated under the M6.2b budget. Linux uses [`../m62e-679fd97376/gate.py`](../m62e-679fd97376/gate.py), including the exact A/V offset from the raw CSVs, which are hashed in `shared-cpu/linux/raw-sha256.txt`. Android is gated on the summary fields only: counts, misses and slopes. The matrix runner does not pull the raw CSVs from the device, so the exact A/V offset is not checked there. Files: [`shared-cpu/`](shared-cpu/).

| Cell | Linux | Android |
|---|---|---|
| BGRA 1080p60 | **pass**: 0 misses, arrival max 7.33 ms | **pass**: 0 misses, arrival max 16.14 ms |
| NV12 1080p60 | **pass**: 0 misses, max 3.34 ms | **pass**: 0 misses, max 14.83 ms |
| BGRA 4K30 | **pass**: 0 misses, max 24.54 ms | **fail**: 1 video arrival over 34 ms in 54,000 frames (max 35.07 ms, p99 23.06 ms); all frames and PCM complete, 0 audio misses, slopes flat |
| NV12 4K30 | **pass**: 0 misses, max 11.45 ms | **pass**: 0 misses, max 20.42 ms |

Every cell delivered all frames and all PCM, with memory slopes of at most 6.3 kB/min and flat handle and thread counts. The Android BGRA 4K30 failure stands. It is the only shared-CPU miss on Linux or Android at this revision. It is not attributed: there is no producer-side timing in the summary, and the raw files were not kept.
