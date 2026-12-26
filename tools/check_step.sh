#!/bin/bash
# The safety net of one restructuring step (docs/restructure-plan.md), with short output.
#   tools/check_step.sh quick [HOOK,HOOK...]   native == interpreter on R4, battle1-3, menus1-2, a battle with pauses + fuzz of the hooks
#   tools/check_step.sh full  [HOOK,HOOK...]   ... and a whole game (from the asset files too), R1, R3, and hybrid -c (every call shadowed) on R4, battles, menus, the whole game
# The interpreter's reference hashes are kept in build/scratch/ref, by run and by the dead-scratch mask
# (the hash skips it). BIN=DIR checks the programs in DIR (a copy, so that the next step can be built). Everything heavy goes through tools/heavy.sh. Exit status 0 = all green.
cd "$(dirname "$0")/.." || exit 2
MODE=${1:-quick}; HOOKS=${2:-}
ROM=${ROM:-baserom.sfc}
RUNDIR=${RUNDIR:-build}
# A whole game, 1-1 to the end of the credits, recorded by the bot on this port (agent_game_hooks): it stays in step.
GAME=bot/test/game/whole_game.inputs
# R1 and R3 are older recordings of the timed machine. They slip out of step around 2-7 and wander from there on:
# many frames, but no late stage.
R4=$RUNDIR/scen_agent_game_7t5p2s4u/run.inputs
R1=$RUNDIR/scen_agent_game_o3w9617t/run.inputs
R3=$RUNDIR/scen_agent_game_917nj722/run.inputs
SHORT=("$R4" bot/test/battle/battle{1,2,3}.txt bot/test/menus/menus{1,2}.txt bot/test/pause/battle_pause.txt)
RUNS=("${SHORT[@]}"); [ "$MODE" = full ] && RUNS+=("$GAME" "$R1" "$R3")
BIN=${BIN:-build/port}; OUT=${OUT:-build/scratch/check}; REF=${REFDIR:-build/scratch/ref}
mkdir -p "$OUT" "$REF"
# (a copied BIN brings the dead-scratch list it was built with, as BIN/dead_scratch.inc: the tree may have moved on)
DEAD=port/dead_scratch.inc; [ "$BIN" = build/port ] || DEAD=$BIN/dead_scratch.inc
[ -r "$DEAD" ] || { echo "check_step: no $DEAD" >&2; exit 2; }
MASK=$(cat <(echo "by program") "$DEAD" <(sed -n '/^uint64_t wram_hash/,/^}/p' port/sdl_main.cpp) | md5sum | cut -c1-8)
name() { basename "$(dirname "$1")"_"$(basename "$1")"; }
export HEAVY_TIMEOUT=${HEAVY_TIMEOUT:-1500}   # a hang fails the step instead of holding a slot
fail=0

check_native() {
  local run=$1 n; n=$(name "$run")
  local ref=$REF/$n.$MASK
  if [ ! -s "$ref" ]; then
    tools/heavy.sh $BIN/sbm2 "$ROM" --replay "$run" --check --interp > "$ref.part.$$" 2>/dev/null &&
      mv "$ref.part.$$" "$ref"
  fi
  SBM2_POISON=1 tools/heavy.sh $BIN/sbm2 "$ROM" --replay "$run" --check > "$OUT/$n" 2> "$OUT/$n.err"
  if cmp -s "$ref" "$OUT/$n"; then echo "native OK   $n ($(wc -l < "$ref") lines)"
  else echo "native FAIL $n: $(cmp "$ref" "$OUT/$n" 2>&1 | tail -1)"; return 1; fi
}
check_shadow() {
  local run=$1 n; n=$(name "$run")
  SBM2_POISON=1 tools/heavy.sh $BIN/hybrid "$ROM" "$run" -c > "$OUT/$n.shadow" 2>&1
  if grep -q '^OK' "$OUT/$n.shadow"; then echo "shadow OK   $n"
  else echo "shadow FAIL $n: $(grep -m2 -E '^hook|mismatch|differ' "$OUT/$n.shadow")"; return 1; fi
}
check_fuzz() {
  local run=$1 out
  out=$(tools/heavy.sh $BIN/hybrid "$ROM" "$run" --fuzz "$HOOKS" --seeds "${SEEDS:-3}" --calls "${CALLS:-100}" 2>&1 |
        grep -E '^hook |^FUZZ|no hook' | grep -v '^hook calls' | head -4)
  echo "fuzz $(name "$run"): $out"
  echo "$out" | grep -q '^FUZZ' && ! echo "$out" | grep -qE '^hook |no hook'
}

