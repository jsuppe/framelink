#!/bin/sh
# 9e on Linux (Jon, 2026-12-01: only what changed), on the frozen 679fd97376
# product code. Phases in order, one at a time; every failure stands.
#   run_linux.sh EVIDENCE_DIR VKRENDER_BUILD
# Run from the FrameLink checkout with build-gst built at the frozen product
# code (see README). EVIDENCE_DIR must not exist.
set -u
E=$1 VKR=$2; [ -e "$E" ] && { echo "$E exists"; exit 2; }
mkdir -p "$E"; B=build-gst; P=$B/libgstframelink.so; FC=docs/m6/fault-coverage
log() { echo "$(date -u +%FT%TZ) $*" | tee -a "$E/run.log"; }
log "start $(git rev-parse HEAD)"
# 1. Suite
log "suite"; (cd $B && ctest --output-on-failure > "$E/suite.log" 2>&1); log "suite rc=$? $(grep -E 'tests passed|tests failed' "$E/suite.log")"
# 2. Faults: the decision 15 cells, 5 repeats of each declared case
for c in linux-native-bgra-1080p60 linux-native-bgra-4k30 linux-native-nv12-4k30 linux-native-nv12-1080p60-element linux-gpu-readback-bgra-1080p60 linux-gpu-readback-bgra-4k30; do
  sh $FC/remaining-cells/run_cells.sh $B/fl_gst_av_bench $P "$E/faults/$c" $c 5 > /dev/null 2>&1
  log "faults $c pass $(grep -c 'pass=yes' "$E/faults/$c/run.log")/$(wc -l < "$E/faults/$c/run.log")"
done
# 3. Growth across repeated faults (100 cycles, odd cycles faulted)
sh $FC/cycle-faults/run_cycle_faults.sh $B/fl_gst_av_bench $P "$E/growth" linux-native > /dev/null 2>&1
sh $FC/cycle-faults/run_cycle_faults.sh $B/fl_gst_av_bench $P "$E/growth" linux-shared-cpu > /dev/null 2>&1
sh $FC/remaining-cells/run_cycle_cells.sh $B/fl_gst_av_bench $P "$E/growth" linux-gpu-readback-bgra-1080p60 > /dev/null 2>&1
for f in "$E"/growth/*.summary.txt; do log "growth $(basename $f .summary.txt) $(python3 $FC/cycle-faults/check_cycle_faults.py $f | tail -1)"; done
# 4. Lifecycle (M6.3): native, shared CPU, held leases
mkdir -p "$E/lifecycle"
for s in lifecycle lifecycle-shared; do
  python3 tools/m6_bench_matrix.py --build $B --set $s --platform linux --evidence "$E/lifecycle" --out "$E/lifecycle/$s.json" > "$E/lifecycle/$s.log" 2>&1
  log "$s rc=$? $(grep -c '^PASS' "$E/lifecycle/$s.log") pass, $(grep -c '^FAIL' "$E/lifecycle/$s.log") fail"
done
$B/fl_read_leases --cycles 100 > "$E/lifecycle/read-leases.log" 2>&1; log "read-leases rc=$?"
# 5. Renderer identity (6a): FrameLink producer into vkrender, 5 s, latency 0
mkdir -p "$E/renderer"
for f in BGRA NV12; do for i in 1 2 3 4 5; do
  d="$E/renderer/$(echo $f | tr A-Z a-z)-$i"
  python3 docs/m6/renderer-identity-6a/capture_linux.py --renderer-build "$VKR" --out "$d" --format $f > "$d.capture.json" 2> "$d.capture.err"
  python3 tools/check_renderer_identity.py "$d"/*-av --fps 60 --seconds 5 --latency-ms 0 --json "$d.identity.json" > /dev/null 2>&1
  log "renderer $(basename $d) rc=$?"
done; done
log DONE
