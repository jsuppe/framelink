#!/bin/sh
# M6.2e: the final-revision 1800 s cells at the primary zero-added-delay profile
# (pool 2, unread queue 1, output queue 1, latency 0, transport only, no output
# preroll), judged by the M6.2b budget (gate.py). One cell after another.
#   [DURATION=s] run_cells.sh BENCH PLUGIN OUT_DIR CELL...   (default 1800 s; shorter only for a smoke check)
#   CELL: native-bgra-1080p60, native-nv12-4k30, native-rgba-1080p60,
#         gpu-readback-bgra-1080p60 (Linux), cpu-rgba-4k30 (Android), ...
# On Android, PLUGIN is ignored (static build); pass x.
set -eu
bench=$1 plugin=$2 out=$3; shift 3
mkdir -p "$out"
profile="--pool 2 --video-queue 1 --output-queue-buffers 1 --latency-ms 0 --transport-only --no-output-preroll --raw --seconds ${DURATION:-1800}"
for cell in "$@"; do
  mem=${cell%%-*}; rest=${cell#*-}; fmt=$(echo ${rest%%-*} | tr a-z A-Z); size=${rest#*-}
  case $size in
    1080p60) geom="--size 1920x1080 --fps 60 --arrival-budget-ms 17";;
    4k30) geom="--size 3840x2160 --fps 30 --arrival-budget-ms 34";;
    *) echo "unknown size $size"; exit 2;;
  esac
  case $mem in
    native) m="--native --format $fmt";;
    gpu) m="--gpu-readback --format $fmt";;
    cpu) m="--format $fmt";;
    *) echo "unknown memory $mem"; exit 2;;
  esac
  echo "$(date -u +%FT%TZ) start $cell" >> "$out/run.log"
  "$bench" "$plugin" $profile $geom $m --out "$out" --label "$cell" > "$out/$cell.stdout" 2>&1 || true
  echo "$(date -u +%FT%TZ) end $cell: $(grep '^complete=' "$out/$cell.summary.txt" 2>/dev/null)" >> "$out/run.log"
done
echo DONE >> "$out/run.log"
