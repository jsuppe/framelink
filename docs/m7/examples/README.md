# M7.2: the example in the primary profile (2026-12-02)

Jon chose to extend `framelink_gst_av` so that it runs in the zero-added-delay profile that 1.0 is qualified in. `--profile primary` (both roles) selects native consumer memory, pool 2, unread video queue 1, output queue 1 and latency 0. Its use is in the [integration guide](../../GUIDE.md#2-run-the-example-in-the-primary-profile). The test `gst_av_example_primary` runs every combination of element and bin on the two sides: BGRA and NV12 on desktop, and RGBA on Android, whose only native output format is RGBA.

| Platform | Result |
|---|---|
| Linux (`8f8151e3`) | `gst_av_example_primary` 8/8 runs and both parity checks pass; delivery 0.2–7.6 ms. `m5b_gst_av_example` unchanged, passes ([results](linux-example-tests.txt)). Full suite **208/208** (1 skip). The guide's NV12 1080p60 command was run by hand during development: all 8 element/bin × format combinations passed, delivery at most 15 ms |
| Windows (`6b0d0049`) | The guide's Windows commands as written (NV12 1080p60, 10 s): **pass**, 600/600 frames, 480000/480000 samples, delivery 0.1–5.3 ms. The driver did not capture the consumer's exit code (a `Start-Process` quirk); the verdict is the verify line's `"result":"pass"`. `gst_av_example_primary` 8/8 runs pass; delivery 0.1–4.0 ms. `m5b_gst_av_example` passes. Full suite **203/203** (1 skip) ([log](windows-6b0d0049.log), [driver](m72-check.ps1)) |
| Android | Through the test driver with `--adb`: **10/10** RGBA runs pass; delivery 1.0–23.9 ms ([results](android-primary.txt)). The guide's Android commands, run as written: pass, 300/300 frames, 480000/480000 samples, delivery at most 18.8 ms. Full suite **153/155** (2 platform skips) |

**Failures, recorded.** The first Android run used BGRA and NV12. All 8 runs were refused at start with "native AHB output currently requires exact RGBA/RGB10 layout; opaque YUV is not NV12 bytes" ([log](android-primary-bgra-nv12-refused.txt)). That refusal is by design, so the Android cases now use RGBA.

**Not a qualification.** These are short functional runs (3–10 s). The rate qualification of each cell is the M6 evidence behind the [capability matrix](../../CAPABILITY_MATRIX.md). The largest Android delivery figure, 23.9 ms, exceeds the 17 ms frame period. The example's own check allows 100 ms.
