# M6.2e: final 1800 s cells on `679fd97376` (Linux and Android)

Budget: M6.2b, Jon's choice of 2026-12-01, frozen before these runs ([decision](../decisions-20261126.md#m62b-the-budget-that-accepts-the-primary-profile-2026-12-01)) and applied by [`gate.py`](gate.py): zero video and audio arrivals over the frame period (17 ms at 60 fps, 34 ms at 30 fps), complete video and PCM counts, the exact A/V offset (one constant PTS mapping, `tools/m6_raw_timing.py`), memory slopes ≤ 64 kB/min and handle/thread slopes within limits on both processes. Percentiles and CPU are reported, not gated.

Revision: the frozen `679fd97376` (`m6-windows-api-freeze-2`); no product change since (`git diff 679fd97376..HEAD` of `src gst include test` is empty). Profile ([`run_cells.sh`](run_cells.sh)): pool 2, unread queue 1, output queue 1, latency 0, transport only, no output preroll, raw timing, 1800 s, cells one after another. Run 2026-12-01 12:41–15:41 UTC (Linux) and 12:41–14:41 UTC (Android), in parallel on separate hosts. Binary hashes, host load at start and end, per-cell summaries, gate verdicts and hashes of the raw files are in [`linux/`](linux/) and [`android/`](android/). Every result stands; nothing is rerun.

## Supported cells (native receiver): 6/6 pass

| Cell | Frames | Video arrival p95 / max | Consumer / producer CPU | Memory consumer / producer |
|---|---|---|---|---|
| Linux native BGRA 1080p60 | 108000, 0 misses | 5.49 / 6.44 ms | 4.97 / 34.31 % | 3.23 / 3.23 kB/min |
| Linux native NV12 1080p60 | 108000, 0 | 3.63 / 4.05 ms | 5.06 / 14.89 % | 3.23 / 3.23 |
| Linux native BGRA 4K30 | 54000, 0 | 14.01 / 17.24 ms | 1.47 / 44.52 % | 3.23 / 3.23 |
| Linux native NV12 4K30 | 54000, 0 | 7.02 / 8.24 ms | 4.42 / 27.05 % | 3.23 / 3.23 |
| Android native RGBA 1080p60 | 108000, 0 | 6.46 / 11.53 ms | 16.05 / 38.33 % | within limits |
| Android native RGBA 4K30 | 54000, 0 | 11.70 / 22.75 ms | 14.62 / 56.79 % | within limits |

Every cell: complete, 180000 contiguous audio blocks with 0 misses, exact A/V offset.

## Cells under M6.8 (not yet supported at target size): 0/4 pass, recorded

| Cell | Failed gate | Detail |
|---|---|---|
| Linux GPU-staged BGRA 1080p60 | memory | consumer 227.16, producer 65.66 kB/min; 0 arrival misses, p95 / max 10.05 / 14.23 ms |
| Linux GPU-staged BGRA 4K30 | memory | consumer 64.66 kB/min; 0 misses, p95 / max 17.35 / 21.35 ms |
| Android CPU receiver RGBA 1080p60 | video arrival | 3 of 108000 over 17 ms, max 35.47 ms; p95 8.44 ms |
| Android CPU receiver RGBA 4K30 | video arrival | 3 of 54000 over 34 ms, max 49.44 ms; p95 20.97 ms |

- **The Linux GPU-staged memory slopes are the open step pattern** of 2026-11-25: identical to the record after the RSS fix ([rss-growth](../fault-coverage/remaining-cells/rss-growth/README.md): consumer 227.17 and 64.66, producer 65.66 and 34.44 kB/min), a few 1–3.5 MB steps whose cause is open, not gradual growth.
- **The Android CPU receiver's late frames are on the receiving side:** the producer's worst video push lateness was 2.98 ms (1080p60) and 1.10 ms (4K30). Audio had 0 misses.

## Host conditions

Linux: load average 0.53 at the start, 0.68 at the end; GPU idle (P8, 0 %) at the start. Android: on USB power, battery 78 % throughout, 22.0 °C to 26.0 °C; load average 13.2 to 14.6 (the device's normal background).
