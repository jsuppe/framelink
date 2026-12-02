#!/bin/sh
# M7.3 Linux clean-install run (Jon, 2026-12-02: clean containers). Runs inside
# a fresh ubuntu:24.04 container with the GPU passed through. Follows
# docs/INSTALL.md and docs/GUIDE.md as written; every step not in the docs is
# marked EXTRA so the docs can be fixed. /bundle holds a git bundle of the
# release branch; REV is the revision.
set -u
step() { echo "=== $*"; }
step "documented packages (INSTALL.md, Ubuntu)"
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
# EXTRA: sudo is not present in a container running as root; apt-get as root.
apt-get install -y -qq ninja-build pkg-config libgbm-dev libdrm-dev libegl-dev libgles-dev \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-tools >/tmp/apt1.log 2>&1
echo "documented install exit $?"
step "toolchain row: GCC or Clang with C++17, CMake >= 3.23 (not in the apt line)"
apt-get install -y -qq g++ cmake git python3 >/tmp/apt2.log 2>&1
echo "EXTRA install g++ cmake git python3 exit $?"
cmake --version | head -1; g++ --version | head -1; python3 --version
step "clean checkout"
git clone -q /bundle/m7.bundle /src && cd /src && git checkout -q --detach "$REV" && git log --oneline -1
step "build (INSTALL.md)"
cmake --preset ci >/tmp/configure.log 2>&1; echo "configure exit $?"; tail -5 /tmp/configure.log
cmake --build --preset ci >/tmp/build.log 2>&1; echo "build exit $?"; grep -E "error|FAILED" /tmp/build.log | head -10
step "ctest --preset ci"
ctest --preset ci 2>&1 | tail -4
step "ctest --test-dir build (everything)"
ctest --test-dir build > /out/ctest-full.log 2>&1; echo "full suite exit $?"
grep -E "tests passed|\*\*\*Failed|\*\*\*Timeout|\*\*\*Exception|Skipped" /out/ctest-full.log | head -40
step "install (INSTALL.md)"
cmake --install build --prefix /opt/framelink >/tmp/install.log 2>&1; echo "install exit $?"
step "use the GStreamer elements (INSTALL.md)"
export GST_PLUGIN_PATH=/opt/framelink/lib/gstreamer-1.0
export LD_LIBRARY_PATH=/opt/framelink/lib:${LD_LIBRARY_PATH:-}
gst-inspect-1.0 framelink 2>&1 | grep -E "Version|framelink[a-z]*:|^  [a-z]" | head -12
step "guide: run the example in the primary profile (GUIDE.md, Linux)"
# EXTRA: XDG_RUNTIME_DIR is not set in a container; the guide uses it.
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/tmp/xdg}; mkdir -p -m 700 "$XDG_RUNTIME_DIR"
export GST_PLUGIN_PATH=$PWD/build
build/framelink_gst_av consumer --session $XDG_RUNTIME_DIR/fl-demo --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10 --verify > /tmp/c.out 2>/tmp/c.err &
sleep 0.5
build/framelink_gst_av producer --session $XDG_RUNTIME_DIR/fl-demo --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10 2>/tmp/p.err; echo "producer exit $?"
wait $!; echo "consumer exit $?"; cat /tmp/c.out; tail -3 /tmp/c.err
cp /tmp/*.log /tmp/*.err /tmp/c.out /out/ 2>/dev/null
step done
