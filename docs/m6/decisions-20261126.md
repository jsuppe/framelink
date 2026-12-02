# M6 decisions — 2026-11-26 (Jon)

Six open M6 decisions and three smaller questions, each taken from a written statement of the problem and the options. This record is dated; current status is in [STATUS.md](../STATUS.md).

| # | Decision | Choice | What it means |
|---|---|---|---|
| 1 | D2: video overload default | **B** | Keep drop-and-count (`error-on-ring-full=false`), but mark every frame dropped for a full ring to the consumer as a discontinuity, using the existing GAP / DISCONT path. Then "a stream never silently drops" holds at the consumer. Making the producer bounded by the consumer's unread queue (option D) was not chosen now. |
| 2 | Android burst headroom | **C** | Do not accept ~2x intake at 1080p60 RGBA ([diagnostic](fault-coverage/burst-transport/android-intake/README.md)). Make Android match Linux (~4x or better). First reduce the ~4.2 ms copy (bandwidth and AHB mapping cacheability); the ~2.4 ms slot wait needs the producer bounded by the consumer's unread queue, which is to be confirmed with Jon once the copy results are known. |
| 3 | Windows `read_lease_d3d11_producer_death` failure | **A** | A test-only diagnostic build that, on failure, prints the pixels read and the ready-fence state, run under ctest repeats on the qualification host. No product change. A fix comes back to Jon with the evidence. |
| 4 | `gst_native_producer_win` time limit | **A** | Raise the CTest limit from 20 s to 60 s, and print one progress line per sub-case. |
| 5 | Delayed-GPU subset of M6.4 | **D** | The GPU-busy test is not enough on its own: the subset closes only with GPU hang (driver reset) and device-loss cases, detected through the robustness APIs, with a declared outcome. First establish whether FrameLink handles a context reset. Real resets are injected only when Jon confirms the hosts are free, because a reset affects the displays. |
| 6 | Linux 8c runs | **C** | Hold to the existing rules: remove the frame-0 miss (prime the staging path at start), establish whether the consumer memory steps are growth, then 3 runs per cell judged by the zero-miss rule and 64 kB/min. |


Three smaller questions, decided the same way:

| # | Question | Choice | What it means |
|---|---|---|---|
| 7 | Name `appsink` as holding the last frame in the reference | **B** | Add the note, measured, after checking other common sinks (`glimagesink`, `waylandsink`, `fakesink`, `autovideosink`) on Linux, and on Android where they exist, so it can say which hold the last frame. |
| 8 | Tell the consumer why the producer failed | **D** | Both: the producer sends a final reason code over the session event stream before an explicit failure (the consumer error names it; a crash still shows as peer death), and every consumer peer-failure path reports one stable message and error code. A protocol change on all three platforms, Windows included; its requalification goes back to Jon before merge. |
| 9 | `gst_av_parity` `consumer-pause` and "Could not write to resource." | **C** | Keep the test as it is, and investigate the race: whether the producer should report the session's cancellation before the GIO writer error can surface. |

### Decision 9 follow-up: the race traced (same day)

Jon chose D (trace first), then **C** and **E1**.

**What was traced.** The trace was a temporary in-memory timeline on Android; it was not committed. Logs are retained outside the repository.
- **The mechanism.** The producer's audio sink checks the session for each 10 ms block, and its internal queue writes the block about 0.3–0.6 ms later. When the consumer cancels inside that gap, the write fails on the shut socket: "Could not write to resource."
- **Not bin-specific.** With the gap widened by 2 ms (test-only), the write failed in 7 of 80 results, with element and bin producers. It was the producer's first error in 2 of them. Which error came first was a second race, between the writer thread and the audio and video threads.
- **Rate without the widened gap:** 0 in 480 traced results.
- **Side finding.** Decision 8's consumer path waited up to 100 ms for a producer reason before posting any error. For the consumer's own failure no reason ever comes, so the cancel always reached the producer 101 ms late (every trace).

