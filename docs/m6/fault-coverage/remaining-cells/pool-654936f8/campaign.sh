#!/bin/sh
cd .
sha256sum build-gst/fl_gst_av_bench build-gst/libgstframelink.so > $OUT/binaries.sha256
sh docs/m6/fault-coverage/remaining-cells/run_cycle_cells.sh build-gst/fl_gst_av_bench build-gst/libgstframelink.so $OUT/cycles linux-gpu-readback-bgra-1080p60
for f in $OUT/cycles/*.summary.txt; do python3 docs/m6/fault-coverage/cycle-faults/check_cycle_faults.py $f | tail -1; grep '^cycle.slot_drops.total' $f; done
for c in linux-gpu-readback-bgra-1080p60 linux-gpu-readback-bgra-4k30; do
  sh docs/m6/fault-coverage/remaining-cells/run_cells.sh build-gst/fl_gst_av_bench build-gst/libgstframelink.so $OUT/cells/$c $c 5 >/dev/null
  echo "$c pass $(grep -c 'pass=yes' $OUT/cells/$c/run.log)/$(wc -l < $OUT/cells/$c/run.log)"; grep -v 'pass=yes' $OUT/cells/$c/run.log || true
done
# The RSS bisect endpoints that followed are recorded in ../rss-growth/.
echo DONE
