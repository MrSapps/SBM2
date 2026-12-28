#!/bin/bash
# The referee of docs/pc-plan.md: replays the recorded runs and compares what each frame shows, sounds like and
# has decided (source/app/golden.hpp) with references that do not depend on how the program is built inside.
#   tools/golden.sh check  [RUN...]   compare with the references (all runs, or those whose name contains a RUN)
#   tools/golden.sh record [RUN...]   make the references (only with a build that is known to be right)
# DATA = the folder of asset files; BIN = the directory of sbm2; REFDIR/golden holds the references.
# test/golden.md5 has their checksums, so that references made elsewhere can be trusted.
cd "$(dirname "$0")/.." || exit 2
MODE=${1:-check}; shift
DATA=${DATA:-assets}; BIN=${BIN:-build/bin}
REF=${REFDIR:-build/scratch/ref}/golden; OUT=${OUT:-build/scratch/golden}; SUMS=test/golden.md5
mkdir -p "$REF" "$OUT"
# name, file, and how often the picture is drawn (odd: what blinks every other frame must not hide)
RUNS=(
  "whole_game test/game/whole_game.txt 13"
  "battle1 test/battle/battle1.txt 7"
  "battle2 test/battle/battle2.txt 7"
  "battle3 test/battle/battle3.txt 7"
  "menus1 test/menus/menus1.txt 3"
  "menus2 test/menus/menus2.txt 3"
  "menus6 test/menus/menus6.txt 3"
  "battle_pause test/pause/battle_pause.txt 3"
  "continue test/menus/continue.txt 11"
  "teams test/battle/teams.txt 11"
  "champion test/battle/champion.txt 11"
)
for place in {1..12}; do RUNS+=("arena$place test/battle/arena$place.txt 11"); done
export HEAVY_TIMEOUT=${HEAVY_TIMEOUT:-600} HEAVY_POLL=0.3   # (short jobs)

# Two arenas are in no menu: for them, places 1 and 2 of the menu stand for arenas 4 and 3.
hidden_arenas() {
  mkdir -p "$OUT/hidden_arenas" && cp -r "$DATA/." "$OUT/hidden_arenas/" &&
    sed -i 's/^bytes,SceneStartArenas,0,1,/bytes,SceneStartArenas,4,3,/' "$OUT/hidden_arenas/tables/menu_arena_order.csv" &&
    grep -q ',4,3,2,' "$OUT/hidden_arenas/tables/menu_arena_order.csv"
}

one() {
  local name=$1 file=$2 every=$3 data=$DATA to
  [[ $name == arena11 || $name == arena12 ]] && data=$OUT/hidden_arenas
  [ "$MODE" = record ] && to=$REF/$name || to=$OUT/$name
  tools/heavy.sh "$BIN/sbm2" "$data" --replay "$file" --golden --every "$every" > "$to" 2> "$OUT/$name.err" ||
    { echo "golden FAIL $name: $(tail -1 "$OUT/$name.err")"; return 1; }
  [ "$MODE" = record ] && { echo "recorded    $name ($(wc -l < "$to") frames)"; return 0; }
  if [ -s "$REF/$name" ] && cmp -s "$REF/$name" "$to"; then echo "golden OK   $name ($(wc -l < "$to") frames)"; return 0; fi
  # the first frame that differs, and in what
  paste -d' ' "$REF/$name" "$to" | awk -v name="$name" '
    $2 != $6 { w = w " picture" } $3 != $7 { w = w " sound" } $4 != $8 { w = w " state" }
    w { print "golden FAIL " name ": frame " $1 ":" w; found = 1; exit }
    END { if (!found) print "golden FAIL " name ": one run is longer, or there is no reference" }'
  return 1
}

hidden_arenas || { echo "FAILED (golden $MODE): no folder with the hidden arenas"; exit 1; }
pids=(); fail=0
for run in "${RUNS[@]}"; do
  read -r name file every <<< "$run"
  if [ $# -gt 0 ]; then
    wanted=0; for w in "$@"; do [[ $name == *$w* ]] && wanted=1; done
    [ $wanted = 1 ] || continue
  fi
  one "$name" "$file" "$every" & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p" || fail=1; done
if [ "$MODE" = record ] && [ $# = 0 ] && [ $fail = 0 ]; then (cd "$REF" && md5sum "${RUNS[@]%% *}") > "$SUMS"; fi
[ $fail = 0 ] && echo "ALL GREEN (golden $MODE)" || echo "FAILED (golden $MODE)"
exit $fail
