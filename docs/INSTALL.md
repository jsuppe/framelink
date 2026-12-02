# Building, installing and using FrameLink 1.0

FrameLink 1.0 is a source release (decision 17): build it, install it into a prefix, then use it from your project with `find_package(framelink)` or pkg-config. The supported scope is in [CAPABILITY_MATRIX.md](CAPABILITY_MATRIX.md), and compatibility rules are in [m7/COMPATIBILITY.md](m7/COMPATIBILITY.md).

## Requirements

| | Windows | Linux | Android |
|---|---|---|---|
| Toolchain | MSVC (Visual Studio 2022 or Build Tools), from a developer prompt | GCC or Clang with C++17 | Android NDK (r28 tested), API 29 or later, arm64-v8a |
| Build tools | CMake ≥ 3.23, Ninja | CMake ≥ 3.23, Ninja, pkg-config | CMake ≥ 3.23, Ninja, pkg-config |
| GPU interop | D3D11 (Windows SDK) | `libgbm`, `libdrm` (Mesa) | AHardwareBuffer (NDK) |
| GStreamer (for the elements and the session library) | GStreamer ≥ 1.20 MSVC x86_64, runtime **and** development installers (tested 1.26.11); `GSTREAMER_1_0_ROOT_MSVC_X86_64` set by the installer | GStreamer ≥ 1.20 development packages: core, base, video, allocators, app; gio. EGL/GLES for the Linux GPU-staged readback | GStreamer for Android (static SDK), arm64 |

Without GStreamer, FrameLink builds the core C library only.

On Ubuntu (26.04 checked from a clean container), these packages are enough for the full build and test suite:

```sh
sudo apt-get install g++ cmake ninja-build pkg-config git python3 \
  libgbm-dev libdrm-dev libegl-dev libgles-dev \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly gstreamer1.0-tools
```

`python3` runs the A/V tests. `gstreamer1.0-plugins-ugly` provides `x264enc` for the hardware-decoder relay test's input. That test also needs the NVIDIA driver's `libcuda` (NVDEC) and skips without either. The native GPU tests need the GPU driver's userspace and access to its DRM render node; in a container, pass the GPU through (for NVIDIA: `--gpus all -e NVIDIA_DRIVER_CAPABILITIES=all --device /dev/dri`).

## Build and test (Windows and Linux)

```sh
cmake --preset ci
cmake --build --preset ci
ctest --preset ci            # GPU-free regressions (what hosted CI runs)
ctest --test-dir build       # everything, including native GPU tests
```

The `ci` preset builds Ninja Release, with the GStreamer elements, tests and samples, into `build/`. On Windows, run it from a Visual Studio developer prompt. To build only the libraries, configure with `-DFRAMELINK_BUILD_TESTS=OFF -DFRAMELINK_BUILD_SAMPLES=OFF`.

