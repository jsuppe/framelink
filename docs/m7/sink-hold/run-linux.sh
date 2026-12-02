#!/bin/sh
# Decision 7 sink-hold measurement, Linux, under Xvfb (no Wayland compositor).
for sink in "appsink" "fakesink sync=true" "glimagesink" "autovideosink" "waylandsink"; do
  for ls in on off; do
    ./fl_sink_hold "$sink" --last-sample $ls 2>&1 | grep -E "^RESULT" || echo "RESULT sink=$sink enable_last_sample=$ls status=no-result"
  done
done
