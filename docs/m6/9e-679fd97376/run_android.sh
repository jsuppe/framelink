#!/bin/sh
# 9e on Android (Jon, 2026-12-01: only what changed), on the frozen 679fd97376
# product code. Phases in order on the tablet; every failure stands.
#   run_android.sh EVIDENCE_DIR SERIAL
# Run from the FrameLink checkout with build-android built at the frozen
# product code and vkrender's renderer APK (pinned to 679fd973) installed.
set -u
E=$1 S=$2; [ -e "$E" ] && { echo "$E exists"; exit 2; }
mkdir -p "$E"; B=build-android; FC=docs/m6/fault-coverage; D=/data/local/tmp/fl-9e
export ANDROID_SERIAL=$S
log() { echo "$(date -u +%FT%TZ) $*" | tee -a "$E/run.log"; }
log "start $(git rev-parse HEAD)"
# 1. Suite
log "suite"; python3 tools/run_android_ctest.py $B /data/local/tmp/fl-suite-9e > "$E/suite.log" 2>&1; log "suite rc=$? $(grep TOTAL "$E/suite.log")"
# 2-3. Faults and growth on the device
adb shell "rm -rf $D && mkdir -p $D/tmp" && adb push $B/fl_gst_av_bench $FC/remaining-cells/run_cells.sh $FC/remaining-cells/run_cycle_cells.sh $FC/cycle-faults/run_cycle_faults.sh $D/ > /dev/null
for c in android-native-rgba-1080p60-element android-native-rgba-4k30 android-cpu-rgba-1080p60 android-cpu-rgba-4k30; do
  adb shell "cd $D && TMPDIR=$D/tmp sh run_cells.sh ./fl_gst_av_bench x $D/faults/$c $c 5" > /dev/null 2>&1
  mkdir -p "$E/faults/$c"; adb pull $D/faults/$c/. "$E/faults/$c/" > /dev/null
  log "faults $c pass $(grep -c 'pass=yes' "$E/faults/$c/run.log")/$(wc -l < "$E/faults/$c/run.log")"
done
adb shell "cd $D && TMPDIR=$D/tmp sh run_cycle_faults.sh ./fl_gst_av_bench x $D/growth android-native" > /dev/null 2>&1
adb shell "cd $D && TMPDIR=$D/tmp sh run_cycle_cells.sh ./fl_gst_av_bench x $D/growth android-cpu-rgba-1080p60" > /dev/null 2>&1
mkdir -p "$E/growth"; adb pull $D/growth/. "$E/growth/" > /dev/null
for f in "$E"/growth/*.summary.txt; do log "growth $(basename $f .summary.txt) $(python3 $FC/cycle-faults/check_cycle_faults.py $f | tail -1)"; done
# 4. Lifecycle (M6.3)
mkdir -p "$E/lifecycle"
for s in lifecycle lifecycle-shared; do
  python3 tools/m6_bench_matrix.py --build $B --adb $S --set $s --platform android --evidence "$E/lifecycle" --out "$E/lifecycle/$s.json" > "$E/lifecycle/$s.log" 2>&1
  log "$s rc=$? $(grep -c '^PASS' "$E/lifecycle/$s.log") pass, $(grep -c '^FAIL' "$E/lifecycle/$s.log") fail"
done
adb push $B/fl_read_leases $D/ > /dev/null; adb shell "cd $D && TMPDIR=$D/tmp ./fl_read_leases --cycles 100" > "$E/lifecycle/read-leases.log" 2>&1; log "read-leases rc=$?"
# 5. Renderer identity (6a), the 2026-11-27 passing cells, latency 100 ms
mkdir -p "$E/renderer"
run6a() { name=$1; shift; d="$E/renderer/$name"
  python3 docs/m6/renderer-identity-6a/capture_android.py --serial $S --out "$d" --latency-ms 100 "$@" > "$d.capture.json" 2> "$d.capture.err"
  python3 tools/check_renderer_identity.py "$d"/*-av --fps 60 --seconds 5 --latency-ms 100 --json "$d.identity.json" > /dev/null 2>&1
  log "renderer $name rc=$?"; }
for i in 1 2 3; do run6a nv12-720p60-$i --format NV12 --width 1280 --height 720; done
for i in 1 2; do run6a bgra-360p60-$i --format BGRA --width 640 --height 360; done
log DONE
