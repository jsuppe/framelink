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

## Pass 2, interrupted: `679fd97376` (2026-11-30, 22:32 UTC to 02:19 UTC)

Fortnite was running on the host (`FortniteClient-Win64-Shipping`, about 16,800 s of CPU, a display request, 43% CPU load when found at 01:54 UTC). Jon chose to wait until the host was free; the pass was stopped at 02:19 UTC, Defender's task restored. **Not a requalification result**; recorded in [`pass2-interrupted-679fd97376/`](pass2-interrupted-679fd97376/): suite 200/200; native 1800 s 3/4 (BGRA 1080p60: one late audio packet, `source.submit` 7.18 ms); shared CPU BGRA 1080p60 4 video and 6 audio misses, NV12 1080p60 5,395 and 8,080; stopped during NV12 4K30.

## Pass 2: `679fd97376`, vkrender `f2a8965` (2026-12-01, 03:53–10:11 UTC)

Started early on Jon's word that the host was free. Evidence: [`pass2-679fd97376/`](pass2-679fd97376/) (`raw-sha256.json` for 3642 raw files; renderer identity checks in `renderer/identity/`, 60 raw trace files hashed).

**Host conditions (H1).** As pass 1: display held, Defender's scheduled scan disabled for the window (no Defender scan ran; the next started at 10:15 UTC, after the run) and restored, real-time protection on. At the start these programs had windows open, recorded and not closed: Chrome, Claude, Discord, Epic Games Launcher, Steam's `steamwebhelper`, MIDI-OX, an MMC console, Settings, Windows Terminal. No firewall prompts (loopback test listeners).

| Phase | Result |
|---|---|
| Build | exit 0; exports match `windows.txt` |
| Suite | 200/200 (`vulkan_nv12-slots` skipped) |
| Native 1800 s | **3/4**: NV12 1080p60 (max 7.45 ms), BGRA 4K30 (max 18.78 ms), NV12 4K30 (max 13.29 ms) pass; **BGRA 1080p60 fail**: `source.late_wake` 17.68 ms at frame 3759 (about 63 s; limit 3.0 ms), the test source's own video thread waking late |
| Shared CPU 1800 s | **2/4**: BGRA and NV12 4K30 pass (0 misses); **BGRA 1080p60 and NV12 1080p60 fail, 1 video deadline miss each** in 108,000 (0 audio misses; memory 6.81 and 2.15 kB/min) |
| Fault campaign | native BGRA 1080p60 **75/75**, NV12 1080p60 **75/75**; **BGRA 4K30 70/75, NV12 4K30 71/75**: the 200 ms burst, 3 counted ring-full drops each (357/360 frames, recovery 4 frames against 9, declared absorbed); shared CPU 4 × 70/70 |
| Growth, 100 cycles | native NV12 1080p60, device-owner profile: **3/3** (−2.30, 10.47, −2.51 KB/cycle); shared CPU 3/3 (−2.61, −2.49, −2.62) |
| Device loss | 10/10 (consumer reset 3, producer reset 3, forced reset 3, physical loss 1) |
| Renderer | **6/6** (`tools/check_renderer_identity.py`): native NV12 1080p60 A/V into vkrender, 5 s, 300/300 identities matched through present submission, PCM complete; A/V offset p50 about 5.0 ms at latency 0, 3.8 ms at 100 ms |

### Findings

1. **The 1080p60 bursts are fixed**: 10/10 with the precise deadline, against 0/10 in pass 1.
2. **Native 4K30 bursts drop 3 counted frames** (9/10 runs). With producer credit the producer waits for the consumer to take each frame; at 4K that take follows a slower per-frame path, and a back-to-back burst makes the producer wait past `buffer-wait-ms` (5 ms). Every loss counted and marked; recovery within limits. No Windows 4K burst result exists from before credit (pass 1's were spoiled by the coarse deadline). The same mechanism as the Android CPU 4K30 limit Jon recorded in decision 16.
3. **Single timing events at 1080p60**, each failing a cell under a zero-miss gate: native BGRA 1080p60 in all three runs (pass 1: 76 ms receiver stall; interrupted pass: one late audio packet; pass 2: the test source woke 17.7 ms late, the 5c late-wake signature), and the two shared-CPU 1080p60 cells in pass 2 (one video miss each; none in pass 1). No system or Defender event at those times. The other cells passed in every run.

## Jon's judgement (2026-12-01)

- **Native 4K30 burst drops:** recorded as a Windows native 4K30 limit ([PLATFORM_LIMITS.md](../PLATFORM_LIMITS.md)); the declarations stay and the failures stand.
- **1080p60 single timing events:** Windows 1080p60 stays supported under the 2026-11-17 host-scheduling assumption; the failures stand.
- **API freeze:** `m6-windows-api-freeze-2` tagged at `679fd97376` ([freeze record](../API_FREEZE_CANDIDATE.md#second-freeze-679fd97376-decision-14-jon-2026-12-01)).
