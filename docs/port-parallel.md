# Translating routines to C in parallel

The C port (`port/`) runs the ROM in a 65816 interpreter and replaces ROM
routines by native C ("hooks", `port/game.c`). Every hook is verified by
a twin run: `build/port/hybrid` plays a recorded pad log on two machines (A: pure
interpreter, B: interpreter + hooks) and, with `-c`, runs every hooked call a second time
in the interpreter on a copy and compares registers, flags, **all WRAM**, PPU and DMA
registers. `OK: N logic frames match` means no difference anywhere.

Work items write their routines in their own file `port/game_<tag>.inc` (already
included by `game.c` after the shared helpers, and pre-wired into the hook table through
the macro `HOOKS_<TAG>`), so several people can work at once without merge conflicts.

## The loop (per routine)

1. Pick an unhooked routine (profile below, or the list for your work item).
2. Read its asm: `/home/snake/dev/SBM2/src/bank_C?.asm` (read only, generated, not in git;
   names come from `tools/sbm2/symbols.txt`; labels `sub_XXXXXX` / `loc_XXXXXX`).
3. Write the C function in your `.inc`; add its table line to your `HOOKS_<TAG>` macro:
   `{ 0xC1xxxx, "Name", Name, FM | FX, 0, IGN_REGS },` (fields: address, name, function,
   `p_clear` = P bits that must be 0 on entry (FM: 16-bit A, FX: 16-bit index), `p_set`,
   `ignore` = outputs the check skips).
4. `make build/port/hybrid` (in your worktree), then
   `build/port/hybrid /home/snake/dev/SBM2/baserom.sfc RUN -n 15000 -c`.
   It prints `hook NAME (ADDR): what: interpreter X, native Y` at the first difference, or
   `OK: ...` and a table of call counts. **A routine with 0 calls is not verified.**
5. Before you finish, run the whole replays (below) with `-c`; they take 10-20 minutes each.

## Replays (pad logs of the bot playing, from power-on)

| name | path | logic frames | content |
|---|---|---|---|
| R1 | `/home/snake/dev/SBM2/build/scen_agent_game_o3w9617t/run.inputs` | 177,554 | the 0-death whole game (about 10 min with -c) |
| R2 | `/home/snake/dev/SBM2/build/scen_agent_game_a9mxkc96/run.inputs` | 279,256 | whole game with deaths |
| R3 | `/home/snake/dev/SBM2/build/scen_agent_game_917nj722/run.inputs` | 648,677 | long run incl. menus, game overs (about 20 min) |
| R4 | `/home/snake/dev/SBM2/build/scen_agent_game_7t5p2s4u/run.inputs` | 33,521 | short run |
| M1 | `bot/test/menus/menus1.txt` | 4,559 | battle menus: players (Select cycles the bomber), rules rows, stage select, with holds for the auto-repeat (bot/test/menus/gen.py) |
| M2 | `bot/test/menus/menus2.txt` | 3,027 | the password screen: digits held up/down, cursor left/right, a wrong code, then 1111 |
| M3 | `bot/test/menus/menus3.txt` | 2,550 | the intro left alone: both scenes, the banner zoom and its fade, then Start at the title |
| M4 | `bot/test/menus/menus4.txt` | 1,670 | Start pressed while the banner zooms (the skip path) |
| M5 | `bot/test/menus/menus5.txt` | 4,050 | Start while the title settles (restart), then idle: the demo starts |
| M6 | `bot/test/menus/menus6.txt` | 2,192 | the title's secret code (X every 8 frames), then the second menu row (continue) |

Also `/home/snake/dev/SBM2/build/scen_agent_*/run.inputs` (hundreds of single-stage runs) and
`port/input_hybrid.txt`. Use at most 2 hybrid processes at a time per work item
(`ulimit -v 12000000` first): the machine is shared.

## Finding what to translate

`build/port/hybrid ROM RUN -P prof.txt` (no -c; 2 min for R1) writes interpreted
instructions per PC. Rank routines with **the main repo's script** (it needs the generated
`src/`): `cd /home/snake/dev/SBM2 && python3 -I tools/sbm2/profile.py PROF 80`. Hooked
routines show `hooked` (with -c their shadow runs inflate them). Translate the hot
ones first, but a whole subsystem (a routine and its callees) is better than scattered
ones: callees you do not translate can be called with `CallLong(addr)` (interpreted, or
native if hooked).

