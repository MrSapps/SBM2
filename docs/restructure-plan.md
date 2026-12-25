# Restructuring the native game into modules (plan, 2026-12-07)

Where we are: the game runs natively (`build/port/sbm2`, `docs/native-plan.md`), but the code is
a port of the asm: 65816 registers in `g_cpu`, routines named by address, generated `G_`/`gen_`/
`L_` code, direct-page scratch everywhere. This plan turns it into readable C++ **module by
module**, each step provably behaviour-preserving.

## Module map

One module = one subsystem = `port/game/<name>.cpp` + `<name>.hpp`. Entry points the rest of the
game (or the bot) calls are plain functions in the header; everything else is file-local.

| module | what it owns | status |
|---|---|---|
| `items` | magnets, gold/switch panels, push blocks, barrels, item cells, exit gate | first (callee of bombs) |
| `bombs` | bomb objects (`$7F2000`), BombList, fuse/animation, explosion, flame lists, blast map, owner bookkeeping | second (reworked) |
| `player` | pad -> player object, movement, hit check, lives/hearts, bomb button (`BombButton`/`BombPlace`/`BombSetRange`) | |
| `enemies` | `Enemy` over `Object`: walker core, damage, per-type AI (steps below) | done (steps 1-18): walker core, damage and tick, dispatch/notes/contact/update loop, carriers, sight, chase legs, chase core, exact walker adapters + the chaser types $85, $82, $88, $89, $93, $8C, $8A, $97 + the walker types $86, $8B, $87, $8E and the jump pads $A0/$E0 (step 12) + the lunger $92 and the charger $81 (step 13) + a blast's hit (C1:1E54) and the exit $80 (step 14) + the mini-bosses (15-17) + the world 3 types, machines and moving bombs (step 18) |
| `bosses` | boss objects and engines | in progress: the shared boss routines (records, hurt ticks, senses, contact), the sun (1-8), the 3-8 bouncer (`Bouncer` with its shots, seekers and eye; setup C:B33F), the 2-8 dropper, the 4-8 robot, the 5-8 final boss (`FinalBoss` with its arm, head, beam and balls; setup C:C63D spans frames like the sun's) and `BossEngine` (the spawners $AC-$AE, C:EA4F/EA76/EA9D; $AC starts the 3-8 bouncer, C:B33F) |
| `stage` | stage header, map decode, cell maps, block respawn/destroy, arena shrink | in progress: `stage.{hpp,cpp}` has `Map` (cell lookups), `Exit` (gold panels, gate), `Setup` (layer init, run-length decoders, cell lists) and `CellBitmaps` (object cell masks, with the C0:F117 merge). `BlockRespawn` (the random block respawn: tick, animation, pick, the object-near test) and `ArenaShrink` (gate and step). `BlockDestroy` (the dissolve tick, gone, the battle replace queue) and the respawn list builders (`BlockRespawn::build_list` / `clear_list`). Left: the C0:DCB4 batch over the destroy list (its M=8 decode quirk stays in game_c0b.inc) and the cell restore C0:DDF7. The C callers (the enemy routines, the tile scans) take the lookups as values: `Stage_TileUnder` / `Stage_CentreOf` |
| `items` | item cells, power-ups, gold panels, switches, exit gate, magnets | |
| `hud` | score/timer digits, the counters, the battle panels, the pause text | done: `hud.{hpp,cpp}`: `Score`, `Counters`, `Clock`, `BattlePanels`, `PauseText` (C1:07F1, 08B8, 1356-1E53; the cells are written through `core::Vram::seek` / `write_word`). Dead scratch DEAD_HUD_SPLIT, DEAD_HUD_WORDS |
| `menu` | the widgets the CC bank's screens share: the pointers and counts beside the rows, the option rows' pictures, the continue screen's choice and countdown, the tile blocks and their lists, the menu pads | done for the drawers and the pads: `menu.{hpp,cpp}`: `PointerColumn` (CC:6B07, 6C2B), `CountColumn` (6CC2), `OptionPictures` (661F, 69C1, 79CB, 79FE, 7A31, 7982), `ChoiceColumn` (44EE), `draw_countdown` (43E2), `TileBlocks` (7A9E, 7B24, 7BC3 and the lists 7A64, 7AEA, 7B8B), `Pads` (75EB); `TaskPosition` (the fixed-point adds 7E75, 7E88, 7ED3); scenes.cpp has the pointer cursor step (6A8A) and the options task (1F52) |
| `scene_graphics` | what a scene loads while its screen is off | done: `scene_graphics.{hpp,cpp}`: `Loader` (CC:7C1A palettes, 7C4B banks with 7CC2 their copy, 7784 scroll, 7DED registers, 6105 nibbles, 613A rows); `core::Vram` gained the scene channel and the byte-step writes |
| `scene_tasks` | the scenes' task records and animated sprites | done: `scene_tasks.{hpp,cpp}`: `TaskList` (CC:7810, 780A insert, 78F0 find, 791F clear), `Animation` (72C0 start, 73ED draw a frame, 72EA draw pieces); scenes.cpp calls the classes. The graphics loaders are `scene_graphics`. Not done: the scheduler (CC:0054) |
| `scenes` | title, menus, password, stage select, results (the CC bank) | in progress: `scenes.{hpp,cpp}` has `MenuCursor` (CC:15F5/1B5A), the battle character picker (CC:223A), the intro (CC:03F4-0C0B), the title (CC:0C0C-15F4), the stage select (CC:2399-26E8), starting the stage (CC:26E9-2721), the story screens (CC:356E, 36AA-37B4; the world 3-5 variants CC:35D8/362F/3675 stay interpreted: no replay reaches them), and CC:41D5-6489 (the continue screen, a battle without a winner, the battle results, the champion, the lottery, the stage preview change); the CC bank's sound calls (CC:814E-81DB) are `sound::send_*`/`Effect`; the menu widgets are `menu.{hpp,cpp}` (see `menu` below). Not done: the ending (CC:37CB-41D4), no replay reaches it |
| `ending` | the ending (CC:37B5-41D4) | done: `ending.cpp`: the story picture, the turning wheel, the credits typed on a mode 7 plane, the sprite shower, the last and epilogue pictures, as scene tasks (hook rows `Ending*`, `BackdropScroll`); no replay reaches it, so only fuzz checks it |
| `sound` | sound command queue and the SPC upload (C3:A303-A657) | done: `sound.{hpp,cpp}` |
| `video` | NMI body, OAM/VRAM/CGRAM uploads, scroll/HDMA tables, object drawing | in progress as `core` (see "Core module plan"): `core.{hpp,cpp}` has `Vram` (the VRAM uploads) |
| `frame` | the frame driver: `StageFrame`, `MainLoopFrame`, boot (`ResetBoot`), wait points | part of `core` (`FrameLoop`, last in its order) |

Order: callees before callers (`items`, then `bombs`, then `player`, `hud`, `stage`), `scenes` last.

## Rules

The bar: module code reads like game logic, not like the asm it replaces. Reviewing
`bombs.cpp` against this bar (user review, 2026-12-07) found register-shaped helpers
(`call_magnet_blast(cell, type)`), raw hex, scratch variables written by number. The rules below
are the fix; every module is held to them.

1. **WRAM is the single game state.** The 128 KiB image stays in `Snes.wram`. Nothing else is
   game state: no statics or globals that live across a frame (the bot copies the machine every
   frame; an oracle copy must be a `memcpy`). Addresses come from `tools/sbm2/symbols.txt`
   (`tools/sbm2/gen_wram.py` -> `port/wram_names.hpp`).
2. **Entities are small classes over their WRAM record**, with methods named for what the game
   does: `Bomb`, `Flame`/`Blast`, `Magnet`, `Player`, later `Enemy`. A class holds only the
   address of its record; fields are accessor methods (`bomb.range()`), behaviour is methods
   (`bomb.explode()`, `magnet->deflect(flame)`). Lookups are static factories returning an optional
   (`if (auto m = Magnet::at(cell)) ...`). Lists (`BombList`, the magnet list) are iterable
   ranges, not index arithmetic.
3. **No bare hex in module code.** Tile types, state bits, directions, sound ids, object kinds
   are enums / constexprs with names (`Tile::BombLit` for `$43`, `Dir::Up`, `Sound::BombPlace`);
   ROM tables are read through named accessors (`rom::bomb_anim(set)`, not `$C5F4E7`). The numeric
   value is written once, next to its name, with the evidence (docs/mechanics.md, the asm).
4. **Convert callees before callers.** A module whose callers are not converted yet keeps an
   adapter (exact registers where an asm caller reads them, `IGN_*` otherwise). A module that calls
   something not converted yet goes through `port/game/bridge.hpp` only; each bridge there carries
   a `TODO(module)` naming the module that removes it, and the list of bridges only shrinks. So:
   items (magnets, panels, switches, push blocks, item cells) before bombs, bombs before player.
5. **Functions read like game logic**: `update()`, `explode()`, `blast_tick()`, `place()`, short
   comments on what the game does, the original address cited once at the top of the function. No
   `goto`, no register names, no `a`/`x`/`y` locals.
6. **Scratch is not state.** The original uses direct page words (`$4C`, `$6A`, `$7F`, `$40`...) as
   working registers. A module keeps such values in locals and does not write them. This is allowed
   once the "dead scratch" mask (below) lists the range as unread by any non-native code and
   documents why; until then a routine still writes what the checkers compare.
7. **Adapters**: a hook-table entry is a thin function that reads A/X/Y/`$6A` from the CPU, calls the
   module function, sets the exit registers and `Ret_RTL`. Exact registers (hook `ignore = 0`)
   only where a non-native caller reads them (`hybrid -X` lists those); a routine whose callers are
   all native is declared with the `IGN_*` flags it does not need, the callers named in a comment.
   Dormant hooks and old code are deleted in the same commit.
8. **Frame waits** stay continuation hooks (`CO_BEGIN`/`CO_CALL`); a module never blocks.

## Safety net

Every step must leave these identical (the second column is the reference):

* `build/port/sbm2 ROM --replay RUN --check` vs `--check --interp`: per-frame WRAM hash,
  on R4, R1, R3 (`build/scen_agent_game_*/run.inputs`) and `bot/test/battle/battle1-3.txt`;
* `build/port/hybrid ROM RUN -c` (every hooked call checked against the interpreter, registers
  included for exact hooks) on the same runs, for as long as hooks exist;
* `hybrid -T -V -X`: the twin with video memory, and the list of what is still interpreted
  (must not grow);
* the bot: `agent_game` scenario (0 deaths, same frame count).

Dead scratch mask: `sbm2 --check` (WRAM hash), `hybrid` (frame compare) and the per-hook shadow
compare skip the direct-page ranges listed in `port/game_dead.inc` (`port/dead_scratch.h`), each
with the module that stops writing it and the reason it is dead. Everything real stays compared
exactly: objects, maps, players, score, RNG, timers, VRAM / OAM / CGRAM. How a range gets in:

1. `SBM2_SCRATCHLOG=1 hybrid -c ...` lists, per hook, the low-RAM bytes it leaves different from
   the interpreter (and adopts the interpreter's value so the run continues in step).
2. The module's adapter calls `dead_scratch_poison(owner)` as it returns; with `SBM2_POISON=1` that
   fills the owner's ranges with $A5. If any later code read such a byte the replays would
   diverge from the interpreter -- so a range stays only while `sbm2 --check` / `hybrid -c` on
   R4, R1, R3 and battle1-3 (and a bot run) still match.

Fuzzing the adapters (unit tests of what each routine does). Replays only reach the situations the
bot happened to play (the eased stage, a thrower, a hurt rider never occur). `hybrid` can also force
extra calls of a hook at points of a replay:

    build/port/hybrid ROM RUN --fuzz NAME[,NAME...]|ALL [--seeds N] [--calls M]
                      [--fuzz-start FRAME] [--fuzz-every K] [--set ADDR=VAL[:w]]... [--fuzz-only S:C]

After frame `--fuzz-start` (3000), every K-th hook call (25) is followed by a forced call of the next
named hook: `[$6A]` is a random player or listed object, its record is filled with telling values
(zero, bit masks, map-range cells), scratch `$40-$5F` and A / X / Y / flags are random (M/X as the
hook row requires), and `--set` pokes WRAM (`--set 1A=1` forces the eased stage). The existing
shadow check then runs native and interpreter and compares registers, flags (minus the row's
`ignore`), WRAM (minus the dead mask), PPU and DMA registers; the forced call is undone, so the replay
itself is unchanged. N seeds x M calls are made; call C of seed S always draws the same inputs, so a
mismatch prints `hook NAME (ADDR): WRAM $7E8114: interpreter 2, native 3  fuzz seed 1 call 0` and
`--fuzz-only 1:0` repeats just that call. `make fuzz` (`tools/fuzz_modules.sh [SEEDS [CALLS [RUN..]]]`)
fuzzes every adapter of the `port/game` modules, plus the eased stage; every module step runs it with
the replays. A new adapter is added to the list in that script.

Steps are small: one routine group per commit, replays green before the next.

## How the bot links the library

`build/port/agentrun` (botrun.c + the C++ planner) must build against the *same* game objects as
`sbm2` and `hybrid` -- the modules in `port/game/` compiled once, not a copy. The Makefile keeps
one list `GAME_OBJ` (`hook.c game.c native.c port/game/*.cpp ...`); each target links it
(`$(CXX)` for anything with C++ modules). `AGENT_CORE_ID` (the oracle cache key) hashes
`port/game/*` too. Planner code reads the game through `wram.hpp` views and the module headers
(`bombs::at`, ...) rather than raw offsets, so the planner and the game agree on layouts.

## First modules (status)

Done in this shape: `magnet.{hpp,cpp}` (class `Magnet`: update, pull a bomb, catch an object,
turn when a flame reaches it), `items.{hpp,cpp}` (panels and switch, a flame meeting a bomb, an
item or a trap, the burn queue), `objects.{hpp,cpp}` (`Object`: allocate, clear, defaults; cell
helpers), `bombs.{hpp,cpp}` (`Bomb`, `FlameEntry`: update, explode, flame_reaches, blast_tick,
finish_blast, extend, barrel), `player.{hpp,cpp}` (`Player`: bomb button, hit check, die).
`sound.{hpp,cpp}` (`Queue`: push/pump of the command ring, `Upload`: the counter handshake that loads the SPC700; sound effect ids are `sound::Effect`, the ports `sound::Port`; the old `bridge::sound` is gone, callers use `sound::play`). Names for tile codes, tile types, floor codes and game-mode bits live in `tiles.hpp`;
ROM tables are read through `rom.hpp`.

Also done: `player_motion.cpp` (`Player::update_motion`, `save_motion`, `apply_input`), and
`thrown.{hpp,cpp}` (class `Thrown` over `Object`: a bomb thrown by a player, scattered by a dying
one, or slid away from a belt cell; the landing search; `Object::spawn_from` + `start_animation`
are the shared effect-slot spawner that C0:2F1B/2196/21B0/21DC do for asm callers still).
`Player::special_move`, `thrower_places`, `pick_up_bomb` replace C0:2CAF, 3055, 2F6E.

Also done: `sound.{hpp,cpp}` (C3:A303-A657, `sound::play`).

`bridge.hpp` holds the bridges that are left (the ember object and a dissolving block's debris are
module code by now: `items::flame_over_ember` and `Thrown::debris_of`, on `Object::spawn_from`). A module that has to call
unconverted game code adds the header again, with a `TODO(module)` per bridge. The enemies module
(c0a) can use `spawn_from` / `start_animation` instead of its copies of C0:2196-21DC.

`enemies.{hpp,cpp}` step 1 (walker core): `Enemy` (extends `Object`): neighbours, random direction,
start/continue/step/finish a move, keep to the lane, stop at the centre, the generic walker of the
plain types; `Object` gained stop_x/stop_y/clear_fractions/stop_at_cell_centre/near_cell_centre.
Still bridged: EnemyFlameCheck (C1:50A4) and EnemyCommonTick (C1:65D2), removed by step 2 (damage
and the tick). The adapters still leave the cell centre in $40-$45 (asm callers read it) and keep
`LastCellTested` ($46) as real state: C1:6466 reads it back when it frees the enemy's own list entry.

Step 2 (damage and the tick): flame_check, hurt, let_go, recover, start_dying, timer_done, die,
start_death_animation, end_dying, common_tick, with enum class Move/AnimFlag/FlameResult/TimerResult.
Step 3 (the loop): `Enemy::note_cells` (C1:64FE), `scan_harmless_types` (C1:5624), `on_cell`
(C1:558E), `touch_player` (C1:5518, uses `Player::die`), `awake_screen` + `dispatch` (C1:61E8) and
`enemy::update_objects` (C1:52C5). Still bridged (bridge.hpp): the per-type routines (entered with
the dispatch registers), the non-enemy update C1:5383, the animation step/wrap/timer, the rider
dismount C1:29E0/2A3F. Dead scratch added: DEAD_CONTACT ($22, $97-$99) and DEAD_DISPATCH ($7F-$81).
Step 5 (sight): `Enemy::look_along` (C1:9325/937D/93D2/942A) and `look_for_player` (C1:8AF9/8AEB) with
`Axis`, `Note`, `LineEnd`, `LineOfSight`, `Sighting`; the chase types are next.
Step 6 (chase legs): `aim_at_player` (C1:906D), `start_leg` (C1:8F58), `start_leg_horizontal` /
`start_leg_vertical` (C1:8FB3 / 9010); the detour and step routines (C1:8BA2-8EA9, 8843) are next.
Step 7 (chase core): `choose_detour_sides` (C1:8E05), `turn_to` (C1:8DCF / 8D99), `detour_turn`
(C1:8C18), `first_detour_move` (C1:8D29), `start_detour` (C1:8D0E), `detour_step` (C1:8BC1),
`detour` (C1:8BA2), `chase_leg` (C1:8EA9) and `chase_update` (C1:8843), with `DetourStep`,
`DetourTurn`, `ChaseLeg`, `ChaseTick`; the hand-written C1:8BC1-8E05 and C1:8843 are gone. The
adapters (Enemy_ChaseDetour / ChaseLeg / ChaseUpdate) take the cell centre from `stage::Map::centre`
(C and V of C0:EE1C's last add computed there, no `_core` call). Dead scratch DEAD_CHASE ($40-$47).
Dead scratch per word: DEAD_ENEMIES is the tolerance $52 and DEAD_ENEMY_CELL the cell word $5E;
an adapter poisons only the words its routine writes (C1:9A2E keeps both across C1:9BFB, which
writes neither: poisoning them there broke the whole-game replay at frame 85036).
Step 8 (exact walker adapters): the walker routines C1:6554, 6571, 6466, 63F6, 640A, 63BB, 6366,
6315, 77AD, 8074, 9BFB and 62D7 leave the original's A/X/Y/N/Z/C/V (no IGN flags; fuzzed). The
methods report what they did (`MoveStep`, `DirectionPick`/`Pick`, `Walk`, `Resume`, `Head`,
`GenericTick`) and the adapters replay the registers of each routine the original went through,
in order. `Enemy::dispatch` runs the routines in `Routine` natively and returns a `TypeRun`
(the rest came in step 18): the generic walker C1:62D7, $85 (C1:8A8F,
`update_xray_chaser`: `look_through_walls`, C1:8AEB) and $82 (C1:8B35, `update_hurt_chaser`:
`face_heading` C1:8F11, 1 px/f once over a hit). The hand-written Enemy85/Enemy82 are gone.
Dead scratch: DEAD_WALK ($40-$45, the cell centre / neighbour cell / look words a native type
routine does not write) and DEAD_SIGHT ($50, the direction a look noted), poisoned after a native
type routine of the update loop.
Step 9 (blasters, $93): `update_blaster` (C1:86EB / 87BB) with `attack` (C1:8777 / 8890),
`reset_ai` (892D), `start_attack` (8A09), `note_gfx_cell` (6631), `spawn_blast` (8962 with the
bomb set-up of 89CA and the four `bombs::Bomb::extend` sides), `wait_after_blast` (88D4) and
`face_heading` with `kChaseAnims` (8A48); `BlastKind`, `BlastSpawn`, `BlastWait`, `AttackTick`,
`BlasterTick`, Move::Attacking/Crouching/Blasted/Resting. $93: `update_quickening_chaser`
(C1:CAEF), `speed_up_after_hit` (CB92), `face_heading(..., Action::Keep)` (CB53). The attack
adapters replay the interpreted flash tick's carry (C0:A570 runs as a bridge between the tile
update and the rest: `AttackEntry::flash_carry`).
Step 10 (the puller $8C): `update_puller` (C1:844F, no longer generated: `native C1844F` in
gen_c1a_lists.txt) with `pull_tick` (84B0), `keep_pulling` (84F7), `look_to_pull` (8520),
`claim_player` (8559), `start_pulling` (85D5), `pull_player` (861F), `let_go_of_player` (867B),
`stop_pulling` (86A6) and `face_heading(kChaseAnims)` for 8573; `Pull`, `PullTick`, `PullerTick`,
Move::Pulling/LetGo. One puller at a time holds the player ($7E5D9A/5D9C); the pull sets the
player's pad direction (+$28) and holds the slide step of its axis (+$22 / +$32).
Step 11 (the switch chasers $8A / $97): `update_switch_chaser(SwitchParity)` (C1:B85A / B81B):
from the centre of its cell it notes the switch panel ($7E5AAC); a change runs `switch_ways`
(C1:B9D1 / B937: stop on the centre, start over at the chaser's or the walker's speed and
palette). On its parity it is an x-ray chaser (with C1:BD92 = `face_heading(kChaseAnims)`),
else the generic walker. DEAD_CHASE no longer covers $46 (LastCellTested is real state).
Step 12 (the walker types $86, $8B, $87, $8E): `update_dasher` (C1:664B) with `warming_up` (6698),
`dash_step` (66B1) and `pick_dash_direction` (6751); `update_lurker` (836E, was interpreted) with
`lurk_pose` (83B0) and `lurk_step` (83E0); `update_block_layer` (CD70) with `lay_block` (CDB2);
`update_block_passer` (CBE7) with `try_pass_on` (CD39), `pass_step` (CC2D) and
`pick_pass_direction` (CC87, which notes its cells at once: C1:64FE). Shared pieces: the wait of
C1:6466 (`count_down_wait`), the heading's tile and cell parts (`pick_heading` / `take_heading`),
a step with its own rest (`step_or_rest`, `walk_with`), and `Noted` / `Noting` at namespace scope.
`DashStep`, `DashPick`, `DasherTick`, `LurkPose`, `LurkerTick`, `BlockDrop`, `BlockLayerTick`,
`PassPick`, `PasserTick`; exact register adapters and fuzz profiles for each.
The jump pads ($A0/$A1 by the table; a Kind word of $E0 throws right, any other left): `update_jump_pad` (C1:A4FE) with `catch_player`
(C1:9661, also the exit's catch: both hand-written copies go), `land_player` (A585) and
`throw_player` (A603, with the launch sound $6D; `native C1A585 C1A602` / `C1A603 C1A6F2`, no longer
generated); `Catch`, `Throw`, `JumpPadTick`, rom::jump_pad_throw_*. The side is the whole Kind word
compared with $E0, as the original does.
Coverage (dispatches by Kind byte, native replays): R1 and R3 dispatch $82 $83 $86 $88 $8C $8D $92
$94 $A5 $A6 $AA $AB $C0 $DF $E2 $E3 $E9 $EF $F1 (R4 only $83 $88 $8C $94 $C0 $E9); so $86 is replayed,
$8B, $87, $8E and the jump pads are covered by fuzz only, and no type past $B2 ($B3-$BF, $F3-$FF) is
ever dispatched.
Step 13 (the lunger $92): `update_lunger` (C1:BDD9) with `lunge_tick` (BE1E: count 192 frames, then
lunge from a cell centre), `start_lunge` (BF59: the heading's animation and cell step, immune while it
lunges, the hit points kept in +$BB), `lunge_frame` (BEDF: the strike until the animation is over,
then the hit points, the walking animation and the struck cell's tile back) and `strike` (BE71: in
frames $3E-$54 a player 1-3 cells ahead gets a flame on its cell, once); `Strike`, `LungeStrike`,
`LungeFrame`, `Lunge`, `LungeTick`, `LungerTick`. Not busy with the lunge, it is the generic walker.
The hand-written Enemy92* go; exact register adapters and a fuzz profile. Replayed (R1, R3).
The charger $81: `update_charger` (C1:90D2: the generic walker whose moving steps are `watch_step`,
C1:9178, or once it saw the player `charge_step`, C1:9128) with `look_to_charge` (91D3: C1:8AF9's
look, `look_for_player(..., Note::Target)`, 6 cells by the stage's sight words) and `set_off_charge`
(929E / 9217: stopped, 1.5 px a frame noted in +$CC/+$CE or +$DC/+$DE, a 32-frame wait in +$CA, the
heading, `kChaseAnims` and the sign bit of State); Move::Charging / Rushing, `WatchStep`,
`ChargeStep`, `ChargerTick`. The hand-written Charge* / EnemyType1 go; fuzz only (no replay
dispatches $81).
Step 14 (a blast's hit, the exit $80): `struck` (C1:1E54, the enemy in [$82]; `native C11E54
C11F94`): a Shooter or Teleporter gets `stun` (1E6F: not a mount, not stunned, +$D0 low nibble
clear; animation 4, frozen, flashing without limit, +$BE bit 0), any other enemy `take_hit` (1EE2:
not immune, not a carrier busy carrying; `freeze_hurt` = C1:1F41, the part of `hurt` after the
carrier's let-go; the last hit point starts the dying); `Blow`. The hand-written EnemyStun /
EnemyHit go (one hook, EnemyStruck). The exit: `update_exit` (C1:947F: drift, flash, tile update,
then the work of 94F6) with `finish_opening` (9490), `hold_player` (94B1: the first player on tile
1 pressing up with the exit 8 px above is held on its cell's centre), `open` (9601: sounds $4B and
$71, `sound::Effect::ExitUnlocked` / `ExitOpened`, the count $7E5DD8, the gate object $8400's next
animation) and `release_hidden` (9518: a flame on the closed exit, not on x-7 / x-8, lets out the
first enemy hidden in the object list whose kind is not in C5:D554, `rom::exit_keeps_kind`, at its
home cell +$38); `ExitTick`, `ExitPush`, `ExitOpening`, `ExitRelease`. The exit leaves its scratch
($22, $40-$45, $4A-$4E, $97-$99) as the original does, in the update loop too
(`leave_exit_scratch`). Both hand-written copies of 947F-9601 (game_enemies_a.inc,
game_stage.inc) go. The shot $B2: `update_shot` (C1:BFD5 with BFDE / BFFD: the tick; a wall or
tile $43 ends it; else the objects on its cell from list position $0A: a Kind with bits 8-11 ends
it, a gadget is passed by, any other ends it (but a hidden Teleporter) and is struck when not hurt
and its type index is below $1A or $24-$28); `ShotTick`. It leaves $5C and $82-$84 as the original.
Step 15 (the callees of the mini-bosses $A4-$A8): `walk_in` (C1:6813, the walk in from the gate
$8400 while $7E5E48 is set: `start_walk_in`, the legs aside / across / up, `WalkIn`), `throw_tick`
(6E46: lift, aim along the heading with `aim_throw` (C5:C0B6, `rom::thrown_tile_table`),
`throw_carried`, `finish_throw`; `ThrowTick`, `ThrowAim`), `pick_up` (715A, the bomb in [$97]:
frozen, its cell restored, `Bomb::clear_blast_map` = C0:E303), `play_bombs` (71FA: per bomb of
the list, world 1 kicks it as a sliding $EF object, world 3 makes it a walking $B0, world 4 sets
its fuse to 1 with the player in reach; `BombsPlay`, `BombPlay`) and the hunt `hunt_step` (7755
and all under it to 833F: `decide_hunt`, `aim_hunt`, `pick_hunt_way`, `measure_runs`, `escape`,
`corner_check`, `flee`, `find_corridor` / `scan_corridor` / `walk_corridor` / `take_side_exit`,
`head`, `stand_still`, `way_ahead` (8098), `after_hunt_step` (80D0, the bomb countdown +$EC/$EA)
and `lay_bomb` (80F1-81BB: a bomb from `bombs::Bomb::allocate`, its flame sides extended); its
state is the stage's $7E5D9E-$7E5DCA). Hooks EnemyWalkIn, EnemyThrowTick, EnemyPickUp,
EnemyPlayBombs, EnemyHuntStep; `native C16813 C16B4C`, `C16E0E C16FFF`, `C17011 C171F9`,
`C171FA C17754`, `C17755 C1836D`. `lay_bomb` leaves $66, $68 and $A6-$A8 (not dead) as the
original. (Fuzz note: C0:E303 with flame-list cells past the map indexes BlastMap into bank $80,
where the interpreter mirrors WRAM and the native code does not; the profiles keep the cells in
the map, as the game does.)
Step 16 (the mini-bosses' frame helpers): `reset_hunt` (C1:6B4D), `linger` (6CDE: after $C0 frames
on one cell it marks the cell in BlastMap, $7E5E22-$7E5E26; `Linger`), `look_for_border` (6BF4
with the looks 6C5E-6CDD: tile $C6 6 px around stops it, resets the hunt and clears [$97]+$BA;
`BorderLook`, it leaves C0:BFE2's $4A-$4E) and `lift_contact` (6D96: the lifter's throw, or the
lift of the first fitting bomb on its cell; `BombContact`). Hooks EnemyResetHunt, EnemyLinger,
EnemyLookForBorder, EnemyLiftContact.
Step 17 (the mini-bosses $A4-$A8): `intro_tick` (C1:67FD: tile update, flash tick, walk in while
$7E5E48 is set; `IntroTick`), `update_mini_boss(MiniBoss)` (6B90 = `Routine::Lifter` for $A4/$A6,
6D3C = `Routine::Juggler` for $A5/$A7/$A8: intro, head, lift contact or bomb play, linger, border;
then busy / hurt / recovered (stop, `reset_hunt`) and the hunt or `wander` (6571/6466/63F6, the
non-moving half of `walk_with`); `MiniBossTick`, in `TypeRun`). The border look leaves all the
registers, so `mini_boss_regs` starts from it; `leave_mini_boss_scratch` serves both the hooks and
the native update loop (`poison_type_scratch` now takes the enemy). `play_bombs` writes [$97]
itself, as the original (the border look in the same frame clears [$97]+$BA). Hooks
EnemyIntroTick, EnemyLifter, EnemyJuggler; game_enemies_a.inc keeps no mini-boss code.
Step 18 (the types that report nothing; `bridge::run_enemy_ai` is gone): `Enemy::update_plain` runs
them, one hook row a type in game.c (EnemyXX, registers ignored: only the native dispatch enters
them), no rows for their inner routines. `enemies_hunters.cpp`: $91 `update_igniter`, $95
`update_bomb_eater`, $96 `update_extra_life`. `enemies_world3.cpp`: $90 `update_shooter`, $98
`update_teleporter`, the mounts they turn into (`update_mount`), $99 `update_rider`.
`enemies_gadgets.cpp`: $9A/$9B `update_cart`, $9C `update_shuttle`, $9D `update_track_block`, $9E
`update_lift_off`, $9F `update_furnace`, $A2 `update_push_block`, $A3 `update_spat_bomb`.
`enemies_carried.cpp`: $A9 `update_pulled_bomb` (the magnets), $AF `update_kicked_bomb`, $B0
`update_walking_bomb`, $B1 `update_thrown_bomb`. $AA-$AE start `BossEngine`. Dead scratch
DEAD_PLAIN_TYPES; $46 is real state for these types and compared. game_enemies_a.inc,
game_enemies_b.inc and game_c1b.inc are gone: `port/game_enemies.inc` only lists the adapters'
rows. (Their bridges are gone since.)
Step 4 (carriers): `Enemy::drop_carried` (C1:51BE), `copy_carried_tiles` (C1:525E), `drops_carried`;
the `carried_drop` bridge is gone. Dead scratch DEAD_ALLOC ($20, $7F-$81, $85-$87) and DEAD_DROP
($40-$42, $58).

## Core module plan (survey, 2026-12-09)

What is left of bank C0 lives in three files: `port/game_c0a.inc` (5.4k lines, hand-written C with
`C0A_Sub*` names), `port/game_c0b.inc` (7.7k lines: readable C in its first 1.9k lines, then 69
`L_C0xxxx` routines lifted instruction by instruction), and the generated `port/game_c0a_gen.inc`
(196 `G_` entries from `tools/sbm2/hookgen_c0a_entries.txt`, 8.8k lines). The survey grouped every
hook row of `HOOKS_C0A`, `HOOKS_C0B`, `HOOKS_C0B_OFF` and every generated entry (567 entry
addresses, continuation entries `name@addr` included) into the components below. Despite the
files' place in "the core", most of their code is gameplay that belongs to modules that already
exist; the I/O core proper is the first eight rows.

Columns: entry addresses (hand rows + generated entries), hand-written lines (function bodies,
first-winning row), generated lines, and how many of the entries each replay reaches
(`hybrid` hook call counts; m1/m2 = menus1/2, b1-b3 = battle1-3, R4/R3/R1 = the whole-game runs
`scen_agent_game_7t5p2s4u` / `o3w9617t` / `917nj722`). Counts are of hook dispatches: a routine
the C reaches by a direct call (not `CallLong`) shows as 0.

| component (class) | routines | hand | gen | replays reaching it (entries reached) | goes to |
|---|---|---|---|---|---|
| `Vram` (VRAM uploads) | C0:1514/150B, 154B, 207C, 211A, F2F5, F314, F354, F60E, F64D, F8B3 (11) | 209 | 29 | all 8 (8-10 of 11; C0:1514 alone is fuzz-only) | core.cpp, **done (slice 1)** |
| `Nmi` | 00:FD83 (IRQ/COP/BRK rti), 00:FD84 (NMI), C0:FE20 / FDEF (the stage / battle NMI bodies) (4) | 354 | 0 | all 8 | core |
| `FrameLoop` (boot, stage loops) | 00:FA00-FA44 (reset, RAM clears), C0:FA33-FD7C (the mode loops and StageFrame / StageFrameB with their jsl-list continuations), StageWaitA/B C0:FC95/FB11; C3:A5CE (SPC upload loop, see below) (72) | 1040 | 56 | all 8 (4-17 of 72) | core (`FrameLoop`, `Boot`) |
| `Fade` | C0:0BD6 fade-out (with 0BE5/0C04/0C2A continuations and the wait tops 0BDD/0BFC/0C22), C0:0C36 fade-up (8) | 84 | 0 | all 8 | core (`Screen`) |
| `Palette` | C0:1582 (CGRAM clear), C0:14F4 / 14DD (16-word colour row copies), C0:139E, and the generated palette loaders C0:0745, 07F7, 08A9, 0F5E, 0FB0, 101C-12BE, 131C, 13D8, 140D, 1446, 1498 (26) | 119 | 742 | all 8 (12-23 of 26) | core |
| `ScreenRegs` | C0:0940, 096C (window / colour math), 0E88 (C5:FD75 -> $7E3730), F02A (PPU registers from a table), F5D3 (scroll defaults) (5) | 58 | 65 | all 8 | core (`Screen`) |
| `Pad` | C0:167C / 16D3 / 172A (players 2-4 pad filter); with game.c's C0:1602, 1625, 1797, 1862 (3 here) | 5 | 0 | m1, b1-b3, R1 | core |
| `ObjectList` | C0:1D63, 1D7A, 1DCB, 1E1D, 1EB1, 2153, 2196, 21B0, 21DC, 2401, 2821, 2869, 28F6, 2BB9/2C03/2C59, 2F0A, 2F1B, gen 5182 (19) | 325 | 31 | all 8 | objects (`Object`, the lists) |
| `ObjectScript` | C0:2460, 1D91 (stage script), script ops 24FB, 2526, 2532, 2631, 2675, FD80 (`jml [$7F]`) (8) | 148 | 0 | all 8 | objects |
| `Match` (battle rules) | C0:02AB/0445/055A/05EA (player vs player), 0617 (blink), 0A27, 0A38, 0AC8, gen 0B05, 0B52, 0B8A (11) | 131 | 114 | all 8 | scenes / player (`Match`) |
| `StageSetup` | C0:F05B-F815 (decoders, header, cell lists: F05B, F1E0, F23B, F36F, F3C2, F3E4, F415, F428, F4A1, F50D, F52B, F601, F708, F7EE, F815), 9615, 963E, 96B9, 9712, 97A0, 9787, 1CEA, 1F79, 1FB5, 1EE8, 2007, 0D34, 0D55, 190D-1B9B, 01EE (34) | 1111 | 814 | all 8 | stage (`Setup`) |
| `Blocks` | C0:D843, DA42/DA60 (animated blocks), DB1D, DBA0, DCB4/DCDA (destroy), DD76, DD9B, DDF7, DE13, E076, E303-E3E7 (blast list clears), E42E/E432/E651 (21) | 1032 | 0 | all 8 (2-17) | stage (`BlockDestroy`) / bombs |
| `ObjectMotion` | C0:A228-BFA9: accel, reach target, freeze/thaw, update A474, timers A6FD, wish/spawn ACD4, stop/drop AF76-AFAF, B155/B1F8, the probes, scans, slides and snaps B252-BFA9; C0:5A59 (46) | 1971 | 0 | all 8 (3-35) | objects (`Object` motion) |
| `Walkers` | C0:C54B-D7F3: the chasing / pushed walkers (tick, near-player, blast escape CA11-CB8A, exits CBCC/CBF2, routes CD53, senses and rays D0E7-D403, targets CF7C-D04E, wander lists D441-D7F3) (68) | 3303 | 0 | m1, b1-b3, R1 | enemies |
| `BombHandling` | C0:2945, 2975, 2994, 29C0, 29FD, 2A7A, 2AB5, 2B25 | 240 | 0 | all 8 (entry 2945) | **done** (player.cpp, bombs.cpp, thrown.cpp) |
| `MovingBomb` (not in the survey) | C0:8974, 93F6, 84BB, 8537-895F, 8BDA-9354, 93A2, 980D, 9850; C1:0000, 04A0-053F, 0F81-107F, 1F95, 2F6C-3321, 3E11-3F06 | 330 | 3500 | all 8 | **done** (moving_bomb.cpp, player_items.cpp) |
| `StageTiles` | C0:362B, 3686, 36E6, 3748/3761, 3A89-3E8A (falling-block effects), 4337 (battle tile handler) and gen 426E-52E4 (springs, conveyors, levers), 5741, 6301-6533, 65F1, 6615 (53) | 355 | 1070 | all 8 (2-32) | items / stage |
| `Pushers` | C0:5A73-5F45 (cell-by-cell movers), 6616-68B6 (push) (18) | 453 | 22 | b1, b3, R3, R1 (1-14) | items |
| `Stage2` | C0:69D8 and gen C0:6A45-7DD6 (CurrentStage 2's players and objects) (68) | 35 | 2980 | m1, b2 | player / items |
| `ObjectKinds` | C0:7EAE-8007 (player pairs), 804C, 80EC-821B (player input), 8230, 8282, 8302, 83C2, 843E, 8974, 93F6, 986A, gen 8537-9C5B (item pick-ups: C0:98C2-9C5B restore the cell and play a sound) (84) | 590 | 2852 | all 8 | player / items / enemies |

Outside these files but part of the same core (game.c / game_objects.inc, already C): the sprite
builder `Oam` (C0:9C7B-A0B8 pieces, C0:209F DmaOamCh4, C0:20FA ClearOamBuffer, C0:28A7 SortObjList,
C0:A146 ObjScreenWrap), `Palette`'s C0:0F2C DmaPalette, `ScreenRegs`' C0:0000/0072/0104 and C0:159E,
`Pad`'s C0:1602/1625/1797/1862, `Random` C0:0CDF/0CAA. They join their component when it is converted.

### Conversion order (callees first)

1. **`Vram`** (done, slice 1): no callees, every replay, fixed register writes.
2. **`Palette`** (C0:14F4/14DD are the callees of 22 generated loaders; C0:1582, 0F2C DmaPalette).
3. **`ScreenRegs`** and **`Fade`** (`Screen`): PPU register tables, brightness; the fade-out waits
   for frames (continuation hooks, rule 8).
4. **`Pad`** (with game.c's readers): the frame loop and the players read it.
5. **`ObjectList`** + **`ObjectScript`** + **`Oam`**: callees of nearly every object routine; they
   merge into objects.cpp (`Object::spawn_from` already replaces copies of C0:2196-21DC).
6. **`Match`**, then the gameplay groups into their modules: `Blocks` and `StageSetup` (stage),
   `StageTiles` and `Pushers` (items), `BombHandling` (bombs), `ObjectMotion` (objects),
   `Walkers` (enemies), `ObjectKinds` and `Stage2` (player / items / enemies).
7. **`Nmi`**: after its callees (Vram, Palette's DmaPalette, Oam's DmaOamCh4, sound's queue pump,
   the scroll registers, the C1 NMI tasks C1:581C/5888/348D/1D94/1AAE/07F1 and CC:E2AF).
8. **`FrameLoop`** last: boot, the mode loops, StageFrame's jsl list.

### The way to the end (review of 2026-12-25)

One full check per batch; fuzz and a quick check per slice.

- **A. Retire.** Dead rows and helpers (`HOOKS_C0B_OFF`, rows shadowed by generated ones, `ObjSense*`,
  unused `L_*`/`gx_*`/`mn_*`). The enemies' `*_regs` adapters and the reports that only feed them, once
  `hybrid -X` shows no interpreted caller; then split `enemies.cpp` by family and `bosses.cpp` by boss.
- **B. Stage setup.** `stage_setup` (C0:F05B-F815, 1CEA-2007, DDF7), `stage_objects` (C1:2B33-2F2E, 2ABF),
  `stage_lists` (C1:2451-2675, 210C-21B8), `stage_start` (C1:3978-3C17, 56EC, 0319, 0399, 0E8D),
  `battle_setup` (C0:0D55, 190D-1B9B).
- **C. Stage frame leftovers.** `scroll`, the switch panels (C1:232C-2413), `tile_animation` (done), the stage intro (0CE6; done).
- **D. Boss engine.** Done.
- **E. Scenes.** Loaders, ending, task scheduler; take the register plumbing out of `scenes.cpp` and split it
  by screen; the generated CC code and `game_cc.inc` are done;
  what is left is `scenes.cpp` and `ending.cpp`. Extend the fuzz profiles first: the menu runs cover little.
- **F. NMI.** Done.
- **G. FrameLoop.** Done (`game_flow`, `scene_loop`). The SNES stack image and the wait's pc stay the only
  stored continuation (the twin compares them, the bot copies the machine with memcpy): no coroutines, no
  threads.

**2026-12-25: nothing of the game is generated or interpreted any more.** `game.c` is the hook table and
`game_dead.inc` the dead-scratch list; the other `port/game_*.inc` files are not compiled, and the build needs no
ROM. `hybrid -X` on battle1, menus1-6 and a whole stage run reports only the empty routine a frame wait goes
through (C1:00BD) and one branch after the title's wait (CC:0D15). What is left is form: `scenes.cpp` and `ending.cpp`
(E), the size of `enemies.cpp` and `bosses.cpp` (A).

Checker gaps to close on the way: the dead-scratch mask is one union for all hooks (mask by the hook's owner
instead), and `sbm2 --check` hashes WRAM only (VRAM, OAM and CGRAM: `hybrid -c`, `-T -V`).

Finished means: no `port/game_*.inc` and no generated game code; `game.c` is only the hook table; no
`CallLong`, `g_cpu` or `CO_*` in `port/game` outside hook adapters; `hybrid -X` reports nothing interpreted
outside wait loops; no `.cpp` over about 800 lines, no header over about 300; the full check, the fuzz runs
and the bot scenario pass.

### Keep the build quick and light

- Headers hold only what other files call. Helpers, constants and ROM tables with one user stay in
  that `.cpp` (ROM accessors in its own `namespace rom {}` block; `rom.hpp` has only the shared ones).
- Forward-declare a class a header only names (`namespace player { class Player; }`).
- Small functions and small files: a new part of a module gets its own `.cpp`.
- The Makefile tracks header dependencies, compiles each C file once for `hybrid` and `sbm2`, and uses
  `ccache` when it is installed.

### Done since the survey (2026-12-24)

| module | replaces |
|---|---|
| `palette.cpp` (`core::Palette`) | the `Palette` row |
| `screen.cpp` (`core::Screen`), `frame_wait.hpp` | `ScreenRegs`, `Fade` |
| `pads.cpp`, `random.cpp` | `Pad`, C0:0CAA |
| `match.cpp` | `Match`, C0:0D34, C1:363E |
| `sprites.cpp` | the sprite builder, C0:2821, C1:0F10, C1:4DBB |
| `object_list.cpp` | the lists: C0:1EB1, 1D91, 28F6, C1:540F, 0592, 05F7, 0652, 531D |
| `object_motion.cpp` | move, drift, flash, wrap, heading, the animation scripts (C0:224A, 22E2, 249D, A120, C1:4E82, 53D4) |
| `blocks.cpp` | the `Blocks` row, C1:0761, 03D2, 2200, C0:F428, F4A1 |
| `player.cpp`, `bombs.cpp`, `thrown.cpp` | the `BombHandling` row, C0:E303-E3E7, E42E / E432 / E651, 8BDA |
| `moving_bomb.cpp` | the `MovingBomb` row: a bomb that flies, rolls or rides a belt, an item that flies |
| `player_update.cpp` | a player's frame: C0:A474, A6FD, A7FA, A834, C1:5489 |
| `player_walls.cpp` | the part of the `ObjectMotion` row a player uses: walls, bombs, corners, kicks, pushed blocks (C0:A92A-BE75, BEFE-BFE1, C1:0143-0244) |
| `hud.cpp` | the `Hud` row |
| `player_items.cpp` | what a player hit by a bomb loses (C0:914A, 8F02 with its 12 handlers, 91BB, 9231, 980D), what it picks up (C0:986A, 98B0-9C78, 9787), what a disease does (C0:01EE, 3686, 362B) |
| `player_pushed_off.cpp` | a player on a cell that turns solid is thrown off (C0:8282, 838C-843E, 456D, C1:043F, 3322, 3D83, 3F07, 3F4F) |
| `object_kinds.cpp` | the dispatch by kind (C0:8230, C1:5383); a pushed block that slides (C0:94B4-95CA) is in `moving_bomb.cpp` |
| `field_items.cpp` | a dead player's things back on the field of a battle (C0:9712, 97A0, 9615, 963E, 96B9) |
| `stage_frame.cpp` | the player's part of a stage frame (C1:3CE7), the waits at the entrance (C1:3C7F, 3D54) |
| `scroll.cpp` | the camera: the stage origin follows player 1 (C1:368C, 36A3, 3733), the sub-pixel offset (3830), the drift of world 5 (37EF) |
| `scene.cpp` | what the scenes' tasks are written with (`scene::Task`), the fade tasks (CC:724F, 7290) |
| `scene_start.cpp` | the title, what follows a stage or a battle, into a demo / game / battle (CC:0157-03E0, 273E-28F5) |
| `story_map.cpp` | the map of the worlds, at the start and after each world (CC:2D5F-37C9) |
| `password_screen.cpp` | CC:165C-1D6D |
| `battle_menu.cpp`, `menu_input.cpp`, `battle_settings.hpp` | the menu before a battle (CC:1D6E-2398), the menus' cursors and values |
| `character_colours.cpp` | the players' colours in the scenes (CC:28FC-2D22) |
| `stage_intro.cpp` | a stage's introduction (C1:0CE6): its picture (0DE8, 0E6C), the slide (0D73), the palette (0EC8) |
| `hurry_up.cpp` | the clock's warning object: made at 0:38 (C1:0B76, 0BCC), its frame (0C3C) |
| `extra_objects.cpp` | the extra objects of a stage ($7EF000): listed (C1:0C73) and run (0CAF) |
| `lasting_throw.cpp` | a battle bomb thrown with the lasting bit keeps a fuse of $38 (C1:0734) |
| `next_stage.cpp` | the stage the game goes on to (C1:27B2) |
| `enemy_stun.cpp` | a stunned enemy (C1:29EF, 29E0) and its partner struck down (2A3F) |
| `switch_panels.cpp` | the switch panels' check (C1:232C, 239D), all lit (23ED), the enemies they strike (2413) |
| `tile_animation.cpp` | the animated background tiles: the records' count (C1:3367), the next picture made ready (340A), the list emptied (3547), the frame's step (334B) and the NMI's two copies (348D) |
| `stage_world.cpp` | what each world of the normal game does in a frame (C1:4281): colour cycles (42A5-4410), the furnace, its button and the fuses (4877-499B), the second shuttle (4A0F-4AD7), traps and crumbling floor (4B43-4D5E); setting up the magnets is in `magnet.cpp` |
| `player_floor.cpp` | what the floor of a stage does to the player: belts, traps, the exit (C1:4031-4278), a bomb on the belt ahead (C0:6376) |
| `player_spring.cpp` | a player on a spring (C0:46E3, 5A73 and what they call), the direction a player wants (C0:5F25, 5F45) |
| `battle_arena.cpp` | what each battle arena does in a frame (C0:36E6): the tunnels, the doors, the fire out of the floor, the belts and their levers, the colours; the power spots' glow (C1:1080) |
| `player_arena.cpp` | what the arenas do to a player and to bombs on the move (C0:4337, 5741 with all their handlers), the jump (C0:65F1); players tied to each other (C0:69D8-7DD6) are not done |
| `crowd.cpp` | arena 2: players that touch push each other (C0:69D8-7DD6, 7EAE-821B) |
| `computer_player.cpp` | the players the game plays itself (C0:C54B-D51F, C1:06D8, 7CA9-7F62) |
| `battle_frame.cpp` | the objects' part of a battle frame (C0:1E1D) |
| `menu.cpp` | the menu widgets: CC:6A8A (in scenes.cpp), 6B07, 6C2B, 6CC2, 661F, 69C1, 7982, 79CB, 79FE, 7A31, 44EE, 43E2, 1F52 (in scenes.cpp), 75EB, 7A64, 7AEA, 7B8B, 7A9E, 7B24, 7BC3; the dormant duplicates of CC:5032 and 5466 |
| `scene_graphics.cpp` | the loaders: CC:7C1A, 7C4B, 7CC2, 7784, 7DED, 6105, 613A |
| `ending.cpp` | the ending's tasks: CC:37B5 (backdrop scroll), 37CB-41BC; CC:3E41 (the text row wipe, now `Vram::clear_low_bytes`) |
| `scene_tasks.cpp` | the task records and animations: CC:7810, 780A, 78F0, 791F, 72C0, 73ED, 72EA; the dormant `sub_CC2550` hook in game_c1a.inc |
| `tile_runs`, `stage_setup` | C0:1EE8-2024, F05B-F2A0, F36F-F3E4, F5AF-F601, F672-F840, C1:0EEE: the tiles and maps of a stage or battle (the "cell bitmaps" lay the blocks' tiles on the floor cell) |
| `stage_objects`, `special_cells` | C1:2A93-2F2E, 2451-2675, 226F: a level's objects with their tiles and palettes (each loaded once), the exit gate, the lists of cells that are something special, and the blast map |
| `pause.cpp` | C1:0971, 09C3, 0A04-0B2C with its wait at 09A8 (`bot/test/pause/battle_pause.txt` plays it) |
| `boss_engine`, `boss_sprites`, `boss_heading` | CC:EAC4, EB31, E70A, E2AF, E3E1, E446, 2722; E49E, E4BE, DCA5; DED6, DF53 |
| `nmi.cpp` | 00:FD84, 00:FD83, C0:FE20, FDEF and what only they called: C0:209F (`sprites::upload`), C1:581C, 5888 (`Vram`); its callees are plain calls |
| `game_flow` | 00:FA00 - C0:FD7F, C1:0087, 00A2: reset, title, a stage's and a battle's start, frames and end; one hook entered at 16 places (`core::GameFlow`). `take_interrupts()` (frame_wait.hpp) marks where an interrupt that hit the logic or a load is taken |
| `scene_loop`, `scene_screen` | CC:003C-0156 (`scene_loop`), 7235, 7241, 7731, 779A, 77CF: a frame of the menus and cutscenes, with its tasks |
| `palette_fades`, `scene_random` | CC:E95E, E998, E7AF, E7D4, E88A, E90F; CC:5A92, 5A61 (the scenes use them too) |
| `stage_items` | C0:F50D, 1CEA, C1:210C-21B8: soft blocks a battle takes away, what the blocks hide |
| `stage_start.hpp` (`stage_reset`, `stage_window`, `stage_music`, `player_start`) | C1:56EC, C0:0D55, C1:3978, 3A13, 0319, 0399, 0E8D, 3C17, 3A7C-3B9B, 0245, C0:1B9B, 190D-1AF3, 1D63, 1D7A |
| dead code | the disabled and shadowed hooks, unused helpers, the generated entries at wait loops (about 5,200 lines) |

How a slice is made: hook rows only at entries called from outside the module (with `IGN_*` where no
caller reads the registers); what is internal becomes plain C++ calls and its rows go
(`tools/sbm2/retire.py ADDR...` removes them with the C they named). A routine that waits for a frame
is written with `frame_wait.hpp`. Then `tools/check_step.sh quick HOOKS`, and `full` before publishing.

A replay that hangs or differs only with `SBM2_POISON=1` means a dead range that is not dead for that
caller: give the adapter an owner of its own with only the bytes its routine wrote.

No bridge is left; `bridge.hpp` only sets the current object.

### Hard to convert exactly

* **Interrupt timing** (`Nmi`, `FrameLoop`, `Fade`). The NMI hook at 00:FD84 runs between any two
  instructions of the interrupted code (timed mode) and rebuilds the interrupt frame by hand
  (`sp -= 7`, pulls P/PC/PB like `rti`); it reads $4210 (RDNMI: the NMI flag, open-bus bits 4-6).
  The frame waits spin on NmiCount ($36): `C0A_FadeWaitTop` enters mid-loop at C0:0BDD/0BFC/0C22
  and jumps to pc+3, StageWaitA/B are the loops' prologues, and L_C0FBFA (StageFrame) has 23
  continuation entries, one per jsl of its list (NO_SHADOW rows). Each must stay a continuation
  hook; a plain `CallLong` across a frame is the bug hybrid reports.
* **M=8 BRK decode** (`Blocks`, C0:DCB4 BlocksDestroyTick): entered with M=8, `bit #$01` is two
  bytes, so the next two decode as `BRK #$D0`; its vector is the RTI at 00:FD83 (pushes below SP),
  then `ORA ($6B,X)` folds a byte read through a direct-page pointer into A. Exact conversion keeps
  both widths' paths and the stack bytes. Other routines are entered at either width (rows with
  `p_clear` 0: C0:0C36, 0A27, the Vram copies): a `stz` / `lda #` writes one byte or two.
* **Open bus**: the lifted `L_` routines read through direct-page pointers and DB (`dp_ptr`,
  `ReadLong8`), and the motion probes / walker rays read map cells off the map (a cell carried
  into the bank reads unmapped space). A native version must read through the bus
  (`ReadLong8`), not WRAM, wherever the pointer can leave RAM, and its fuzz profile must keep
  pointers in RAM (as `fuzz_profile` does for the scenes).
* **Duplicates**: 19 addresses have rows in both `HOOKS_C0A` and `HOOKS_C0B` (the first wins:
  C0:AF76/7F/97, C9A8, CD53, E318/E355/E394/E3D3/E3E7, F354, F415, FA48-FA78), and `HOOKS_C0B_OFF`
  holds 74 disabled alternates. Each component deletes all copies of its routines.
* **C3:A5CE** (the SPC upload's block loop with continuations at C3:A602/A624, in game_c0a.inc):
  sound.cpp's `Upload` already does this work; the rows go to the `sound` module (or are deleted)
  once a replay shows nothing enters it by its address.

### Slice 1: `core::Vram` (done)

`port/game/core.{hpp,cpp}`: `Vram::copy` / `copy_blanked` (C0:1514 / 150B, the copy asm callers
request in $6A / $6D-$6F / $40), `clear_all` (154B), `clear_layer3_map` (F354),
`upload_sprite_tiles` (211A), `upload_map_rows` (F60E), and the stage's uploads
`upload_object_tiles` (207C), `upload_stage_tiles` (F2F5), `upload_layer3_tiles` (F314),
`upload_stage_map` (F64D), `upload_status_bar` (F8B3). The stage's uploads still fill the request
words ($6A, $6D-$6F, $40) as the original does. Exact-register adapters `Core_Vram*` (hook names
`Vram*`), fuzz profile `Vram*` in hook.c, names in tools/fuzz_modules.sh. Deleted:
`C0A_Sub1514/150B/207C/211A/F354/F60E`, c0b's `DmaStageGfx`, `VramClear5800`,
`DmaSetupF64D/F314/F2F5/F8B3`, `L_C0F8B3`; C0:154B left the generated entries. C0:F815 (stage
setup: decode, then a copy through C0:150B) stays in game_c0b.inc until `StageSetup`.
