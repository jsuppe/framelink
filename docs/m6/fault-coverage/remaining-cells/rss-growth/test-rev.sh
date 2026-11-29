#!/bin/sh
# test-rev.sh REV: build bench+plugin at REV and measure consumer RSS slope (60-230 s, 1080p60 GPU-staged)
set -u
REV=$1; B=${B:?set B to a scratch directory}; W=$B/src-$REV; OUT=$B/out-$REV
REPO=${REPO:?set REPO to the repository root}; F="python3 $REPO/tools/localenv_filter.py"
cd $REPO
[ -d $W ] || git -c filter.localenv.process="$F process" -c filter.localenv.smudge="$F smudge" -c filter.localenv.clean="$F clean" worktree add --detach $W $REV > $B/wt-$REV.log 2>&1 || { echo "$REV worktree-failed"; exit 1; }
O=${SYSROOT:?set SYSROOT to the GStreamer sysroot overlay}
cd $W
export PKG_CONFIG_PATH=$O/usr/lib/x86_64-linux-gnu/pkgconfig:$O/usr/share/pkgconfig PKG_CONFIG_SYSROOT_DIR=$O
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release > $B/cfg-$REV.log 2>&1 && cmake --build build -j8 --target fl_gst_av_bench gstframelink > $B/build-$REV.log 2>&1 || { echo "$REV build-failed"; exit 1; }
mkdir -p $OUT
build/fl_gst_av_bench build/libgstframelink.so --gpu-readback --format BGRA --pool 2 --video-queue 1 --output-queue-buffers 1 --latency-ms 0 --transport-only --no-output-preroll --raw --seconds 240 --fps 60 --size 1920x1080 --arrival-budget-ms 17 --out $OUT --label r > $OUT/r.stdout 2>&1
grep "^series.t_cpums" $OUT/r-consumer.txt | cut -d= -f2 | python3 -I -c "
import sys
p=[x.split(':') for x in sys.stdin.read().strip().split(';') if x]
sel=[(float(a[0]),int(a[2])) for a in p if 60<=float(a[0])<=230]
n=len(sel);mx=sum(a for a,_ in sel)/n;my=sum(b for _,b in sel)/n
print('$REV slope=%.0f kB/min %d->%d'%(sum((a-mx)*(b-my) for a,b in sel)/sum((a-mx)**2 for a,_ in sel)*60,sel[0][1],sel[-1][1]))" 2>&1 || echo "$REV run-failed $(grep -m1 complete= $OUT/r.summary.txt)"
