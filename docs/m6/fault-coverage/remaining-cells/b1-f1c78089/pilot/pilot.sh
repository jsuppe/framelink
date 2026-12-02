#!/bin/sh
# Decision 16 (B1): one recorded pilot per copy-out cell for the two outcomes
# producer credit changes: a 200 ms consumer stall (declared counted-drop) and
# a 200 ms producer burst (declared absorbed). Same profile as run_cells.sh.
#   pilot.sh BENCH PLUGIN OUT_DIR CELL...   (CELL: android-cpu-rgba-1080p60 ...)
set -eu
bench=$1 plugin=$2 out=$3; shift 3
mkdir -p "$out"
for cell in "$@"; do
  case $cell in
   *-1080p60) geom="--size 1920x1080 --fps 60 --arrival-budget-ms 17"; vframe=360;;
   *-4k30) geom="--size 3840x2160 --fps 30 --arrival-budget-ms 34"; vframe=180;;
  esac
  case $cell in
   android-cpu-*) mem="--format RGBA";;
   linux-gpu-readback-*) mem="--gpu-readback --format BGRA";;
  esac
  profile="$geom --pool 2 --video-queue 1 --output-queue-buffers 1 --latency-ms 0 --transport-only --no-output-preroll --seconds 12 --raw"
  pilot() { name=$1; shift; label="$cell-$name-pilot"
    "$bench" "$plugin" $profile $mem "$@" --out "$out" --label "$label" > "$out/$label.stdout" 2>&1 && rc=0 || rc=$?
    echo "$label rc=$rc $(grep -E '^fault\.(pass|outcome|producer_dropped|app_slot_drops|loss_marked)=|^consumer\.result=|^producer\.result=' "$out/$label.summary.txt" 2>/dev/null | tr '\n' ' ')" | tee -a "$out/run.log"
  }
  pilot stall200 --fault consumer-stall --fault-frame $vframe --fault-ms 200 --fault-expect counted-drop
  pilot burst200 --burst-queue --fault producer-burst --fault-frame $vframe --fault-ms 200 --fault-expect absorbed
done
