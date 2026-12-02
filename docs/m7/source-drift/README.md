# `m4_source_drift` on Windows: the startup stall, diagnosed (2026-12-02)

At `31f38fbd`, `m4_source_drift` failed once in the Windows full suite ([log](../decision3/fix-31f38fbd/suite-m4_source_drift.log)). It had failed once before, in an M6 full suite ([android-native-relay](../../m6/android-native-relay/README.md)). Jon chose to diagnose it (option 2).

**The failure.** The test streams 300 frames at 50 fps, video plus audio, from `framelink_av_producer` to `framelink_av_consumer`, with 100 ms of latency. The producer's clock runs slightly off by a set amount per case. In the +1000 ppm case, which must pass, the consumer stopped with "audio playout budget exhausted": 3 audio blocks in a row arrived more than 100 ms after they were due, with 391 ms of arrival drift. Video frames 1–3 never arrived. The producer had sent 1 frame when the consumer closed. Its next send failed, which is a consequence of the consumer stopping.

## Diagnostic

[`source-drift-diag.patch`](source-drift-diag.patch) adds timing lines to the example apps, behind `FL_DIAG_SOURCE_DRIFT`. It is applied in the diagnostic build only; the source is unchanged. Both sides read the system monotonic clock, which is the same across processes on Windows. The lines are:
- **Producer:** for each of the first 60 frames, how late it woke, the push time (video and video+audio) and the time after the push.
- **Consumer:** each audio block's arrival against its due time.

[`analyse.py`](analyse.py) turns them into per-case figures. Drivers: [`sd-diag.ps1`](sd-diag.ps1), [`sd-gstdebug.ps1`](sd-gstdebug.ps1), [`sd-trace.ps1`](sd-trace.ps1).

| Run (Windows host) | Result |
|---|---|
| `8c5b9fc2`: the test alone ×60, then tests 1–143 in suite order plus the test ×25 | **0 failures** ([log](run-8c5b9fc2.log), [per-case figures](summary-8c5b9fc2.txt)) |
| `a2989669` (video push timed separately): the test alone ×10 | **0 failures** ([log](run-a2989669.log)) |
| One +1000 ppm case with `FRAMELINK_TRACE` | Passed ([trace window](trace/)) |
| Linux, for comparison: one +1000 ppm case | Passed: no push over 0.4 ms; every audio block at least 120 ms early |

## Finding

**On Windows, every run stalls the producer for about 100 ms at startup. It happened in all 425 cases measured. That stall uses most of the 100 ms latency headroom.**

1. **Where it stalls.** Pushing video frame 3 blocks for 95–111 ms; the audio push takes at most 0.2 ms. The producer sends video, then audio, from one loop, so audio is held up too.
2. **Why.** In this test the producer runs in plain streaming mode. `framelinksink` keeps its default `connect-timeout-ms=0`: the producer connects lazily, on the first frame it renders. The trace shows that first render inside `flOpenProducer` for **161 ms**. The two-buffer input queue absorbs frames 1 and 2, so frame 3 waits for the open to finish. The consumer's own channel creation took 170 ms in the same trace, so opening the D3D11 ring is slow on this host. The trace does not break down the time inside `flOpenProducer`.
3. **The headroom left.** Audio block 3 arrives with a median of 55 ms to spare, and 38 ms in the worst of 425 cases. Linux has about 160 ms to spare, with no stall.
4. **What makes it fail.** If the open takes about 50 ms longer than usual, three blocks in a row run more than 100 ms past due, and the consumer gives up. The failing run's drift of 391 ms, with its early frames lost, fits an open that took about 0.3–0.4 s. That run had no trace, so this is consistent but not proven.

**Not affected:**
- Coordinated sessions. They open the producer before the shared start time is chosen, which is what `start()` waits for in the example apps.
- Producers that set `connect-timeout-ms`.

The cost falls on lazily connected streaming producers on Windows, whose first frames wait for the open.

The failure stands, recorded and not repeated. Any change goes to Jon:
- making the example producer open eagerly in streaming mode, which changes a sample;
- or a note in the Windows guide to set `connect-timeout-ms` for live streams.

## Change: the example producer opens eagerly (Jon, 2026-12-02: options 1 and 2)

- **Option 1.** `framelink_av_producer` sets `connect-timeout-ms` on its `framelinksink` for every streaming session, not only coordinated ones, so the producer opens inside `start()`. The start time is fixed 500 ms ahead when the session is configured, so the open finishes before frame 0 is due. No deadlock: the consumer creates its channel before it signals READY, and the producer waits for READY before it starts.
- **Option 2.** [GST_AV_REFERENCE.md](../../GST_AV_REFERENCE.md#framelinksink) now advises setting `connect-timeout-ms` for live streams.

Checks at `33ebd797`:

| Check | Result |
|---|---|
| Windows: clean build, exports, full suite | exit 0; 90/50/2; **202/202** (`vulkan_nv12-slots` skipped: Linux only) ([log](run-33ebd797.log)) |
| Windows: the test alone ×20 with the timing patch | **0 failures.** Push at most 0.1 ms (was 95–111 ms); producer wake lag at most 2.4 ms; audio headroom 118 ms in every passing case (was a 55 ms median, 38 ms worst) ([figures](summary-33ebd797.txt)) |
| Linux, full suite run serially | **207/207** (1 skip) |
| Linux, full suite at `-j8` (a first run, not the baseline method) | 201/207. `install_consumer` failed because the build environment was not passed to that run. `m5_startup`, `m5_preconnect`, `m5_consumer_drain`, `broker_producer_stream` and `m5b_gst_av_example` failed timing or delivery checks in that run; all passed in the serial run. Parallel load is a likely cause but was not shown. Recorded, not attributed |
| Android | 153/155 (2 platform skips). Android does not build the A/V example apps, so the change does not reach it |
