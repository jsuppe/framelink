#!/bin/sh
# M7.3 Android clean build (Jon, 2026-12-02: clean containers). Runs inside a
# fresh ubuntu:26.04 container; W is a work directory mounted at the same path
# on the host, so the host can run the device suite from W/src/build-android.
# Follows docs/INSTALL.md (Build (Android)); steps not in the docs are EXTRA.
set -u
step() { echo "=== $*"; }
export DEBIAN_FRONTEND=noninteractive
step "build tools (INSTALL.md: CMake >= 3.23, Ninja, pkg-config)"
apt-get update -qq >/dev/null
apt-get install -y -qq cmake ninja-build pkg-config >/tmp/apt1.log 2>&1; echo "documented tools exit $?"
apt-get install -y -qq git python3 curl unzip xz-utils ca-certificates >/tmp/apt2.log 2>&1; echo "EXTRA git python3 curl unzip xz-utils exit $?"
cmake --version | head -1
step "EXTRA: Android NDK r28 (INSTALL.md names r28 but not where to get it)"
cd "$W"
curl -fsSL -o ndk.zip https://dl.google.com/android/repository/android-ndk-r28c-linux.zip; echo "ndk download exit $?"
unzip -q ndk.zip && rm ndk.zip; export ANDROID_NDK=$W/android-ndk-r28c; head -2 $ANDROID_NDK/source.properties
step "EXTRA: GStreamer for Android static SDK (INSTALL.md names it but not the version or where to get it)"
mkdir -p gst && curl -fsSL https://gstreamer.freedesktop.org/data/pkg/android/1.24.13/gstreamer-1.0-android-universal-1.24.13.tar.xz | tar -xJ -C gst; echo "gstreamer download exit $?"
ls gst
step "clean checkout"
git clone -q /bundle/m7.bundle "$W/src" && cd "$W/src" && git checkout -q --detach "$REV" && git log --oneline -1
step "build (INSTALL.md, Android)"
unset PKG_CONFIG_PATH PKG_CONFIG_SYSROOT_DIR
cmake -S . -B build-android -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
  -DFRAMELINK_GST_ANDROID_ROOT=$W/gst/arm64 > /tmp/configure.log 2>&1; echo "configure exit $?"; tail -5 /tmp/configure.log
cmake --build build-android > /tmp/build.log 2>&1; echo "build exit $?"; grep -E "error|FAILED" /tmp/build.log | head -10
step "install (INSTALL.md)"
cmake --install build-android --prefix $W/prefix > /tmp/install.log 2>&1; echo "install exit $?"; ls $W/prefix/lib | head
cp /tmp/*.log "$W/" 2>/dev/null
chmod -R a+rwX "$W"
step done