## How to write a hook (what the twin check demands)

* All hooks run with D = 0 and e = 0. `table.p_clear = FM | FX` when the original needs
  16-bit A and index registers at entry; use `FX` alone if its first instruction is `sep #$20`.
* Memory helpers (hook.h/game.c): `ram8/ram16/ram8_set/ram16_set(addr)` for WRAM/DP
  (24-bit address, e.g. `0x7E5D8A`, DP `0x40`); `ind8/ind16/ind8_set/ind16_set(dp, y)` =
  `lda [dp],y` through the long pointer in the direct page (the pointer's bank byte is
  at dp+2; common: `[$6A]` = the current object, `obj_r(off)/obj_w(off, v)` for that one);
  `PeekLong8/16(addr)` ROM or RAM without side effects; `WriteLong8` and `ppu_w(reg, v)` for
  hardware registers (DB-relative like the originals).
* Calls to other routines: `CallLong(0xBBAAAA)` runs the original (hooks inside it still
  apply) with the **current** `g_cpu->a/x/y/p` as inputs: set the registers first, and read
  them back after. Tail jumps: `JumpLong(addr)`. End with `Ret_RTL()` (JSL callee) or
  `Ret_RTS()` (JSR callee) after setting the outputs.
* The check compares **everything the routine changes**: every direct-page scratch cell
  the asm writes (`sta.b $40` etc.) must be written by the C too, in a way that leaves
  the same final value, including the high byte of a 16-bit store.
* **Flags and registers.** Carry and overflow outlive the routine (nothing resets them for
  a long time), so C and V must be exact: use `load_cv()` / `adc16(a, b, carry)` /
  `sbc16(a, b, carry)` / `cmp16` / `cmp8` (they set the globals `fc`, `fv`) and
  `store_cv()` or `SetFlag(FC, fc); SetFlag(FV, fv)` at every exit. `bit #imm` only sets Z;
  `inc`/`dec`/`lda`/`and`/`ora`/`sta` leave C and V alone; `ldy/ldx #imm` set N/Z from the
  value (the *last* load before `rtl` often decides N/Z!). N/Z and A/X/Y usually die at
  once: when no caller uses them put `IGN_REGS` (= IGN_A|IGN_X|IGN_Y|IGN_NZ, defined in
  game.c) in the table; if a caller branches on them (carry results, A returns), compute them
  exactly. A 16-bit A has a hidden high byte: after `sep #$20` + 8-bit loads the old high
  byte stays. The frame-end A/B comparison also includes P (all flags) and Y, so a wrong
  persistent flag shows up as `A and B differ` some frames later: look at what the last
  flag-setting instruction on each exit path is.
* A routine reached mostly through a `jml` into its middle must be hooked at that address too.
* Unhooked branches: if the call table shows 0 calls for a path you wrote, you have not
  checked it. Force the situation in the machine (a temporary poke in `check_call` of
  `port/hook.c` that changes WRAM in both the live machine and its shadow right before the
  call) and say in your report that you did, or say it is unverified.
* Names: put the routine's name and one line of what it does in a comment above the C
  function (`/* C1:5110 EnemyHurt  ... */`). List new names for `tools/sbm2/symbols.txt`
  in a NEW file `docs/port-names-<tag>.txt` (one `C1:5110 Name ; comment` per line); do not
  edit symbols.txt (the lead merges).
* Never commit ROM-derived data (no tables copied out of the ROM into C, no asm). Read
  tables from the ROM at run time (`PeekLong16(0xC5D878 + x)`).

## What not to touch

`port/game.c` (the lead edits it), `port/hook.c`, `port/hybrid.c`, `tools/`, `planner/`,
`bot/`. Your files: `port/game_<tag>.inc`, `docs/port-names-<tag>.txt`. If a helper you need is
missing from game.c, define your own `static` copy in your .inc under a different name.

## Work items

