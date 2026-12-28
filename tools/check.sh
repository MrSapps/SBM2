#!/bin/bash
# Is the game still the game, and does the bot still play it? What to run before a change is merged:
#   tools/check.sh          everything (a few minutes)
#   tools/check.sh quick    all but the bot's whole game: it plays up to the first boss's end
# ROM = the ROM (the asset files are made from it), BIN = where the programs are, OUT = where the results go.
# Heavy work goes through tools/heavy.sh, a few jobs at a time. Status 0 = all green.
cd "$(dirname "$0")/.." || exit 2
MODE=${1:-full}
export ROM=${ROM:-baserom.sfc} BIN=${BIN:-build/bin} OUT=${OUT:-build/scratch/check}
export HEAVY_TIMEOUT=${HEAVY_TIMEOUT:-1500}   # a hang fails the check and does not hold a slot
GAME=test/game/whole_game.txt
BOT_GAME=test/bot/whole_game.txt              # what the bot plays now
BOT_STARTS=1928                               # the frames before the bot takes over in it (the menus)
mkdir -p "$OUT"

say() { if [ "$1" = 0 ]; then echo "$2 OK   $3"; else echo "$2 FAIL $3"; return 1; fi; }

# The asset files: they make the same bytes again, and edits work.
check_assets() {
  local half pids=() ok=0
  for half in pictures sounds; do
    { "$BIN/assets" "$ROM" "$OUT/assets.$half" && tools/heavy.sh "$BIN/assets_test" "$OUT/assets.$half" $half; } \
      > "$OUT/assets.$half.log" 2>&1 & pids+=($!)
  done
  { "$BIN/assets" "$ROM" "$OUT/assets.grown" && "$BIN/assets_test" "$OUT/assets.grown" grow &&
    DATA=$OUT/assets.grown OUT=$OUT/grown tools/golden.sh check; } \
    > "$OUT/assets.grown.log" 2>&1 & pids+=($!)
  for half in "${pids[@]}"; do wait "$half" || ok=1; done
  say $ok assets "$(grep -h -m2 FAIL "$OUT"/assets.*.log)"
}

# The recorded runs, played from the asset files.
check_game() {
  DATA=$OUT/assets OUT=$OUT/golden tools/golden.sh check
}

# Every tune and effect sounds as it did.
check_sounds() {
  "$BIN/assets" "$ROM" "$OUT/assets.played" > "$OUT/assets.played.log" 2>&1 || { say 1 sounds "$(tail -1 "$OUT/assets.played.log")"; return 1; }
  tools/heavy.sh "$BIN/audio_test" "$OUT/assets.played" > "$OUT/sounds.txt" 2>&1
  cmp -s "$OUT/sounds.txt" test/sounds.txt
  say $? sounds "$(diff "$OUT/sounds.txt" test/sounds.txt | head -2 | tr '\n' ' ')"
}

# The bot, from the asset files too, presses the buttons it pressed when it recorded its game.
check_bot() {
  local frames=400000; [ "$MODE" = quick ] && frames=38000
  tools/heavy.sh "$BIN/bot" "$OUT/assets" --after $BOT_GAME --take $BOT_STARTS --expect $BOT_GAME --frames $frames \
    --until 60 --tail 20000 > "$OUT/bot.log" 2>&1
  say $? bot "$(grep -E 'DIFFERENT|DEATH|SAME|END' "$OUT/bot.log" | tail -2 | tr -s ' ' | tr '\n' ';')"
}

# The bot sees what it saw, in the whole recorded game. (Where not: compare the output of `bot --views` of two builds.)
check_views() {
  tools/heavy.sh "$BIN/bot" "$OUT/assets" --after $GAME --views 11 > "$OUT/views.txt" 2>&1
  [ "$(md5sum < "$OUT/views.txt")" = "$(cat test/views.md5)" ]
  say $? views ""
}

# The bot gets through the moments that beat it once. (Not the slow ones: tools/scenarios.sh all.)
check_scenarios() {
  DATA=$OUT/assets OUT=$OUT/scenarios tools/scenarios.sh > "$OUT/scenarios.log" 2>&1
  say $? scenarios "$(grep -E 'FAIL|passed' "$OUT/scenarios.log" | tail -3 | tr '\n' ';')"
}

check_planner() {
  "$BIN/bot_test" test/bot/worlds > "$OUT/planner.log" 2>&1
  say $? planner "$(tail -1 "$OUT/planner.log")"
}

"$BIN/assets" "$ROM" "$OUT/assets" > "$OUT/assets.log" 2>&1 || { say 1 assets "$(tail -1 "$OUT/assets.log")"; exit 1; }
pids=(); fail=0
for part in game assets sounds bot views planner scenarios; do check_$part & pids+=($!); done
for p in "${pids[@]}"; do wait "$p" || fail=1; done
[ $fail = 0 ] && echo "ALL GREEN ($MODE)" || echo "FAILED ($MODE)"
exit $fail
