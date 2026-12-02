# FrameLink 1.0 integration guide

How to choose a FrameLink path, run the example, deploy an application, and diagnose problems. What each platform is qualified for is in the [capability matrix](CAPABILITY_MATRIX.md); this guide does not extend it. Building and installing are in [INSTALL.md](INSTALL.md).

## 1. Choose a path

| You have | Use | Qualified on |
|---|---|---|
| A GStreamer pipeline on each side, video and audio | `framelinkavsink` (producer) and `framelinkavsrc` (consumer) with `session=`, or the individual elements with the session helpers ([example guide](../samples/GST_AV_EXAMPLE.md)) | Windows, Linux, Android |
| A consumer that can take GPU memory (a renderer, a GL or D3D11 sink, an encoder) | Native transport: `native-memory=true` on the consumer. One allocation, no payload copy | Windows (D3D11), Linux (DMA-BUF), Android (AHardwareBuffer, RGBA only) |
| A consumer that needs every frame in system memory | `shared-cpu=true` on both sides (the producer copies into shared memory); on Linux also `gpu-readback=true` (BGRA/RGBA) | Windows, Linux, Android ([limits](CAPABILITY_MATRIX.md#transport-paths)) |
| A Vulkan renderer | `framelink_vulkan.h` on top of the native ring ([VULKAN.md](VULKAN.md)) | Windows (NV12 refused), Linux, Android |
| Frames to pass on to a third process without copying | The read-only relay ([NATIVE_RELAY.md](../samples/NATIVE_RELAY.md)) | Windows, Linux, Android ([decoded relay limits](CAPABILITY_MATRIX.md#transport-paths)) |
| No GStreamer, raw frames | The C API in `framelink.h`, as in `framelink_producer` / `framelink_consumer` ([samples](../samples/README.md)) | Windows, Linux, Android |

**The primary profile** is what 1.0 is qualified in: native consumer memory, pool 2, unread video queue 1, output queue 1, latency 0. It adds no delay of its own. Use it unless you need a playout buffer. If you do, raise `latency-ms` and size the pool as in [section 4](#4-sizing-the-pool-and-queues).

## 2. Run the example in the primary profile

`framelink_gst_av` is built with the samples (`cmake --preset ci && cmake --build --preset ci`). Run both roles with the same private `--session` directory; either may start first. `--verify` checks frame and sample counts, contiguous audio timestamps and delivery time; with native memory it does not read pixels. `--display` renders instead (desktop only).

**Linux:**

```sh
export GST_PLUGIN_PATH=$PWD/build
build/framelink_gst_av consumer --session $XDG_RUNTIME_DIR/fl-demo --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10 --verify
build/framelink_gst_av producer --session $XDG_RUNTIME_DIR/fl-demo --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10
```

**Windows** (Developer PowerShell; the plugin's directory must be on `PATH` too, because GStreamer's registry scanner loads it in a separate process):

```powershell
$env:PATH = "$PWD\build;C:\Program Files\gstreamer\1.0\msvc_x86_64\bin;" + $env:PATH
$env:GST_PLUGIN_PATH = "$PWD\build"
build\framelink_gst_av consumer --session $env:TEMP\fl-demo --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10 --verify
build\framelink_gst_av producer --session $env:TEMP\fl-demo --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10
```

**Android** (the command-line build is statically linked and supports `--verify` only; native output is RGBA):

```sh
adb push build-android/framelink_gst_av /data/local/tmp/fl/
adb shell "cd /data/local/tmp/fl && export LD_LIBRARY_PATH=. TMPDIR=/data/local/tmp/fl && ./framelink_gst_av consumer --session /data/local/tmp/fl/s --profile primary --format RGBA --verify --seconds 10" &
adb shell "cd /data/local/tmp/fl && export LD_LIBRARY_PATH=. TMPDIR=/data/local/tmp/fl && ./framelink_gst_av producer --session /data/local/tmp/fl/s --profile primary --format RGBA --seconds 10"
```

Add `--bin` to either role to use the convenience bins instead of the individual elements; the forms interoperate. The test `gst_av_example_primary` runs these combinations ([results](m7/examples/)).

Other examples:
- [`framelink_producer` / `framelink_consumer`](../samples/README.md): the C API, with pixel verification.
- [Windows D3D decoder](../samples/D3D_DECODER.md): a hardware decoder feeding FrameLink.
- [Native relay](../samples/NATIVE_RELAY.md): forwarding frames without copying.

### Decoder and relay paths: the reference commands

The native decoder and relay paths have no separate user example. Their reference is the qualification programs that 1.0's results come from. Run them from a build of a clean checkout; the runners refuse a dirty tree (`--allow-dirty` is for development only) and need a new evidence directory.

**Relay graphs, two hops with PCM, three processes** (source → relay → final reader), with tracing on and a check that the relay moved ownership only:
- `far5_av`
- `broker_process`
- `broker_reservation`
- `decoder`, a hardware H.264 decode into the source's reservations: NVDEC on Linux, MediaCodec on Android, D3D11 on Windows.

```sh
# Linux and Windows
python3 tools/run_relay_qualification.py --build build --out <new-dir> --repeat 10
# Android (Android build; set ANDROID_SERIAL)
python3 tools/run_relay_qualification.py --build build-android --out <new-dir> --repeat 10 --adb /data/local/tmp/<scratch>
```

Linux and Android: 40/40 runs passed ([Linux](m6/linux-native-relay-qualification-61375e7/README.md), [Android](m6/android-native-relay-qualification-eb950cb/README.md)).

**One graph as a test.** Each graph is also a CTest test: `gst_relay_<name>_<linux|win|android>`, for example `ctest --test-dir build -R gst_relay_decoder_linux`. The decoder test skips, rather than fails, where its decoder plugins are missing.

**Relay at rate, primary profile.** The paced FAR4 → FAR5 harness, run in this order: a 5 s preflight, a 5 s traced run, then 1800 s. The 1800 s run happens only if the first two pass.

```sh
python3 tools/run_local_native_rate_cells.py --exe build/fl_gst_local_native_bench_<linux|win> --plugin <plugin> --out <new-dir>
python3 tools/run_local_native_rate_cells.py --exe build-android/fl_gst_local_native_bench_android --out <new-dir> --adb /data/local/tmp/<scratch>
```

The desktop cells are BGRA and NV12 at 1080p60 and 4K30. The Android cells are RGBA and NV12 at 1080p30, and RGBA and NV12 at 1080p60. Results and limits:
- [capability matrix](CAPABILITY_MATRIX.md#transport-paths);
- records: [Linux](m6/linux-native-relay-rate-0e8da98/README.md), [Android](m6/android-native-relay-rate-0e8da98/README.md), [Windows](m6/windows-native-relay-rate-0e8da98/README.md).

The Windows decoded relay is qualified as a short functional run at 1080p60 only, and not at 4K30. The **Windows D3D decoder** has its own example ([D3D_DECODER.md](../samples/D3D_DECODER.md)).

## 3. Deploy an application

**What to ship.** On every platform, `cmake --install` lays out the libraries, the GStreamer plugin, the public headers, a CMake package and pkg-config files ([INSTALL.md](INSTALL.md)). Ship `framelink`, `framelink_gst_session` and `gstframelink` from the same build: the plugin and the session library must match ([compatibility](m7/COMPATIBILITY.md)). Both peers must have the same `FL_VERSION` (6 in 1.0.x).

**Windows:**
- The GStreamer MSVC x86_64 runtime on `PATH`.
- The FrameLink plugin directory on both `GST_PLUGIN_PATH` and `PATH`.
- Both processes on the same adapter. Cross-adapter use is not supported.
- Set `session=` from code, not in `gst-launch` text, which drops backslashes.
- Reconnect through the retained device owner. The legacy fresh-device reconnect is a recorded failure ([matrix](CAPABILITY_MATRIX.md#reliability)).
- A display power change during a stream stalls the NVIDIA driver for 50–180 ms.

**Linux:**
- Access to the GPU's DRM render node.
- `GST_PLUGIN_PATH` pointing at the plugin directory, unless it is installed in GStreamer's system plugin path.
- The session directory under `$XDG_RUNTIME_DIR` or another current-user-only directory.

**Android:**
- GStreamer for Android, statically linked into your app.
- Register the FrameLink plugin with `GST_PLUGIN_STATIC_DECLARE(framelink)` and `GST_PLUGIN_STATIC_REGISTER(framelink)`, alongside `app`, `coreelements`, `gdp` and `gio`. `samples/gst_av_example.cpp` shows the list.
- Both processes need the same session directory, private to the app's user.
- GPU resets are not reported. Use your GL or Vulkan context's robustness query.

**Session directory.** It carries the rendezvous and authentication material. The producer creates it with current-user-only permissions. Both processes must run as the same user. Use a fresh directory per session, or let the bins manage it.

## 4. Sizing the pool and queues

A frame keeps its ring image until the last reference to its buffer is dropped.
- **Pool:** the pool must cover the unread queue, the frame being written, and every frame held downstream: queues, and sinks that keep the last frame.
- **Primary profile:** pool 2, with unread queue 1 and output queue 1.
- **With a playout latency:** use `pool >= ceil(latency × fps) + 2` ([example guide](../samples/GST_AV_EXAMPLE.md#timing-latency-and-pool-size)).
- **Sinks that hold the last frame** ([measured](m7/sink-hold/README.md)):
  - `appsink` holds each frame until the next one arrives, whatever `enable-last-sample` is set to.
  - `fakesink` holds one through `enable-last-sample`, which is on by default.
  - `glimagesink` copies system-memory frames and does not hold them.
  - Native frames into GL sinks were not measured.
- **Coordinated sessions** refuse an unread queue that does not fit: `queue + 2 <= pool`, or a pool of at least 2 for queue 1.
- **Producers in live streams:** set `connect-timeout-ms` on `framelinksink`, so the sink opens before the first frame. A lazy open costs about 160 ms on Windows ([reference](GST_AV_REFERENCE.md#framelinksink)).

## 5. Diagnostics

- **Element messages.** Watch the bus for:
  - `framelink-sink-stats`: received, submitted, dropped and ring-full counts;
  - `framelink-source-sequence-gap`: frames the consumer never saw.
  
  The example prints both to stderr.
- **GStreamer debug.** `GST_DEBUG=framelink:5` logs connection, ring and stop events. `framelinkavsink` and `framelinkavsrc` have their own categories.
- **Tracing.** `FRAMELINK_TRACE=<prefix>` and `FRAMELINK_GST_TRACE=<prefix>` write per-process CSV traces on clean exit. `tools/trace_report.py` summarises them ([PERFORMANCE_TRACING.md](PERFORMANCE_TRACING.md)). The overhead is measured; leave tracing off in production.
- **The example's verify line** is one JSON object with counts, delivery delay (`lag_min_ms`, `lag_max_ms`) and the profile used.

## 6. Troubleshooting

| Message or symptom | Cause | What to do |
|---|---|---|
| "coordinated video frame replaced before it was read: the producer delivered faster than real time" | The producer's source is not paced in real time (a decoder or file chain without `clocksync`), the consumer paused, or the consumer took longer than a frame period to read a frame | Pace non-live sources with `clocksync`; keep the consumer running; for large frames into system memory use `shared-cpu` or `native-memory` ([real-time delivery](../samples/GST_AV_EXAMPLE.md#real-time-delivery)) |
| "FrameLink producer readiness deadline" | `framelinksink` with `connect-timeout-ms` set found no consumer channel in time | Start the consumer, check that both use the same channel or session, or raise the timeout |
| "consumer did not report ready before the deadline" (producer) | The consumer failed during setup (see its own error) or never started | Read the consumer's error first; it names the cause |
| "native AHB output currently requires exact RGBA/RGB10 layout; opaque YUV is not NV12 bytes" | Android native output was asked for BGRA or NV12 | Use RGBA with `native-memory` on Android, or the shared-CPU path for NV12 |
| "video lease rejected" in your own element-mode consumer | A `native-memory=true` `framelinksrc` was given a ring opened without deferred release | Open the consumer side with `FL_DEFER_RELEASE` (as `samples/gst_av_example.cpp` does), or use `framelinkavsrc`, which does it |
| "negotiated video queue exceeds ring capacity" | The unread queue does not fit the pool | Raise the pool or lower `video-queue-frames` ([section 4](#4-sizing-the-pool-and-queues)) |
| "FrameLink producer failed: invalid input" / "… overload", "FrameLink peer closed or failed" | The peer ended the session; the first two carry the producer's reason, the third is a crash or close | Match on these stable texts, not GStreamer's generic flow error; start a new session (NULL and back) |
| "framelinkavsrc / framelinkavsink with session= requires the pipeline system clock …" | The application fixed a non-system pipeline clock | Do not set another pipeline clock on a FrameLink A/V pipeline |
| `framelink-source-sequence-gap` messages | Frames were replaced in the ring before the consumer took them: the pool is too small for what downstream holds, or the consumer is slow | Size the pool as in section 4; check for sinks that hold frames |
| First frames and their audio late at startup on Windows | `framelinksink` connects lazily on its first frame (about 160 ms) | Set `connect-timeout-ms` ([diagnosis](m7/source-drift/README.md)) |
| `FL_DEVICE_LOST` (C API) | This process's GPU device was reset or removed (Windows, Linux) | Recreate GPU objects and reconnect. `FL_DISCONNECTED` means the peer went away instead |
| `FL_GPU_SYNC` consumer shows a frame of zeros after a producer crash | The producer died before its GPU work ran; the fence released your wait anyway | Call `flFrameConfirmed` (or `flVkFrameConfirmed`) after your reads complete and discard the frame unless it returns `FL_OK` ([compatibility](m7/COMPATIBILITY.md)) |
| Windows: the plugin is not found though `GST_PLUGIN_PATH` is set | The registry scanner process cannot load `gstframelink.dll`'s dependencies | Put the plugin directory on `PATH` as well |
| Windows: the session path is mangled in `gst-launch-1.0` | Launch syntax drops backslashes | Set `session` from code |
