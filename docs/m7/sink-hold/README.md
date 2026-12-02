# Decision 7: which common sinks hold the last frame (2026-12-02)

Jon chose B on 2026-11-26 ([decision](../../m6/decisions-20261126.md)): name `appsink` in the reference as holding the last frame, after measuring the other common sinks on Linux, and on Android where they exist. It was not carried out in M6 ([correction](../../m6/EVIDENCE_REVIEW_20261201.md#correction-2026-12-01-decision-3-was-not-carried-out)). Jon put it into M7.2.

**Why it matters.** A FrameLink frame keeps its slot until the last reference to its buffer is dropped. A sink that keeps the last buffer it received takes one slot away from the ring. The earlier finding is the [Android burst-intake diagnostic](../../m6/fault-coverage/burst-transport/android-intake/README.md): with a native receiver, `appsink` held each frame until the next one arrived, and `enable-last-sample=false` did not change that.

## Method

[`fl_sink_hold`](../../../test/fl_sink_hold.cpp) is a diagnostic tool, not a CTest test. It is built on Linux, and on Android as `fl_sink_hold`, plus `fl_sink_hold_gl` with the OpenGL and autodetect plugins:
- `appsrc` pushes fresh, unpooled 320×180 BGRA system-memory buffers at 60 fps into the sink under test, with `sync=true`.
- A probe on the sink pad of the element the application links records each buffer's arrival. For a bin such as `glimagesink`, that is its ghost pad. A weak reference records when the buffer is freed.
- After 120 frames the tool idles for 500 ms with no EOS. It then sends EOS and sets the pipeline to NULL, checking at each step whether the last frame is still held.
- An `appsink` gets a callback that pulls each sample and drops it at once, as an application that keeps no reference would.
- On Android, `glimagesink` renders into an `AImageReader` window.

Each sink ran with `enable-last-sample` on (the default) and off, in 3 rounds per platform.

- **Linux:** this host, GStreamer 1.28.2, under `Xvfb` (Mesa software GL). There is no Wayland compositor, so `waylandsink` could not run ([results](linux.txt), [script](run-linux.sh)).
- **Android:** the qualification tablet (8483A, Android 15), with the project's static GStreamer Android SDK, which has no `waylandsink` ([results](android.txt)).

## Results

Identical in all 3 rounds on each platform.

| Sink | `enable-last-sample` | Holds each frame until the next arrives? | Last frame after 500 ms idle | Last frame after EOS | Linux hold, median | Android hold, median |
|---|---|---|---|---|---|---|
| `appsink` | on | **yes** (119/119) | **held** | **held** (freed at NULL) | 16.7 ms | 16.7 ms |
| `appsink` | off | **yes** (119/119) | **held** | **held** (freed at NULL) | 16.7 ms | 16.7 ms |
| `fakesink` | on | **yes** (119/119) | **held** | **held** (freed at NULL) | 16.7 ms | 16.7 ms |
| `fakesink` | off | no (0/119) | freed | freed | 0.01 ms | 0.05 ms |
| `glimagesink` | on or off | no (0/119) | freed | freed | 0.3–0.7 ms | 3.9–4.3 ms |
| `autovideosink` (chose `glimagesink` on both) | on or off | no (0/119) | freed | freed | 0.3–0.5 ms | 3.9–4.2 ms |
| `waylandsink` | — | not measured: no compositor on the Linux host; not in the Android SDK | | | | |

**Findings.**
1. **`appsink` holds the last frame it received until the next one arrives, and holds the final frame until the pipeline goes to NULL.** `enable-last-sample` does not change this. This reproduces the M6 native-receiver finding with system-memory frames, on both platforms.
2. **`fakesink` holds the last frame only through `enable-last-sample`**, which is on by default in every `GstBaseSink`. With it off, `fakesink` frees each frame as soon as it returns from rendering.
3. **`glimagesink`, and `autovideosink` (which chose it), do not hold system-memory frames.** Their upload copies the frame into a GL texture and frees the buffer within milliseconds.

**Not established.**
- **Native frames into GL sinks.** With native frames (dma-buf on Linux, AHardwareBuffer on Android, D3D11 on Windows), `glimagesink` can import the frame without copying it. It may then keep the frame for redraws. This was not measured, so the note does not claim GL sinks never hold.
- **`waylandsink`**, which could not run here.
- **Windows**, which was outside decision 7.

The reference note is in [GST_AV_REFERENCE.md](../../GST_AV_REFERENCE.md#framelinksrc).
