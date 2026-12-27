#!/bin/bash
# The referee of docs/pc-plan.md: replays the recorded runs and compares what each frame shows, sounds like and
# has decided (port/golden.hpp) with references that do not depend on how the program is built inside.
#   tools/golden.sh check  [RUN...]   compare with the references (all runs, or those whose name contains a RUN)
#   tools/golden.sh record [RUN...]   make the references (only with a build that is known to be right)
#   EDITED_SOUNDS=1 ...               what is sent to the sound chip may be something else
#   MEMORY=1 ...                      also the hash of all memory (as long as its layout is that of the references)
# DATA = the ROM or the folder of asset files; BIN = the directory of sbm2; REFDIR/golden holds the references.
# bot/test/golden.md5 has their checksums, so that references made elsewhere can be trusted.
cd "$(dirname "$0")/.." || exit 2
MODE=${1:-check}; shift
DATA=${DATA:-${ROM:-assets}}; BIN=${BIN:-build/port}
REF=${REFDIR:-build/scratch/ref}/golden; OUT=${OUT:-build/scratch/golden}; SUMS=bot/test/golden.md5
mkdir -p "$REF" "$OUT"
# name, file, and how often the picture is drawn (odd: what blinks every other frame must not hide)
RUNS=(
  "whole_game bot/test/game/whole_game.txt 13"
  "battle1 bot/test/battle/battle1.txt 7"
  "battle2 bot/test/battle/battle2.txt 7"
  "battle3 bot/test/battle/battle3.txt 7"
  "menus1 bot/test/menus/menus1.txt 3"
  "menus2 bot/test/menus/menus2.txt 3"
  "menus6 bot/test/menus/menus6.txt 3"
  "battle_pause bot/test/pause/battle_pause.txt 3"
)
export HEAVY_TIMEOUT=${HEAVY_TIMEOUT:-600} HEAVY_POLL=0.3   # (short jobs)

columns() { if [ -n "${EDITED_SOUNDS:-}" ]; then cut -d' ' -f1-3,5 "$1"; else cat "$1"; fi; }

one() {
  local name=$1 file=$2 every=$3 to
  [ "$MODE" = record ] && to=$REF/$name || to=$OUT/$name
  tools/heavy.sh "$BIN/sbm2" "$DATA" --replay "$file" --golden --every "$every" > "$to" 2> "$OUT/$name.err" ||
    { echo "golden FAIL $name: $(tail -1 "$OUT/$name.err")"; return 1; }
  [ "$MODE" = record ] && { echo "recorded    $name ($(wc -l < "$to") frames)"; return 0; }
  if [ -s "$REF/$name" ] && cmp -s <(columns "$REF/$name") <(columns "$to"); then echo "golden OK   $name ($(wc -l < "$to") frames)"; return 0; fi
  # the first frame that differs, and in what
  paste -d' ' "$REF/$name" "$to" | awk -v name="$name" '
    $2 != $7 { w = w " picture" } $3 != $8 { w = w " sound" } $4 != $9 { w = w " uploads" } $5 != $10 { w = w " state" }
    w { print "golden FAIL " name ": frame " $1 ":" w; found = 1; exit }
    END { if (!found) print "golden FAIL " name ": one run is longer, or there is no reference" }'
  return 1
}

memory() {
  local name=$1 file=$2 to
  [ "$MODE" = record ] && to=$REF/memory_$name || to=$OUT/memory_$name
  SBM2_POISON=1 tools/heavy.sh "$BIN/sbm2" "$DATA" --replay "$file" --check > "$to" 2> "$OUT/memory_$name.err" ||
    { echo "memory FAIL $name: $(tail -1 "$OUT/memory_$name.err")"; return 1; }
  if [ "$MODE" = record ]; then echo "recorded    memory of $name"; return 0; fi
  if [ -s "$REF/memory_$name" ] && cmp -s "$REF/memory_$name" "$to"; then echo "memory OK   $name"; return 0; fi
  echo "memory FAIL $name: $(cmp "$REF/memory_$name" "$to" 2>&1 | tail -1)"; return 1
}

pids=(); fail=0
for run in "${RUNS[@]}"; do
  read -r name file every <<< "$run"
  if [ $# -gt 0 ]; then
    wanted=0; for w in "$@"; do [[ $name == *$w* ]] && wanted=1; done
    [ $wanted = 1 ] || continue
  fi
  [ -n "${MEMORY:-}" ] && { memory "$name" "$file" & pids+=($!); }
  one "$name" "$file" "$every" & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p" || fail=1; done
if [ "$MODE" = record ] && [ $# = 0 ] && [ $fail = 0 ]; then (cd "$REF" && md5sum whole_game battle1 battle2 battle3 menus1 menus2 menus6 battle_pause) > "$SUMS"; fi
[ $fail = 0 ] && echo "ALL GREEN (golden $MODE)" || echo "FAILED (golden $MODE)"
exit $fail