**What was chosen.**
- **C:** every producer error posted after the consumer closed the session becomes "FrameLink peer closed or failed" (reason `closed`). This covers a socket write into the closed stream and a session found cancelled. The producer's own failures keep their errors.
  - The audio sink's session-ended refusals moved from `STREAM_FORMAT` to `RESOURCE_WRITE`, so they are no longer recorded as invalid input.
- **E1:** the consumer posts its own "frame replaced before it was read" at once, without the wait. Its validation errors keep the wait, because a truncated packet can come from a producer that is failing.

Windows requalification of decisions 8 and 9 goes back to Jon before merge.

Windows items (3, 4 and the Windows side of 5) are changes to test code or test settings on the frozen platform, approved here. Any Windows product change still needs Jon's approval with its evidence.

### Decision 10: the survivor's generic error (same day)

**The problem.** The decision 8 and 9 reruns at `66fa0dbf` failed 8 of 130 runs: in each, the surviving side reported GStreamer's generic "Internal data stream error." instead of "FrameLink peer closed or failed". Linux shared CPU: producer kill 2/5 and consumer kill 1/5, video without a timestamp 4/5; Android native: consumer kill 1/5. The failures stand.

**What a focused verification established** (temporary probes, not committed; evidence retained outside the repository):
- **Silent stops.** Each failure was a FrameLink element returning a flow error without posting its own error, which GStreamer requires. The shared-CPU source and sink posted no error on any of their error returns, and the native sink had six more, among them "channel lost" inside the bin.
- **The producer's end was already visible.** At the consumer's local cancel the producer's close was already pending on the event socket in 14 of 14 sampled runs, but the reader thread had recorded it in only 3. The cancel then stopped the reader, so decision 8's rewrite waited its 100 ms and let the generic error through.
- **Partly verified.** The producer sends its reason before it shuts its event and audio sockets. Whether it always does so before the video ring closes was not established.

**What was chosen (Jon).**
1. Every FrameLink error return posts a FrameLink error first. The shared-CPU sink now refuses invalid video metadata with the native sink's error, "valid supported frame metadata and TIME mapping required", and so sends the invalid-input reason; this removes a recorded shared-CPU limit.
2. Before a consumer element acts on a failure (its local cancel, or the decision 8 rewrite), it takes the records and end of stream already pending on the event socket, without waiting.
3. Decision 8's 100 ms wait stays as a fallback. Whether to remove it is decided later, once the producer's order is verified on all three platforms (with the Windows requalification).

### Decision 11: the Linux BGRA relay stalls and the Vulkan import guidance (2026-11-27)

**The problem.** At `b5c942a` the Linux native relay's BGRA 1080p60 and BGRA 4K30 cells each failed zero-loss on one stall of 19 and 37 ms in 1800 s ([record](linux-native-relay-rate-b5c942a/README.md)). At `0e8da988`, with a cheaper receiver check, all four cells passed once ([record](linux-native-relay-rate-0e8da98/README.md)); the stall's cause was not established. NV12 never stalled. In the same 30–40 s window at BGRA 1080p60 a long-lived Vulkan import of a linear DMA-BUF read zeros while a CPU read and a fresh import were correct, contradicting `framelink_vulkan.h`'s advice to import each slot once per channel generation.

**What was chosen (Jon).**
- **A3:** find the stall's cause now, before the final-revision qualification (9e).
- **B3:** first reproduce the stale import in a short test with a long-lived import, then decide between changing the header's guidance (comment only) and changing `flVkImageCurrent` (a public-header behavior change, which affects Windows and so returns to Jon).

**Outcome (same day, [record](linux-native-relay-d11/README.md)).** A3: the stall is the `b5c942a` test receiver's byte-by-byte payload check (8–16 ms per BGRA 1080p60 frame), not FrameLink, the relay or the driver; `0e8da988`'s faster check leaves margin, and the recorded failures stand. B3: the stale import reproduces at the second slot's first reuse on CPU-written linear rings (BGRA 1080p60 every run, NV12 4K30); the cause is not established. **Jon chose B1:** `framelink_vulkan.h` and `VULKAN.md` now carry the limit and advise a fresh import per frame for such rings on NVIDIA Linux. Comment only; no API or behavior change.

