#!/bin/bash
# Run a heavy job (replay check, hybrid -c, fuzz, agentrun, scenario.py) under the machine-wide budget:
# at most $HEAVY_SLOTS jobs at once (default 3) across all users of this script, pinned to the last
# $HEAVY_SLOTS cores, under nice 19 and a 2 GB address-space cap. Waits for a free slot.
#   tools/heavy.sh build/port/hybrid baserom.sfc RUN -c
set -u
SLOTS=${HEAVY_SLOTS:-3}
DIR=${HEAVY_LOCKDIR:-/tmp/sbm2-heavy}
mkdir -p "$DIR"
N=$(nproc)
CPUS="$((N - SLOTS))-$((N - 1))"
while :; do
  for i in $(seq 0 $((SLOTS - 1))); do
    exec {fd}>"$DIR/slot$i.lock"
    if flock -n "$fd"; then
      ulimit -v 2000000
      taskset -c "$CPUS" nice -n 19 "$@"
      rc=$?
      exit $rc
    fi
    exec {fd}>&-
  done
  sleep 5
done
