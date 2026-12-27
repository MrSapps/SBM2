#!/bin/bash
# Run a heavy job (replay check, hybrid -c, fuzz, agentrun, scenario.py) under the machine-wide budget:
# at most $HEAVY_SLOTS jobs at once (default 3) across all users of this script, pinned to the last
# $HEAVY_SLOTS cores, under nice 19 and a hard time limit ($HEAVY_TIMEOUT, default 7200 s; exit code
# 137 when it hits). Waits for a free slot (every $HEAVY_POLL seconds, default 5; builds more often, so they go before the checks). Memory: all jobs together get 2 GB, no swap -- they run in
# one systemd user slice (sbm2.slice) with that limit. Run builds through it too.
#   tools/heavy.sh build/port/hybrid baserom.sfc RUN -c
#   tools/heavy.sh make build/port/hybrid
set -u
SLOTS=${HEAVY_SLOTS:-3}
DIR=${HEAVY_LOCKDIR:-/tmp/sbm2-heavy}
mkdir -p "$DIR"
POLL=${HEAVY_POLL:-5}; [ "${1:-}" = make ] && POLL=0.2
N=$(nproc)
CPUS="$((N - SLOTS))-$((N - 1))"
systemctl --user set-property --runtime sbm2.slice MemoryMax=2G MemorySwapMax=0 ||
  { echo "heavy.sh: cannot set the 2 GB limit" >&2; exit 1; }
while :; do
  for i in $(seq 0 $((SLOTS - 1))); do
    exec {fd}>"$DIR/slot$i.lock"
    if flock -n "$fd"; then
      ulimit -v 2000000
      # a hung job (e.g. a poisoned replay spinning) must never hold a slot for good: hard kill after
      # $HEAVY_TIMEOUT seconds (default 2 h; the longest normal job, a whole-game replay check, takes well under that)
      systemd-run --user --scope -q --slice=sbm2.slice taskset -c "$CPUS" nice -n 19 timeout -s KILL "${HEAVY_TIMEOUT:-7200}" "$@"
      rc=$?
      exit $rc
    fi
    exec {fd}>&-
  done
  sleep $POLL
done
