# Decision 16 (B1): copy-out receivers rerun with credit and the copy hint — 2026-11-30

Jon chose B1: keep the 3-frame recovery limit, rerun the Android CPU receiver's fault cases after A3 (producer credit) and A1 (the copy hint), and set that path's budget from the new margin ([decision](../../../decisions-20261126.md#decision-16-android-burst-headroom-and-the-android-cpu-recovery-margin-2026-11-29)). Profile: pool 2, unread queue 1 (Jon, 2026-11-30). Revision `f1c78089` (product), driver at `dcf825e1`. Android bench `e5efbaacfb1f1074`; Linux bench `84067915ad1e0460`, plugin `f812c9778826f65f`, library `e4d4e323aebdaf41`.

## Outcomes redeclared from pilots (`pilot/`)

Producer credit changes what a stall or burst does on the copy-out receivers (Linux GPU-staged, Android CPU), which free the slot as they copy: the producer is bounded by the one-frame unread queue, waits up to `buffer-wait-ms`, then drops and counts. One pilot per cell and case, then the declaration in `../run_cells.sh`:

| Cell | 200 ms consumer stall | 200 ms producer burst |
|---|---|---|
| Linux GPU-staged, 1080p60 / 4K30 | counted drop (pilot passed) | counted drop: the bench's two-buffer GPU-staged feed drops 11 / 5 frames before FrameLink, all counted and seen by the content check |
| Android CPU, 1080p60 | counted drop (9 drops, passed) | absorbed (passed, drain 6.32 ms) |
| Android CPU, 4K30 | counted drop (3 drops, passed) | counted drop (4 ring-full drops, 356/360 frames) |

Before credit these were the consumer's replacement failure and `replaced-or-counted-drop`. An earlier Android pilot attempt used a shell expansion the device's `sh` does not support, so the bench received invalid arguments (rc=2) and ran nothing; the script was fixed and the pilots above are its first runs.

## Results, 5 runs per case

| Cell | Pass | Failures |
|---|---|---|
| Linux GPU-staged BGRA 1080p60 | **70/70** | |
| Linux GPU-staged BGRA 4K30 | **70/70** | |
| Android CPU RGBA 1080p60 | **68/70** | burst200-3: 2 counted drops, recovery 16 frames against 15; burst5-5: 1 counted drop |
| Android CPU RGBA 4K30 | **57/70** | 13 runs, each exactly 1 counted drop where absorbed was declared: burst5 4/5, astall50 4/5, astall200 5/5 |

**The recovery margin B1 was about is gone.** Every recovery is within its limit:

| Android CPU | First campaign (2026-11-28) | Now |
|---|---|---|
| burst5 | 9/10 failed (1080p60 4/5, 4K30 5/5), 97–359 frames to recover | 0 frames at both sizes |
| stall5, 4K30 | 2/5 failed, then 5/5 | 5/5 pass |
| astall50, 4K30 | 1/5 failed (124 deadline misses) | recovery 2–3 frames (limit 7) |

**What remains is one counted frame at 4K30.** A 4K copy-out takes longer than the producer's 5 ms `buffer-wait-ms`; when queued frames arrive back to back the producer waits that long for credit and then drops one frame, counted (`ring-full-drops=1`) and marked to the consumer. 359/360 frames, recovery inside the limit, no silent loss.

**Jon (2026-11-30): recorded as a 4K limit.** The declarations stay; the Android CPU receiver at 4K30 is documented as dropping one counted frame under bursts and audio stalls ([PLATFORM_LIMITS.md](../../../PLATFORM_LIMITS.md)). Not chosen: a longer `buffer-wait-ms` on the copy-out path (to be measured first), or declaring absorbed-or-counted-drop. The two 1080p60 failures are not covered by that limit and stand.

## Files

- `pilot/`: the pilot driver, summaries and run logs.
- One directory per cell: summaries and `run.log`.
- `linux-binaries.sha256`, `android-binaries.sha256`.
- `raw-sha256.json`: the 1896 raw outputs, CSVs and stdout files, retained outside the repository.
