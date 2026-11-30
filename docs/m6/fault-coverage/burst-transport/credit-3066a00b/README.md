# Decision 16 (A3): producer credit and queued bursts — 2026-11-29

Jon chose to bound the coordinated producer by the consumer's unread queue (A3, with the Android copy work A1 to follow, and B1 for the Android CPU receiver) ([decision](../../../decisions-20261126.md#decision-16-android-burst-headroom-and-the-android-cpu-recovery-margin-2026-11-29)). This record covers the change and the queued-burst runs that measure it. Revision `3066a00b`. Hosts as in the [queued-burst record](../README.md): Linux RTX 3090; Android TCL 8483A (Mali-G52, Android 15); Windows for the suites only.

## The change

- **`flSetProducerCredit(consumer, 1)`** (opt-in, default off). The consumer reports each frame it takes or discards, and its receive-queue depth. The producer's `flAcquireBuffer` reserves a slot only while its submitted frames that the consumer has not taken stay below that depth; otherwise it waits within its timeout and returns `FL_TIMEOUT`, so the caller's drop-and-count applies (D2 B).
- **Transport.** POSIX: a new `FrameTaken` message, consumer to producer. Windows: a shared credit block handed over with the ring (`RingDescMsg::modifier`, a POSIX-only field that older Windows peers leave zero), because the synchronous pipe cannot be written while the consumer's accept thread is blocked reading it.
- **Negotiation.** Feature bit 2. A consumer that enabled credit before a producer attaches refuses a producer without it; enabling with one attached that cannot honour it returns `FL_VERSION_MISMATCH`.
- **Reservations do not count.** The native relay reserves every slot of its upstream pool up front, so only submitted frames count. A producer that acquires and submits one buffer at a time stays within the queue exactly; one holding N reservations may exceed it by N−1 (documented in `framelink.h`).
- **GStreamer.** `framelinksrc` in a coordinated session enables credit after setting its receive queue. The shared-CPU path is unchanged: its sink already waits until its unreleased frames are below the negotiated queue and never overwrites.
- **Exports:** `flSetProducerCredit` added on Linux (84) and Windows (`framelink.dll` 89).

## Declared outcomes that changed

A coordinated consumer that falls behind no longer loses the session. The producer waits up to `buffer-wait-ms`, then drops and counts the frame, marked to the consumer as a GAP and DISCONT (D2 B). Tests that declared the old fatal replacement now declare that:

| Test | Before | Now |
|---|---|---|
| `gst_av_bench_fault_consumer_stall` (copy path) | replacement-failure | counted-drop (5 drops, loss marked, EOS); the native-path test already declared counted-drop |
| `gst_av_parity` burst | consumer fails | EOS on both sides; delivered + counted drops = pushed (Linux 60/60; Android bin producer 57 + 3 counted) |
| `gst_av_parity` consumer-pause | consumer fails | EOS on both sides, fewer frames, all audio; delivered + counted drops = pushed |

`frame_metadata` used feature bit 2 as its example of an unknown required feature; it now uses bit 3.

Campaign cells that declare replacement-failure for a stalled coordinated consumer (for example the GPU-staged and Android CPU stall200 pilots in [`../../remaining-cells/`](../../remaining-cells/README.md)) will see counted drops instead when rerun, and are to be redeclared from the documented policy.

## Queued bursts (`run_credit_bursts.sh`)