**Windows: GStreamer on `PATH`.** The MSVC installers (both `gstreamer-1.0-msvc-x86_64-<version>.msi` and `gstreamer-1.0-devel-msvc-x86_64-<version>.msi`, from <https://gstreamer.freedesktop.org/download/>, "Complete" install) set `GSTREAMER_1_0_ROOT_MSVC_X86_64` but do not put GStreamer on `PATH`. The tests, samples and applications need its DLLs, so before running anything:

```bat
set PATH=%GSTREAMER_1_0_ROOT_MSVC_X86_64%bin;%PATH%
```

Without it, most tests fail at once with exit code `0xC00004BC`. Check that the variable points at the version you mean to build against (`%GSTREAMER_1_0_ROOT_MSVC_X86_64%lib\pkgconfig\gstreamer-1.0.pc`). Hosted CI uses 1.26.11.

## Build (Android)

You need the Android NDK and the GStreamer for Android static SDK. The versions checked from a clean container were NDK r28c and GStreamer 1.24.13:
- the NDK from <https://dl.google.com/android/repository/android-ndk-r28c-linux.zip>, or the Android SDK manager;
- GStreamer from <https://gstreamer.freedesktop.org/data/pkg/android/1.24.13/gstreamer-1.0-android-universal-1.24.13.tar.xz>. Unpack it and point `FRAMELINK_GST_ANDROID_ROOT` at its `arm64` directory.

Running the device tests also needs `python3` and `adb` on the host.

```sh
cmake -S . -B build-android -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
  -DFRAMELINK_GST_ANDROID_ROOT=/path/to/gstreamer-android/arm64
cmake --build build-android
python3 tools/run_android_ctest.py build-android /data/local/tmp/fl-suite   # tests on a device over adb
```

Run the Android build with your host's `PKG_CONFIG_PATH` and `PKG_CONFIG_SYSROOT_DIR` unset, so that host GStreamer packages are not picked up.

## Install

```sh
cmake --install build --prefix /opt/framelink
```

| Installed | Where |
|---|---|
| Core library | Windows: `bin/framelink.dll`, `lib/framelink.lib`. Linux: `lib/libframelink.so.1`. Android: `lib/libframelink.a` |
| Session library (with GStreamer) | Windows: `bin/framelink_gst_session.dll`. Linux: `lib/libframelink_gst_session.so.1`. Android: `lib/libframelink_gst_session.a` |
| GStreamer plugin | Desktop: `lib/gstreamer-1.0/` (`gstframelink.dll`, `libgstframelink.so`). Android: `lib/libgstframelink.a`, linked into the app |
| Headers | Core: `include/`. Session and elements: `include/framelink/` |
| CMake package | `lib/cmake/framelink/` |
| pkg-config | `lib/pkgconfig/framelink.pc`, `framelink-gst-session.pc` |

The session library and the plugin must come from the same build. Install them together.

## Use from CMake

```cmake
find_package(framelink 1.0 CONFIG REQUIRED)        # add the prefix to CMAKE_PREFIX_PATH
target_link_libraries(app PRIVATE framelink::framelink)
if(framelink_HAS_GST_SESSION)
  target_link_libraries(app PRIVATE framelink::gst_session)   # brings GStreamer and gio
endif()
```

- **Linux:** the package finds GStreamer again through pkg-config.
- **Windows:** the package finds GStreamer from `GSTREAMER_ROOT` (a CMake or environment variable) or from `GSTREAMER_1_0_ROOT_MSVC_X86_64`.
- **Android:** the package's targets are static. Link GStreamer for Android in your app as for any GStreamer Android app, link `framelink::gstframelink`, and call `GST_PLUGIN_STATIC_REGISTER(framelink)` after `gst_init`.

The package version is compatible within major version 1 (`SameMajorVersion`).

## Use from pkg-config

```sh
PKG_CONFIG_PATH=/opt/framelink/lib/pkgconfig pkg-config --cflags --libs framelink
PKG_CONFIG_PATH=/opt/framelink/lib/pkgconfig pkg-config --cflags --libs framelink-gst-session
```

The `.pc` files are relocatable: they resolve the prefix from their own location.

## Use the GStreamer elements

Point GStreamer at the installed plugin, and put the libraries on the loader path:

```sh
# Linux
export GST_PLUGIN_PATH=/opt/framelink/lib/gstreamer-1.0
export LD_LIBRARY_PATH=/opt/framelink/lib:$LD_LIBRARY_PATH
gst-inspect-1.0 framelink
```

```bat
rem Windows
set GST_PLUGIN_PATH=C:\framelink\lib\gstreamer-1.0
set PATH=C:\framelink\bin;%GSTREAMER_1_0_ROOT_MSVC_X86_64%bin;%PATH%
gst-inspect-1.0 framelink
```

`gst-inspect-1.0 framelink` should report version 1.0.0 and six elements: `framelinksink` and `framelinksrc` (video), `framelinkaudiosink` and `framelinkaudiosrc` (PCM), and `framelinkavsink` and `framelinkavsrc` (the A/V convenience bins).

## Check an install

The `install_consumer` test (in `ctest --preset ci`) checks the install end to end:
1. installs the build into a fresh prefix;
2. checks that the package files, headers and plugin are present;
3. builds the small C program in `test/install_consumer/` with only `find_package(framelink)`;
4. runs that program against the installed libraries.

Diagnostics: set `FRAMELINK_DEBUG=1` for connection logs (errors always print). Tracing is described in [PERFORMANCE_TRACING.md](PERFORMANCE_TRACING.md).