### Decision 12: the scope of M6.5c and M6.6a for 1.0 (2026-11-27)

**The problem.**
- **5c.** Windows native 1080p60 failed its 1800 s run on two final candidates (BGRA on `a50841a`, NV12 on `060c54e4`). Each time the test source's video thread woke 30–45 ms late, outside any FrameLink call, and the catch-up burst replaced a frame in the one-deep queue. On 2026-11-17 the diagnosis was deferred under a host-scheduling assumption ([record](windows-final-duration-060c54e4/README.md)); its four-step plan was not run. Since then `efa86dec` moved harness CSV writes off the timed threads, after shadow-copy snapshots were found to block them for about 100 ms ([investigation](windows-stall-investigation-20261123/README.md)).
- **6a.** Each source frame is to be followed through every boundary, GPU completion and the renderer's presentation submission, with PCM and the A/V offset tracked separately. Windows has renderer submission-identity evidence only ([vkrender `a6a1906`](renderer-integration-a6a1906/README.md): three 5 s NV12 1080p60 captures). Linux and Android have identities through FrameLink's boundaries and GPU completion in the harness CSVs, and no renderer evidence.

**What was chosen (Jon).**
- **A2:** run the deferred diagnosis now, before the Windows requalification: per-frame timing on the source's video thread, a rolling WPR kernel trace saved on a stall, and the standalone pacing probe at 60 Hz, with fixture experiments labelled separately. FrameLink code changes only if the trace points into it; a Windows product change returns to Jon with the evidence. The stage-split script goes into the rate runner on all platforms.
- **B1:** the full 6a scope on all three platforms: identity joined through every FrameLink boundary, GPU completion and vkrender's presentation submission on Windows, Linux and Android, with PCM and the A/V offset tracked separately.

**B1 scope, settled the same day (Jon).** vkrender's Android renderer has no A/V scheduling or audio output, and the Linux host has no desktop session (the RTX 3090 cannot present to a Vulkan headless surface).
- **Linux presentation:** each capture starts its own headless GNOME Shell (Wayland, virtual 1920x1080 monitor) and vkrender presents into it on the RTX 3090. No host change; present submission is the API return, as on Windows.
- **Android:** the desktop A/V scheduler and identity tracing are ported to the Android renderer, and PCM is received through FrameLink and counted and timed there. The A/V offset is measured at presentation against PCM arrival on the same clock. There is no audio device output, recorded as a limit.
- **vkrender:** the renderer changes go on a new vkrender branch and PR, with FrameLink pinned per vkrender's CI convention; nothing merges without Jon.

**Two Linux findings, decided the same day (Jon).**
- **One acquire per render iteration loses frames when the renderer is vsync-paced.** vkrender's A/V input takes at most one FrameLink frame per iteration (its documented acquisition budget). At FIFO into a 60 Hz monitor, two 60 Hz frames in one iteration made FrameLink's one-frame mailbox replace the older: 1 frame lost in 4 BGRA 1080p60 captures (1200 frames). Windows's evidence ran with the display off, so its loop free-ran. **Chosen: drain to the pending cap**: each iteration acquires every available frame into the existing 6-slot pending queue. No ring or memory change, but a vkrender behavior change on Windows too, so the Windows renderer evidence is rerun.
- **NV12 into vkrender on Linux is blocked by the CPU read path (M6.8):** 1.2–2.8 s per 1080p frame from a linear GBM ring in video memory. **Chosen: a GPU NV12 import** in vkrender's Linux input (two planes imported into Vulkan, converted in a shader), so NV12 gets the same evidence as BGRA.
- **Correction and follow-up (Jon, same day).** Draining alone did not stop the loss (3 of 8 runs passed): FrameLink's one-frame mailbox replaced the older frame before the render loop polled. With a 2-frame receive queue as well (test-only), the renderer acquired all 300 frames in 8 of 8 runs. In 3 of those, vkrender discarded the final frame because the session end arrived while it was still pending. **Chosen:** the A/V channel's receive queue becomes 2 and vkrender's A/V ring 13 slots (one more frame of memory per session), and vkrender presents frames still pending at a session end at their due times before ending the generation. Both apply on Windows too; its renderer evidence is rerun.
- **Android A/V input (Jon, same day):** vkrender's Android renderer was deliberately GStreamer-free, while the desktop A/V input receives the session, PCM and clock through GStreamer. **Chosen:** link the GStreamer Android SDK and FrameLink's session statically into the renderer, used only by the A/V input, so the desktop `AvInput`, scheduler and tracing are shared unchanged; the test producer runs inside the renderer APK (same app UID).