Profile and checks as in the queued-burst record (1080p60, latency 0, transport-only, `--burst-queue`, burst on frame 360), with `--pool` and `--video-queue` per configuration. 5 runs per case. Drain is the mean gap between FrameLink intakes while the backlog drains (the record's check: 8 ms).

| Cell | Pool / queue | 200 ms burst: pass | Drain per frame | Total recovery | 5 ms burst |
|---|---|---|---|---|---|
| Linux native NV12 | 2 / 1 | 5/5 | 3.46–3.96 ms | 15 frames | 5/5 |
| | 3 / 1 | 5/5 | 3.52–3.91 ms | 15 | 5/5 |
| | 4 / 2 | 5/5 | **1.96–2.52 ms** | 13–14 | 5/5 |
| Android native RGBA | 2 / 1 | **1/5** | 7.86–8.96 ms | 22–25 | 5/5 |
| | 3 / 1 | 5/5 | 6.94–7.40 ms | 20–21 | 5/5 |
| | 4 / 2 | 5/5 | **3.48–4.00 ms** | 15–16 | 5/5 |

- **Android at pool 4, queue 2 drains at about 4.3x real time**, against about 2x at the primary profile: the Linux-level target of decision 2 (C), before any copy work. Every run delivered 720/720 frames with no loss.
- **Pool 2, queue 1 is unchanged** on both platforms. With one unread frame allowed, the producer now waits for credit where it used to wait for a slot. The 4 Android failures (drain 8.01–8.96 ms against 8 ms; `fault.burst=no`) are the same as the 11-25 record's and stand.
- **Pool 3, queue 1** gains little: the queue, not the pool, sets how far ahead the producer may run.
- **Cost of pool 4:** two more ring images per session (about 16.6 MB at 1080p RGBA, 66 MB at 4K). Which profile to qualify and recommend is Jon's call; the primary profile has not changed.

## Suites

| Revision | Linux | Android | Windows |
|---|---|---|---|
| `fe5a984a` (core, credit off in the bins) | 204/205 (`frame_metadata`) | 152/154 (`frame_metadata`, 1 skip) | 197/199 (`frame_metadata`, `m5b_gst_av_example`) |
| `1b21ce14` (bins enable credit) | not valid (see below) | 136/154: 15 relay tests, `gst_av_parity`, `gst_av_bench_fault_consumer_stall` | 182/199: the same 17 |
| `4a8c3209` (reservations not counted, new outcomes) | 205/205 (1 skip) | 152/154 (`gst_av_parity`, 1 skip) | 198/199 (`m5_preconnect`) |
| `3066a00b` (parity counts drops) | `gst_av_parity` 2/2 | `gst_av_parity` 3/3 | not rerun |

All failures stand; none was replaced by a repeat.
- **`producer_credit`** failed once on Windows before `fe5a984a`: the consumer published its depth before the shared block existed, so the producer saw credit off. Fixed in `fe5a984a`.
- **`m5b_gst_av_example`** (Windows, `fe5a984a`): its output was lost, overwritten by a filtered rerun's log; cause not established. It passed in the later suites.
- **`m5_preconnect`** (Windows, `4a8c3209`): the producer delivered all 100 frames with no drops, then failed on the sample app's control socket ("control read/disconnect: Socket I/O timed out", `samples/av_apps.cpp`) after 5 s against about 22 s for a normal run. Not reproduced in 10 runs at `4a8c3209` or 10 at `fe5a984a`; cause not established.
- **Linux at `1b21ce14`:** a rebuild without the sysroot reconfigured `build-gst` without GStreamer (92 tests), and a later run was stopped after a rebuild during it. Neither is a result. The host's `-dev` packages had also been removed that day and were reinstalled by Jon.

## Files

- `run_credit_bursts.sh`: the burst driver.
- `linux/`, `android/`: per-run summaries and `run.log`.
- `suites/`: suite logs (paths scrubbed).
- `windows/`: the Windows build/test and repeat scripts.
- `linux-binaries.sha256` (bench `84067915ad1e0460`, plugin `28846e087ea35341`, library `e4d4e323aebdaf41`), `android-binaries.sha256` (bench `589409d514ff968d`).
- `raw-sha256.json`: the 420 raw consumer/producer outputs, CSVs and stdout files, retained outside the repository.

## Next (decision 16)

- **A1:** measure the Android copy (raw memcpy bandwidth; cached and uncached AHardwareBuffer mappings) and shorten it if a mapping is faster.
- **B1:** rerun the Android CPU receiver's fault cases, then set that path's budget from the new margin.
