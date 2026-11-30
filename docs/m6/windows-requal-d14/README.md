# Decision 14: Windows requalification

Jon chose **S1, H1, F1** ([decision](../decisions-20261126.md#decision-14-the-windows-requalification-2026-11-30)): everything once on the final revision, under controlled and recorded host conditions, then a new API freeze tag on the revision that passes. Driver: [`d14-run.ps1`](d14-run.ps1), started by [`d14-start.ps1`](d14-start.ps1) as an interactive, elevated scheduled task; the decision 13 and 6a scripts with their paths moved to d14 (`dl-*.ps1`, `d14-vkr.ps1`). Every failure stands; no result is rerun over.

## Pass 1: `f156112b40` (2026-11-30, 13:33–19:55 UTC)

Evidence: [`pass1-f156112b40/`](pass1-f156112b40/) (summaries and logs; `raw-sha256.json` for 3642 raw files kept on the host; host conditions in `host/`; event logs).

**Host conditions (H1).** Display held on from the interactive session for the whole run; Defender's scheduled-scan task disabled for the window and restored at the end (`Ready -> Disabled`, then `Ready`), real-time protection on; no windowed programs at the start. Two deviations, recorded: during the suite Windows Defender Firewall prompted for network access for the relay and native producer tests (test listeners on all interfaces; firewall rule events 13:40–13:47), shown on the desktop; and between the rate and fault phases `NvSDKManagerGUI.exe` (NVIDIA SDK Manager) held a display request, so it was running during the fault phase.

| Phase | Result |
|---|---|
| Build | exit 0; exports match `windows.txt` (`framelink.dll` 89, `framelink_gst_session.dll` 50, `gstframelink.dll` 2) |
| Suite | 200/200 (`vulkan_nv12-slots` skipped: Linux only) |
| Native 1800 s | **3/4**: NV12 1080p60 pass (max 14.28 ms), BGRA 4K30 pass (max 27.53 ms), NV12 4K30 pass (max 17.18 ms); **BGRA 1080p60 fail**: `receiver.complete` 76.08 ms at frame 17175 (about 286 s; limit 7.57 ms) |
| Shared CPU 1800 s | **4/4**: complete, 0 video and 0 audio misses; consumer memory −0.55, 7.35, 2.22, 6.28 kB/min |
| Fault campaign | native BGRA/NV12 1080p60 and 4K30: **70/75 each**, every failure the 200 ms producer burst; shared CPU (4 cells): 70/70 each |
| Growth, 100 cycles | native NV12 1080p60: **0/3** (producer kill: cycle 28 incomplete, 30.80 KB/cycle; consumer kill 17.70 KB/cycle; malformed 44.27 KB/cycle; limit 16); shared CPU: 3/3 (−2.76, −1.40, −2.73 KB/cycle) |
| Device loss | consumer GPU timeout reset 3/3, producer reset 3/3, forced reset (DXCap) 3/3, physical loss 1/1: `FL_DEVICE_LOST`, then a fresh run passes |
| Renderer | **not run**: vkrender `7cf02c9` pins FrameLink `0d72a94b` (`cmake/framelink-revision.txt`) and refuses another revision |

### Findings

1. **Native 200 ms bursts drop 2 counted frames on Windows** (20/20 runs). Each run: `ring-full-drops=2`, 718/720 frames, EOS on both sides, recovery 13 frames (limit 15), declared absorbed. This is new with producer credit (decision 16): while waiting for credit the Windows producer slept with `Sleep(1)`, which sleeps up to a timer tick (about 15.6 ms by default), past `buffer-wait-ms` (5 ms). Linux and Android poll with `usleep(2000)`. Fix: `ba139c13`, a 0.5 ms pause on a high-resolution waitable timer.
2. **Native growth used the default (non-owner) device path.** The driver did not pass `--device-owner`; growth on that path above 16 KB/cycle is a recorded Windows limit, and the owner profile is the supported one ([STATUS](../../STATUS.md)). The pass 2 driver runs native growth with `--device-owner`. The incomplete cycle 28 (both sides EOS) is not explained.
3. **BGRA 1080p60's 76 ms stall** is not attributed: no system, Defender or firewall event near 13:52 UTC.
4. **The renderer needs vkrender's pin moved** to the revision under test (a pin bump on the PR #25 branch, per decision 12's convention).
5. **Test listeners on all interfaces** caused the firewall prompts; `ba139c13` makes them loopback only (test-only).

### Fix checks between passes (not requalification results)

[`d14-fixcheck.ps1`](d14-fixcheck.ps1): build a revision, run the declared fault set on the native BGRA and NV12 1080p60 cells, then the suite. Logs: [`fixchecks/`](fixchecks/).

| Revision | Change | Native BGRA 1080p60 | Native NV12 1080p60 | Suite |
|---|---|---|---|---|
| `ba139c13` | credit pause 0.5 ms (high-resolution timer); loopback test listeners | not run: build failed (an include in a non-Windows block) | — | — |
| `555957d120` | the include moved | 69/75 (burst200 5/5 failed, 3 counted drops; one stall5 failed, 1 counted drop) | 70/75 (burst200 5/5 failed) | 200/200 |
| `1e4e50a4a0` | precise deadline (`steady_clock`) in both acquire loops | **74/75** (burst200 1/5 failed: 1 counted drop, 719/720, recovery 14 of 15) | **75/75** | 200/200 |

The `Sleep(1)` explanation of finding 1 was wrong or incomplete: the 0.5 ms pause alone changed nothing. The deadline was the cause of most of it: `flAcquireBuffer` and `flAcquireFrame` measured it with `GetTickCount`, which advances in timer ticks (about 15.6 ms); with producer credit the producer loops in short pauses and re-reads it each time, so a tick boundary could end a 5 ms wait after a millisecond or two. A residual (1 burst in 10 here) is not explained. Linux 206/206 and Android 153/155 (2 skips) at `555957d120`; the later change is Windows-only. Jon chose to run pass 2 without tracing the residual first.
