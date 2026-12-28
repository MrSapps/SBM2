#!/bin/bash
# The bot plays on from moments that beat it once (test/scenarios, test/README.md).
#   tools/scenarios.sh            those that take a few seconds and that it gets through
#   tools/scenarios.sh all        all of them (about 20 minutes)
#   tools/scenarios.sh NAME...    those whose name contains a NAME
# DATA = the folder of asset files, BIN = where the bot is, OUT = where the logs go. Status 0: it got through all but
# those marked as lost.
cd "$(dirname "$0")/.." || exit 2
export DATA=${DATA:-assets} BIN=${BIN:-build/bin} OUT=${OUT:-build/scratch/scenarios}
WORKERS=3

# worker N FILES...: every WORKERS-th of the files, from the N-th on.
if [ "$1" = worker ]; then
  next=$2; shift 2; n=0
  for file in "$@"; do
    [ $((n++ % WORKERS)) = "$next" ] || continue
    name=$(basename "$file" .txt); log=$OUT/$name.log
    "$BIN/bot" "$DATA" --scenario "$file" > "$log" 2>&1; status=$?
    end=$(tail -2 "$log" | tr -s ' ' | tr '\n' ';')
    if [ $status = 0 ]; then
      grep -q '^lost' "$file" && echo "BETTER $name: it gets through now, take \"lost\" out" || echo "ok     $name"
    elif [ $status = 1 ] && grep -q '^lost' "$file"; then echo "lost   $name (as before) $end"
    else echo "FAIL   $name $end"; fi
  done
  exit 0
fi

files=()
for file in test/scenarios/*.txt; do
  if [ $# = 0 ]; then grep -qE '^(slow|lost)' "$file" && continue
  elif [ "$1" != all ]; then
    wanted=0; for w in "$@"; do [[ $(basename "$file" .txt) == *$w* ]] && wanted=1; done
    [ $wanted = 1 ] || continue
  fi
  files+=("$file")
done
[ ${#files[@]} -gt 0 ] || { echo "FAIL   no such scenario"; exit 1; }
mkdir -p "$OUT"
for ((n = 0; n < WORKERS; n++)); do tools/heavy.sh "$0" worker $n "${files[@]}" > "$OUT/results.$n" 2>&1 & done
wait
cat "$OUT"/results.? > "$OUT/results"
grep -v '^ok' "$OUT/results"
passed=$(grep -c -E '^(ok|BETTER)' "$OUT/results"); known=$(grep -c '^lost' "$OUT/results")
echo "$passed of ${#files[@]} passed, $known known as lost"
[ $((passed + known)) = ${#files[@]} ]        # (a worker that was stopped has said too little)
