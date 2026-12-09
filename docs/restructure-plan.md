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
| `enemies` | `Enemy` over `Object`: walker core, damage, per-type AI (steps below) | steps 1-8 done: walker core, damage and tick, dispatch/notes/contact/update loop, carriers, sight, chase legs, chase core, exact walker adapters + the chaser types $85, $82, $88, $89, $93, $8C, $8A, $97 + the walker types $86, $8B, $87, $8E and the jump pads $A0/$E0 (step 12) + the lunger $92 and the charger $81 (step 13) + a blast's hit (C1:1E54) and the exit $80 (step 14) |
| `bosses` | boss objects and engines | in progress: the shared boss routines (records, hurt ticks, senses, contact), the sun (1-8), the 3-8 bouncer (`Bouncer` with its shots, seekers and eye; setup C:B33F), the 2-8 dropper, the 4-8 robot, the 5-8 final boss (`FinalBoss` with its arm, head, beam and balls; setup C:C63D spans frames like the sun's) and `BossEngine` (the spawners $AC-$AE, C:EA4F/EA76/EA9D; $AC starts the 3-8 bouncer, C:B33F) |
| `stage` | stage header, map decode, cell maps, block respawn/destroy, arena shrink | in progress: `stage.{hpp,cpp}` has `Map` (cell lookups), `Exit` (gold panels, gate), `Setup` (layer init, run-length decoders, cell lists) and `CellBitmaps` (object cell masks, with the C0:F117 merge). `BlockRespawn` (the random block respawn: tick, animation, pick, the object-near test) and `ArenaShrink` (gate and step). `BlockDestroy` (the dissolve tick, gone, the battle replace queue) and the respawn list builders (`BlockRespawn::build_list` / `clear_list`). Left: the C0:DCB4 batch over the destroy list (its M=8 decode quirk stays in game_c0b.inc) and the cell restore C0:DDF7. The C callers (the enemy routines, the tile scans) take the lookups as values: `Stage_TileUnder` / `Stage_CentreOf` |
| `items` | item cells, power-ups, gold panels, switches, exit gate, magnets | |
| `hud` | score/timer digits, hearts, stage banner | |
| `scenes` | title, menus, password, stage select, results (the CC bank) | in progress: `scenes.{hpp,cpp}` has `MenuCursor` (CC:15F5/1B5A), the battle character picker (CC:223A), the intro (CC:03F4-0C0B), the title (CC:0C0C-15F4), the stage select (CC:2399-26E8), starting the stage (CC:26E9-2721), the story screens (CC:356E, 36AA-37B4; the world 3-5 variants CC:35D8/362F/3675 stay interpreted: no replay reaches them), and CC:41D5-6489 (the continue screen, a battle without a winner, the battle results, the champion, the lottery, the stage preview change); the CC bank's sound calls (CC:814E-81DB) are `sound::send_*`/`Effect`. Not done: the ending (CC:37CB-41D4), no replay reaches it |
| `sound` | sound command queue and the SPC upload (C3:A303-A657) | done: `sound.{hpp,cpp}` |
| `video` | NMI body, OAM/VRAM/CGRAM uploads, scroll/HDMA tables, object drawing | |
| `frame` | the frame driver: `StageFrame`, `MainLoopFrame`, boot (`ResetBoot`), wait points | |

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

No bridges are left: `bridge.hpp` is gone (the ember object and a dissolving block's debris are
`items::flame_over_ember` and `Thrown::debris_of`, on `Object::spawn_from`). A module that has to call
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
(`bridge::run_enemy_ai` only for the rest): the generic walker C1:62D7, $85 (C1:8A8F,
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
Still through `bridge::run_enemy_ai`: $90 (C091), $91 (BA6B), $95 (B347),
$96 (CA78, interpreted), $98 (C473), $99 (96FA, interpreted), $9A/$9B (989E), $9C (9C66,
interpreted), $9D (A1ED, interpreted), $9E (A43F, interpreted), $9F (A8CE),
$A2 (A6F3), $A3 (AAC0), $A4/$A6 (6B90), $A5/$A7/$A8 (6D3C), $A9 (AB52), $AA/$AB (CC:EA01/EA28,
generated), $AC-$AE (CC:EA4F/EA76/EA9D: bosses.cpp `BossEngine`), $AF (B0E0), $B0 (B07D, interpreted),
$B1 (B1AE); $B3-$BF read past the table (no routine).
Step 4 (carriers): `Enemy::drop_carried` (C1:51BE), `copy_carried_tiles` (C1:525E), `drops_carried`;
the `carried_drop` bridge is gone. Dead scratch DEAD_ALLOC ($20, $7F-$81, $85-$87) and DEAD_DROP
($40-$42, $58).
