#!/bin/sh
# Binary search over first-parent history: slope >= 100 kB/min is bad.
cd "${REPO:?set REPO to the repository root}"
B=${B:?set B to a scratch directory outside the repository}
git rev-list --first-parent --reverse 4f40c517..92a75664 | cut -c1-8 > $B/revs.txt
lo=0; hi=$(wc -l < $B/revs.txt)   # revs[hi] (1-based) is known bad; lo=0 is 4f40c517 good
while [ $((hi-lo)) -gt 1 ]; do
  mid=$(((lo+hi)/2)); rev=$(sed -n "${mid}p" $B/revs.txt)
  line=$(sh $B/test-rev.sh $rev | tail -1); echo "$mid $line"
  s=$(echo "$line" | sed -n 's/.*slope=\(-\{0,1\}[0-9]*\).*/\1/p')
  if [ -z "$s" ]; then echo "untestable $rev; stopping"; break; fi
  if [ "$s" -ge 100 ]; then hi=$mid; else lo=$mid; fi
  rm -rf "$B/src-$rev/build"
done
echo "first bad: $(sed -n "${hi}p" $B/revs.txt) (last good index $lo)"
echo DONE