# The game from its asset files (docs/assets.md): they make the same bytes again, edits work, and a run is as from the ROM.
check_assets() {
  local run=$1 n dir=$OUT/assets; n=$(name "$run")
  $BIN/assets "$ROM" "$dir" > "$OUT/assets.log" 2>&1 || { echo "assets FAIL: $(tail -1 "$OUT/assets.log")"; return 1; }
  local half pids=() ok=1
  for half in pictures sounds; do
    { $BIN/assets "$ROM" "$dir.$half" && tools/heavy.sh $BIN/assets_test "$dir.$half" $half; } > "$OUT/assets_test.$half.log" 2>&1 & pids+=($!)
  done
  for half in "${pids[@]}"; do wait "$half" || ok=0; done
  [ $ok = 1 ] || { echo "assets FAIL: $(grep -h -m2 FAIL "$OUT"/assets_test.*.log)"; return 1; }
  SBM2_POISON=1 tools/heavy.sh $BIN/sbm2 "$dir" --replay "$run" --check > "$OUT/$n.assets" 2> "$OUT/$n.assets.err"
  tools/heavy.sh $BIN/sbm2 "$ROM" --replay "$run" --check 2>/dev/null | cmp -s - "$OUT/$n.assets" &&
    [ -s "$OUT/$n.assets" ] && echo "assets OK   $n ($(wc -l < "$OUT/$n.assets") lines without the ROM)" && return
  echo "assets FAIL $n: not as from the ROM"; return 1
}

# The same with tunes that have outgrown their place (port/game/moved_data.hpp).
check_moved() {
  local run=$1 n dir=$OUT/assets.moved; n=$(name "$run")
  { $BIN/assets "$ROM" "$dir" && $BIN/assets_test "$dir" move; } > "$OUT/assets_moved.log" 2>&1 || { echo "moved FAIL: $(tail -1 "$OUT/assets_moved.log")"; return 1; }
  SBM2_POISON=1 tools/heavy.sh $BIN/sbm2 "$dir" --replay "$run" --check > "$OUT/$n.moved" 2> "$OUT/$n.moved.err"
  tools/heavy.sh $BIN/sbm2 "$ROM" --replay "$run" --check 2>/dev/null | cmp -s - "$OUT/$n.moved" &&
    [ -s "$OUT/$n.moved" ] && echo "moved OK    $n ($(tail -1 "$OUT/assets_moved.log"))" && return
  echo "moved FAIL $n: not as from the ROM"; return 1
}

pids=()
for r in "${RUNS[@]}"; do check_native "$r" & pids+=($!); done
[ "$MODE" = full ] && for r in "${SHORT[@]}" "$GAME"; do check_shadow "$r" & pids+=($!); done
if [ "$MODE" = full ]; then check_assets "$GAME" & else check_assets bot/test/battle/battle1.txt & fi; pids+=($!)
check_moved bot/test/battle/battle1.txt & pids+=($!)
[ -n "$HOOKS" ] && for r in bot/test/battle/battle1.txt bot/test/menus/menus1.txt; do check_fuzz "$r" & pids+=($!); done
for p in "${pids[@]}"; do wait "$p" || fail=1; done
[ $fail = 0 ] && echo "ALL GREEN ($MODE)" || echo "FAILED ($MODE)"
exit $fail