* `enemies_a` (`game_enemies_a.inc`): enemy types $82, $85, $86, $87, $88, $89, $8A, $97
  (C1:8B35, 8A8F, 664B, CD70, 87BB, 86EB, B85A, B81B) with their helpers
  (Enemy86Move/PickDir, Enemy87DropBlock, Enemy89Attack, EnemySpawnBlast, EnemyResetAI,
  Enemy8ASwitchMode, ...), then the unnamed handlers of the type table at C1:623E
  (3 bytes per type): C1:947F, 90D2, 989E, A4FE, 6D3C, 6B90 ...
* `enemies_b` (`game_enemies_b.inc`): enemy types $8E, $90, $91, $92, $93, $95, $98
  (C1:CBE7, C091, BA6B, BDD9, CAEF, B347, C473) with their helpers (shots $B2, mounts,
  Enemy91Attack*, Enemy92*, Enemy95*, Enemy98PickCell, ...), the boss code
  (BossFlameSense CC:A266 etc.) and `sub_C151BE`, `sub_C1525E`.
* `menus` (`game_menus.inc`): bank CC: title, password, menus, ending, NMI helpers
  (CC:E4BE, CC:03E1, CC:7E88, CC:7E75, CC:7ED3, CC:72C0, CC:6xxx, CC:1xxx, CC:2xxx ...), the
  sound command queue (C3:A436 etc.; avoid the APU upload loop C3:A5CE).
* `objects` (`game_objects.inc`): bank C0: objects, sprite pieces (C0:9CBC, 9E15 with `mvn`,
  9EDA, 9C7B, A8D3, A98E), bombs and blasts (C0:C09E, C0Dxxx, C0Exxx), C0:249D, 159E,
  22E2, 209F, 2357, F085, F14E, 0000.
* `stage` (`game_stage.inc`): bank C1 outside the enemies: stage update (WorldStageUpdate
  C1:4281, C1:3CE7, 3F90, 348D, 3D8D, 1D94, 0B2C, 0971, 0652, 94F6, 4E82, 210C, 5489, 53D4,
  PlayerEnemyContact C1:5518, ...), panels, exit, items, player-vs-tile code.

## Reporting

Commit in your worktree (`git add port/game_<tag>.inc docs/port-names-<tag>.txt` and
commit; the message lists the routines and how each was verified). Your final message: the list
of routines (address, name), the replay results (`OK: N frames` per run, call counts of your
hooks; list hooks with 0 calls), anything unverified, and the hooks you skipped and why.

## Round 2 (2026-12-07): everything still interpreted

Lists in `docs/port-round2/<tag>.txt`: every routine still interpreted on R1 or R3
(address, name, interpreted instructions), hottest first. Tags and files:
`c0a` (C0:0000-9FFF and bank 00), `c0b` (C0:A000-FFFF), `c1a` (C1:0000-5FFF),
`c1b` (C1:6000-FFFF), `cc` (banks CC and C3). Each writes `port/game_<tag>.inc`
(macro `HOOKS_<TAG>`) and `docs/port-names-<tag>.txt`.
Skip: routines that wait for a frame inside (NMI wait loops: MainLoop, StageLoop,
BossEngineTick-like), and the APU upload loop C3:A5CE. List what you skipped and why.
Memory: the machine budget is 2 GB for everything; run builds and hybrid under
`ulimit -v 1500000`, one hybrid at a time, `nice -n 19`.

## Round 4 (2026-12-07): exact entry points, exact registers

`hybrid -P` now also records entry points (`E pc n` lines: where interpreted
jsl/jsr/jml or native CallLong/JumpLong landed and the interpreter ran), and
profile.py uses them as routine starts, so routines no longer hide inside a
hooked one's range (many are interior labels a hook reaches with CallLong).
Lists: `docs/port-round4/c0.txt` (banks 00/C0), `docs/port-round4/c1cc.txt`
(C1, CC, C3), `docs/port-round4/wait_or_fallback.txt` (wait loops, which
stay, and hooks that fell back to the interpreter because P did not match
their p_clear/p_set: make them accept that P too).
Replays: R1/R3/R4 as before plus the battle scripts
`bot/test/battle/battle{1,2,3}.txt` (give the .txt as hybrid's input, or
make a pad log once with `-W`).
Rules: every hook exact (ignore 0); frame waits as continuation hooks
(docs/native-plan.md); RAM: ulimit -v 1500000, one hybrid at a time.