**Outcome (same day).**
- **A2, done** ([record](windows-1080p60-wake-d12/README.md)). The Windows 1080p60 failures come from two host mechanisms, neither in FrameLink. In two diagnostic batches of 1800 s runs (12 runs, 5 passed):
  - **Display power changes** stall the NVIDIA driver 50–150 ms behind `flSubmit`: 6 of the 7 failures.
  - **CPU starvation:** a Defender scan burst with foreground load held all 16 logical CPUs above normal priority for about 30 ms, 1 failure. It is also the mechanism of the earlier `060c54e4` and `a50841a` failures.
  - An MMCSS source thread tightened ordinary jitter (worst pacing lateness 0.18–1.47 ms against 2.5–5.0 ms) but met no burst, so it is untested against one.
  - The requalification's host conditions are Jon's, in decision 14.
- **B1, done on all three platforms** ([record](renderer-identity-6a/README.md); vkrender PR #25):
  - **Linux:** BGRA and NV12 1080p60, 10/10 and 5/5.
  - **Android:** NV12 720p60 3/3, BGRA 360p60 2/2. 1080p is limited by the in-APK test producer on that tablet.
  - **Windows:** NV12 1080p60 6/6 at latencies 0 and 100 ms, after a first set lost trace events to capacity (1/6).
  - Each pass covers identity through present submission, with PCM complete and the A/V offset reported.
  - The black BGRA frames, resolved the same day ([record](renderer-identity-6a/README.md#the-black-bgra-frames-resolved)), on Jon's go-ahead: not occasional but one ring slot in every frame (about one in five BGRA frames). Cause: an NVIDIA Linux driver bug, reproduced without FrameLink or vkrender: the second non-dedicated DMA-BUF image import in a Vulkan device reads zeros on the GPU. vkrender `7cf02c9` (PR #25) and FrameLink's `flVkImportImage` now import dedicated; Linux reruns BGRA 10/10 and NV12 5/5 with no black preview. This was also decision 11's stale import for whole-image imports (keep-one-import BGRA 1080p60 3/3). Per-plane NV12 chroma, bound at an offset, still reads zeros in its first frames, so the fresh-import advice stays for it. The earlier "different slots" and "fresh import did not help" statements came from mismatched previews and are corrected in the record.

### Decision 17: what 1.0 includes and how it ships (2026-11-27)

Taken before decisions 13–16, because it decides which of them block the release. Jon chose **A2, B1, C1, D1**:

| Question | Choice | What it means |
|---|---|---|
| Platforms in 1.0 | **A2** | Windows, Linux and Android are all in 1.0. Each advertises only what it has qualified. This keeps the 2026-11-18 order: M6 on Linux and Android before M7. |
| What blocks 1.0 | **B1** | Strict: every M6 item closes on every platform before release. That includes GPU reset and device loss (decision 13), fault coverage on the remaining cells (15), the Android burst headroom (16), M6.2 acceptance, M6.3 lifecycle cycles, M6.8 8c, M6.9 9d/9e and the final-revision qualification (M6.7), and the Windows requalification (14). |
| Release form | **C1** | A source release: a tag, release notes, the capability matrix and the evidence. Users build FrameLink; no prebuilt binaries in 1.0. M7.3's clean-install validation is therefore a clean build and run from source on each platform. |
| vkrender | **D1** | FrameLink alone is 1.0. vkrender stays a separate consumer that pins FrameLink; FrameLink ships its own examples (M7.2). |

Options not chosen: Windows-only 1.0 (A1); Windows and Linux with Android as a preview (A3); advertising only what is qualified with the rest as documented limits (B2); blocking on correctness but not performance extensions (B3); prebuilt binaries (C2) or packages (C3); vkrender as part of the release (D2).

### Decision 13: GPU hang and device-loss testing (2026-11-27)

Decision 5 requires GPU hang (driver reset) and device-loss cases for M6.4's delayed-GPU subset; decision 17 (B1) makes them release-blocking on all three platforms. Jon chose **A3, B2, C2**:

| Question | Choice | What it means |
|---|---|---|
| Real device loss | **A3** | A context reset (a shader that never finishes, reset by the driver's watchdog) on Windows, Linux and Android; a whole-device reset on all three where the driver allows it, and where it does not, that is recorded with evidence; and physical loss on Windows (adapter disabled and re-enabled). |
| Injection | **B2** | A small set of real resets per case on free hosts qualifies the behaviour; test-only injection inside FrameLink (a fence that reports an error, a device that reports removed) covers the same code paths deterministically in ctest. |
| What the application sees | **C2** | A new `FL_DEVICE_LOST` result, so an application can tell "recreate your GPU objects" from "the peer went away" (`FL_DISCONNECTED`). An API addition on every platform; it touches the frozen Windows API and returns to Jon with decision 14. |

Cases, each with a declared outcome (bounded return, no frame delivered as valid after a failed GPU write, a stable error, resources released, a new session working after recovery): the producer's context reset mid-stream; the consumer's context reset while it holds a read lease; a whole-device reset; physical loss (Windows); recovery afterwards. Order: review each platform's fence and device paths and build the test-only injection first, without disturbing hosts; product changes come to Jon with evidence; real resets only when Jon says the hosts are free. Host risk as stated to Jon: a Windows reset blanks the display and may crash other GPU applications; on Linux the only NVIDIA host is the workstation, and whether the driver recovers without the desktop must be established; a Mali job timeout usually recovers.

Options not chosen: context reset plus Windows-only device reset (A1); whole-device reset without physical loss (A2); real resets only (B1); injection only (B3); existing codes only (C1).

### Decision 13 follow-up: Android resets (2026-11-27)

The real resets showed that on Android (Mali) a GPU reset completes fences without an error, so FrameLink cannot see it: an abandoned read retires as good and an unwritten frame is delivered as valid; only the application's GL context learns of the reset ([record](device-loss-d13/README.md#real-resets-jon-said-the-hosts-were-free)). Jon chose **C**: document now that Android applications detect resets through their own GL/Vulkan robustness query (`framelink.h`, [READ_LEASES.md](../READ_LEASES.md), [GST_AV_REFERENCE.md](../GST_AV_REFERENCE.md), [PLATFORM_PARITY.md](../PLATFORM_PARITY.md)); add an API for an application to report a reset to FrameLink (`flReportDeviceLost`, making the channel device-lost for both sides) only when a consumer needs it. Not chosen: documentation only, with no API planned (A); the API now (B).

### Decision 15: fault coverage on the remaining cells (2026-11-27)

The M6.4 at-rate fault records cover three 1080p60 cells (Linux native NV12, Linux shared-CPU NV12, Android native RGBA); decision 17 (B1) makes the rest release-blocking. Jon chose **A1, B2, C2, D1**:

| Question | Choice | What it means |
|---|---|---|
| Cells | **A1** | Every supported requirement cell on every platform: Linux native BGRA 1080p60, native BGRA and NV12 4K30, the GPU-staged CPU receiver (BGRA 1080p60 and 4K30); Android native RGBA 4K30 and the CPU receiver (1080p60, 4K30); Windows native and CPU, BGRA and NV12, 1080p60 and 4K30. Unsupported cells stay recorded limits. |
| Depth | **B2** | The full declared case set, 5 runs each, on every new cell (endpoint death, consumer stalls including strict, producer bursts, audio stall/drop/gap, malformed metadata). The 100-cycle growth runs on one cell per platform and memory path. |
| Windows | **C2** | Build the Windows fault driver now and smoke it on one cell; the full Windows campaign runs once, inside decision 14's requalification, on the final revision. |
| Element mode | **D1** | One cell per platform with the individual elements instead of the bins. |

Options not chosen: one representative cell per platform, memory path and format (A2); growth runs on every new cell (B1); the full Windows campaign now and again at requalification (C1); element mode as a documented gap (D2). Declared outcomes per cell are set from the documented overload policy and receiver mechanism before the runs; a cell needing a new outcome gets it from one recorded pilot, and no rerun replaces a failure.

**Follow-ups from the first campaign (Jon, 2026-11-28; [record](fault-coverage/remaining-cells/README.md)):**

1. **Native sink errors, one per cause:** approved. Invalid metadata reports the specific metadata error. A closed channel becomes "FrameLink peer closed or failed". Device loss reports decision 13's error. This is a Windows product change; it is requalified with decision 14.
2. **200 ms burst on the copy-out receivers** (Linux GPU-staged, Android CPU): either the replacement failure or counted drops is acceptable, provided each meets its full check, so no loss is hidden (`replaced-or-counted-drop`). Not chosen: a deeper unread queue on these paths that would require counted drops.
3. **GPU-staged frames lost at session start** ([record](fault-coverage/remaining-cells/feed-startup/README.md)): **A**, a dedicated reader thread per GPU-staged receiver that owns the staging context from `srcStart` (Linux only), at `30c64032`. Not chosen: a deeper unread queue (B), or documenting up to about 5 counted startup drops (C). Result: all clean cycles deliver every frame, the 1800 s cells have no misses or stall, and the GPU-staged cells pass 140/140. Two growth runs fail the memory gate from per-thread malloc arenas in their first 20 cycles; that and the steady consumer growth found during the check (not caused by A) went to Jon, who chose to pool the reader threads (1a, `654936f8`: growth 3/3 PASS) and to bisect the growth (2a: the bench's per-buffer weak references from `e9feda4f`, test only, now behind `--buffer-life`; [record](fault-coverage/remaining-cells/rss-growth/README.md)).

### Decision 16: Android burst headroom and the Android CPU recovery margin (2026-11-29)

**The problem.**
- **Burst intake.** On the Android native receiver, 1080p RGBA, a 200 ms producer burst drains at one frame per 7.6–8.6 ms, about 2x real time; Linux native drains at 3.5–3.8 ms ([diagnostic](fault-coverage/burst-transport/android-intake/README.md)). Per frame, about 4.2 ms is the producer's copy and about 2.4 ms is waiting for a free slot. The receiving application's `appsink` holds the previous frame's slot until the next arrives. A larger pool fails because the producer is bounded by free slots, not by the consumer's unread queue, and so overwrites an unread frame.
- **Recovery.** On the Android CPU receiver, 5 ms faults fail the 3-frame recovery limit (97–359 frames) with complete delivery and counted loss: its steady transport time sits at the arrival budget ([record](fault-coverage/remaining-cells/README.md)).

**What was chosen (Jon).**
- **A3 with A1:** bound the coordinated producer by the consumer's unread queue. The consumer returns a credit for each frame it reads; the producer writes only while it holds one, waits otherwise, and past `buffer-wait-ms` drops and counts the frame as decision 1 (B) does. A larger pool then drains a burst faster instead of failing. This is a protocol change on all three platforms; Windows is requalified with decision 14. Then measure the Android copy (raw memcpy bandwidth, cached and uncached AHardwareBuffer mappings) and shorten it if a mapping is faster.
- **B1:** keep the 3-frame recovery limit and the recorded failures; rerun the Android CPU fault cases after A3 and A1, and set that path's budget from the new margin.

**A3 done (2026-11-29, [record](fault-coverage/burst-transport/credit-3066a00b/README.md)).** `flSetProducerCredit`, enabled by coordinated video sources, on all three platforms. Android at pool 4, unread queue 2 drains a 200 ms burst at 3.5–4.0 ms per frame (about 4.3x real time; 10/10, every frame); the primary profile (pool 2, queue 1) is unchanged. A stalled coordinated consumer now causes counted drops instead of the fatal replacement; tests were redeclared accordingly. The profile to qualify is open for Jon.

**A1 measured (2026-11-29, [record](cpu-path/android-copy-a1-20261129/README.md)).** The copy is set by core placement, not bandwidth or the mapping: paced at 60 fps the copying thread runs on a little core at a low clock (5.3 ms per 1080p RGBA frame); an `APerformanceHint` session with the copy's budget as target gives 2.45 ms without pinning. **Jon (2026-11-30):** FrameLink opens a performance-hint session on its own Android copy threads (producer copy-in, CPU receiver copy-out), loaded at run time so Android 12 and older are unaffected; the pool and queue profile to qualify is decided after that is measured. **Profile (Jon, 2026-11-30):** with the hint, the primary pool 2 / unread queue 1 drains an Android 200 ms burst at 5.0–5.6 ms per frame (5/5), so qualification keeps pool 2 / queue 1; pool 4 / queue 2 (2.7–3.4 ms) is recorded as the recommended setting for burst headroom, at two more ring images per session.

**B1 run (2026-11-30, [record](fault-coverage/remaining-cells/b1-f1c78089/README.md)).** Copy-out outcomes redeclared from one pilot each (a 200 ms stall is now a counted drop). Linux GPU-staged 70/70 and 70/70; Android CPU 1080p60 68/70, 4K30 57/70. Recovery is within its limits everywhere (5 ms bursts recover in 0 frames, against 97–359 before). The 4K30 failures are each one counted drop, because a 4K copy-out outlasts the 5 ms `buffer-wait-ms`. **Jon:** recorded as a 4K limit of the Android CPU receiver; not chosen: a longer wait on the copy-out path, or declaring absorbed-or-counted-drop. The two 1080p60 failures stand.

Not chosen: an Android budget at about 2x (A2); the copy work alone (A1 without A3); one frame of latency on the copy-out path (B2); recovery judged against the path's own steady state (B3); dropping 4K30 from the Android CPU receiver (B4).

### Decision 14: the Windows requalification (2026-11-30)

Windows has been frozen at `060c54e4` since 2026-11-17; decisions 8–10, 12, 13, 15 and 16 changed code that Windows builds, each marked for requalification here ([brief](https://claude.ai/artifact/3hqeSDgniice5iRzW3xutb)). Jon chose **S1, H1, F1**, with the Windows host free now:

| Question | Choice | What it means |
|---|---|---|
| Scope | **S1** | Everything once, on the final revision: the full suite; the 1800 s native and shared-CPU cells (BGRA and NV12, 1080p60 and 4K30); the full fault campaign (8 cells, the declared set, 5 runs each) and 100-cycle growth per memory path; the decision 13 device-loss cases including one physical loss; vkrender's Windows renderer evidence. Failures stand; none is replaced by a repeat. |
| Host conditions | **H1** | Display held on (runs in the interactive session through a scheduled task), Defender's scheduled scan disabled for the run window and re-enabled after (real-time protection stays on), no foreground load; the conditions are recorded, and a failure under them stands. The display-power limit stays documented for users. |
| API freeze | **F1** | Record the API changes in `API_FREEZE_CANDIDATE.md`, then tag `m6-windows-api-freeze-2` on the revision that passes. The 2026-11-17 tag stays as history. |

**Outcome (2026-12-01, [record](windows-requal-d14/README.md)).** Pass 1 at `f156112b40` found the native 200 ms bursts dropping counted frames (producer credit plus a Windows deadline measured with `GetTickCount`; fixed by a precise deadline) and was rerun. A second pass was stopped while a game ran on the host. Pass 2 at `679fd97376` (vkrender `f2a8965`): suite 200/200; native 1800 s 3/4, shared CPU 2/4 (single timing events at 1080p60); faults all cells but native 4K30 bursts; growth 6/6; device loss 10/10; renderer 6/6. **Jon:** native 4K30 burst drops recorded as a limit; 1080p60 kept under the host-scheduling assumption with its failures standing; **`m6-windows-api-freeze-2` tagged at `679fd97376`** ([freeze](API_FREEZE_CANDIDATE.md#second-freeze-679fd97376-decision-14-jon-2026-12-01)).

Not chosen: only what changed, keeping the 11-17 rate and renderer results (S2); 3 runs per rate cell (S3); the host as found (H2) or both (H3); freezing before the runs (F2).

### M6.2b: the budget that accepts the primary profile (2026-12-01)

The M6.1 budgets were derived for 150 ms buffered playback and cannot approve the primary zero-added-delay profile; D5 proposed an added-hop p95 ≤ 2 ms that no run measures. Before the final Linux and Android 1800 s runs (M6.2e), Jon chose **the frame-period gates** already used for every 1800 s cell as the acceptance budget: zero video and audio arrivals over the frame period (17 ms at 60 fps, 34 ms at 30 fps), complete video and PCM counts, the exact A/V offset, consumer and producer memory growth ≤ 64 kB/min, and handle and thread slopes within the existing limits. Arrival p50/p95/p99/max, CPU and GPU are reported per cell, not gated. The budget is frozen now and is not tuned after any run. Not chosen: adding per-cell percentile limits derived from the baselines; the D5 added-hop budget (new per-hop measurement).

### 9e and Android 9d (2026-12-01)

**Android 9d: asked on a wrong premise (corrected the same day).** Claude asked Jon how to handle Android 9d, stating it had never started, from a stale roadmap line; Jon chose to build it before 9e. In fact Android 9d was built and qualified on 2026-11-19 to 11-22 (PRs #35–#42): phases 1–5 ([plan](android-native-relay/README.md)), the two-hop qualification with PCM and the MediaCodec decoder, 40/40 ([evidence](android-native-relay-qualification-57c0100/README.md)), and the relay rate cells at `0e8da988` ([evidence](android-native-relay-rate-0e8da98/README.md)): RGBA and NV12 1080p30 and NV12 1080p60 pass 1800 s; RGBA 1080p60 fails on one late audio block (17.80 ms against 17 ms), left open for Jon. The choice is void; the open RGBA 1080p60 relay cell goes back to Jon.

**9e scope: only what changed (Jon).** On Linux and Android, 9e reruns the gates whose code paths changed since their evidence (producer credit, the Android copy hint, the NV12 per-plane import, loopback test listeners: suites, the fault campaign with growth, lifecycle, and renderer identity. The trace overhead and loss evidence and the Linux relay 1800 s cells stay on their recorded revisions, named as such. Not chosen: everything once (as Windows decision 14); suites and a smoke pass only.

**Android relay RGBA 1080p60: recorded as a limit (Jon).** The open cell from the `0e8da988` relay rate record is recorded in [PLATFORM_LIMITS.md](PLATFORM_LIMITS.md); the failure stands. Not chosen: rerunning the relay cells in 9e; tracing the stall first.

### M6.7c: the acceptance review's open items (2026-12-01)

The [acceptance review](EVIDENCE_REVIEW_20261201.md) left three items open. Jon's choices:

- **M6.8 8c: recorded as limits.** These are the Linux GPU-staged receiver's consumer memory steps (227.16, 65.66 and 64.66 kB/min against 64 on `679fd97376`, from 1–3.5 MB RSS steps whose cause is open; zero misses) and the Android CPU receiver's late frames (3 per 1800 s cell at 1080p60 and 4K30, on the receiving side). Both are in [PLATFORM_LIMITS.md](PLATFORM_LIMITS.md), and the failures stand. Decision 6 C's 3 runs per cell are not run. Not chosen: investigating first; narrowing the advertised cells.
- **Android shared-CPU BGRA 4K30: recorded as a limit.** One video arrival of 35.07 ms against 34 ms in 54,000 frames, unattributed; the failure stands. Not chosen: a traced diagnostic run; the host-scheduling assumption.
- **Windows lifecycle: the `f4185511` evidence (2026-11-17) is kept.** Decision 14 did not rerun the lifecycle cells. Not chosen: a rerun at `679fd97376`.
