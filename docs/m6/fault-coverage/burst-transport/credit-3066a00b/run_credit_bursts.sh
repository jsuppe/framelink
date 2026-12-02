#!/bin/sh
# Decision 16 (A3): queued producer bursts with producer credit, by pool and
# unread queue, on one platform's native 1080p60 cell. Same profile and checks
# as docs/m6/fault-coverage/burst-transport/run_burst_faults.sh, plus --pool and
# --video-queue per configuration.
#   run_credit_bursts.sh BENCH PLUGIN OUT_DIR CELL [REPEATS]
set -eu
bench=$1 plugin=$2 out=$3 cell=$4 repeats=${5:-5}
mkdir -p "$out"
profile="--size 1920x1080 --fps 60 --output-queue-buffers 1 --latency-ms 0 --transport-only --no-output-preroll --arrival-budget-ms 17 --seconds 12 --raw --burst-queue"
case $cell in
 linux-native) mem="--native --format NV12";;
 android-native) mem="--native --format RGBA";;
 *) echo "unknown cell $cell"; exit 2;;
esac
run() { label=$1; shift
  "$bench" "$plugin" $profile $mem "$@" --out "$out" --label "$label" > "$out/$label.stdout" 2>&1 && rc=0 || rc=$?
  echo "$label rc=$rc $(grep -E '^fault.pass=' "$out/$label.summary.txt" 2>/dev/null)" | tee -a "$out/run.log"
}
for cfg in "2 1" "3 1" "4 2"; do
  set -- $cfg; pool=$1 queue=$2
  i=1
  while [ $i -le $repeats ]; do
    run "$cell-p${pool}q${queue}-burst200-$i" --pool $pool --video-queue $queue --fault producer-burst --fault-frame 360 --fault-ms 200 --fault-expect absorbed
    run "$cell-p${pool}q${queue}-burst5-$i" --pool $pool --video-queue $queue --fault producer-burst --fault-frame 360 --fault-ms 5 --fault-expect absorbed
    i=$((i+1))
  done
done
echo DONE
