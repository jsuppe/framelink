# Steady consumer RSS growth: bisected to a harness diagnostic (decision 15, 2a)

Jon chose to bisect the steady consumer RSS growth found while checking option A ([`../feed-startup/`](../feed-startup/README.md#steady-consumer-growth-found-during-the-check-not-caused-by-a)): about 330 kB/min at 1080p60 on the Linux GPU-staged receiver, absent from the 2026-11-25 record at `4f40c517`.

**It is the test harness, not FrameLink.** The first bad commit is `e9feda4f` (2026-11-26, "M6.4 diagnostic: what sets FrameLink's burst intake on Android"). That commit made the bench's consumer put a GStreamer weak reference on every video buffer in the `appsink` callback, to time when the buffer is freed. The GPU-staged receiver reuses its few output buffers and frees them only at teardown, so every frame's weak reference stays attached to one of those buffers: about 70 bytes per frame of anonymous malloc heap, which matches the growth seen in `smaps`.

## Bisect

Each revision is built separately (bench and plugin, Release) in its own worktree and run for 240 s at 1080p60 with the GPU-staged profile of [`../../../cpu-path/linux-gpu-readback-rate/run_cells.sh`](../../../cpu-path/linux-gpu-readback-rate/run_cells.sh). The consumer RSS slope is fitted over 60–230 s. A slope of 100 kB/min or more is bad. Scripts: [`bisect.sh`](bisect.sh), [`test-rev.sh`](test-rev.sh) (set `REPO`, `B` and `SYSROOT`). The search is over the 61 first-parent commits in `4f40c517..92a75664`.

| Revision | Position | Consumer RSS slope | Verdict |
|---|---|---|---|
| `4f40c517` | 0 | 7 kB/min | good (endpoint) |
| `92a75664` | 61 | 223 kB/min | bad (endpoint) |
| `4e12193b` | 30 | 223 kB/min | bad |
| `8b101f2d` | 15 | 223 kB/min | bad |
| `4d6b89d6` | 7 | 7 kB/min | good |
| `1a87145d` | 11 | 223 kB/min | bad |
| `69fe637f` | 9 | 7 kB/min | good |
| `e9feda4f` | 10 | 221 kB/min | **first bad** |

Per-revision summaries and RSS series: [`bisect/`](bisect/). `e9feda4f` changes only the bench (`test/fl_gst_av_bench.cpp`, `test/fl_gst_av_harness.h`) and documents; no plugin or library code.

## Fix (test only)

Buffer-lifetime tracking is now off by default and runs only with a new bench flag, `--buffer-life` (passed on to the child processes). Without the flag the bench reserves no `bufferLife` record, takes no weak references and prints neither `video.buffer_life_after_callback.ms` nor `video.buffer_alive_at_end`. The per-frame reference-count histogram (`video.callback_refcount_hist`) is unchanged. Reproducing the `e9feda4f` buffer-lifetime tables needs `--buffer-life`.

The harness is shared with the Windows test code, so this change is part of the Windows requalification (decision 14).

## Results with the fix (bench `84067915ad1e0460`, plugin `3525bf279b1763ec`)

- **240 s check, 1080p60** ([`check/`](check/)): without the flag, 7 kB/min (fit 60–230 s, as in the bisect), 14400/14400 frames, 0 misses; with `--buffer-life`, 224 kB/min, also 0 misses. With the flag the buffer lifetimes show the cause directly: median 120 s and max 240 s after the callback, so buffers live until teardown and carry every weak reference taken on them until then.
- **1800 s GPU-staged cells** ([`rate/`](rate/)), against the 2026-11-25 record at `4f40c517` ([`../../../cpu-path/linux-gpu-readback-rate/`](../../../cpu-path/linux-gpu-readback-rate/README.md)):

  | Cell | Frames, misses | Arrival p50 / max | Consumer RSS, fit 60–1790 s | Summary slope | 2026-11-25 record | Before the fix (`30c64032`) |
  |---|---|---|---|---|---|---|
  | 4K30 | 54000/54000, 0 | 15.61 / 21.46 ms | 55 kB/min | 64.66 kB/min | 55 fit, 64.66 summary | 202 fit, 217.87 summary |
  | 1080p60 | 108000/108000, 0 | 7.98 / 14.47 ms | 110 kB/min | 227.17 kB/min | 110 fit, 227.17 summary | 358 fit, 414.95 summary |

  Both cells are complete, with every frame's content checked, no mismatches or missing frames, and 0 slot drops.
- **The gradual growth is gone.** After 60 s, the per-second changes under 64 kB add up to 108 kB in each cell. Before the fix they added up to 4152 kB (1080p60) and 2416 kB (4K30).
- **The steps are unchanged.** What remains is the pattern already recorded on 2026-11-25: a few 1–3.5 MB steps at the same moments as before (4K30: 1068 s; 1080p60: 534 s and 1627 s). Their cause is still open, as it was in that record. The fitted slopes are those steps.
- **Linux suite:** 203 passed, 1 skipped (`read_lease_egl_delayed_completion`), the same as at `654936f8`.

## Earlier numbers affected

From `e9feda4f` (2026-11-26) to this fix, the bench's at-rate consumer (`consumerChild`, which always records) took the weak references. Consumer RSS slopes measured by at-rate runs in that window, on any platform, include this artifact. How much depends on how long the receiver keeps its output buffers: a receiver that frees each buffer within a frame or two (the CPU receivers measured in `e9feda4f`, freed about 16–17 ms after the callback) carries only a few references at a time. The steady growth was seen only on the Linux GPU-staged receiver, whose output buffers live until teardown. The growth gate's lifecycle runs (`lifecycleChild`) do not record and are not affected.

## Raw files

The raw consumer and producer outputs and CSVs of the 1800 s cells and the 240 s checks, and the suite log, are not committed; their SHA-256 hashes (29 files) are in [`raw-sha256.json`](raw-sha256.json). Binary hashes: [`linux-binaries.sha256`](linux-binaries.sha256). GPU: `rate/gpu.txt`.
