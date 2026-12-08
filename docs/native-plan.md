# From hybrid to a native game (plan, 2026-12-07)

Where we are: the C port runs the ROM in a 65816 interpreter and replaces
routines by native C hooks (`port/game*.c`, `port/game_*.inc`), each one
checked against the interpreter (`build/port/hybrid ROM RUN -c`). The bot
(`build/port/agentrun`, C++ planner in `planner/`) plays on the same machine
model and beats the game with 0 deaths. Goal: the whole game native, same
behaviour as the original frame for frame, then a structured C++ / SDL2
version that the bot still plays.

## Rules every hook follows

* Exact: a hook leaves A, X, Y, P, DB, D, the stack, WRAM, PPU and DMA
  registers exactly as the original (table `ignore` = 0). Callers in other
  work items rely on registers the original leaves; IGN_* broke integration
  twice (BoxHasP1 -> BossContactP1, C0:207C -> C1:0EEE).
* No hidden state across a frame. The bot's oracle copies the machine
  (`Snes`) every frame, so native code must never be suspended with state of
  its own (no C stack kept across a frame, no statics that live across
  frames). Everything lives in WRAM, the registers and the SNES stack, as in
  the original.
* No ROM data in C: tables are read from the ROM at run time.

## Frame waits: continuation hooks

A routine with an NMI wait inside (MainLoop CC:003C, StageLoop C0:FC95,
C1:0CE6, CC:7D41, CC:E3E1, C0:0BD6 ...), or one that calls something that
waits, is split where the original waits:

* the part before the wait is one hook; it ends by jumping to the wait loop
  (`JumpLong(loop)`), or for a `jsl` to a callee that may wait, by pushing the
  original return address and jumping to the callee
  (`Push8(bank); Push8(hi); Push8(lo); JumpLong(callee)`, just like the jsl);
* the code after the wait loop (its exit address) or after the jsl (the
  return address + 1 = next instruction) is another hook, a *continuation*.

The interpreter (or, natively, the frame driver) runs the wait loop itself,
the NMI (native hook) fires, the loop exits at its exit address, and the
dispatcher runs the continuation hook there. No native state survives the
frame: the place in the routine is the PC/return address on the SNES stack,
exactly like the original. This replaces the PT_* / CallLongR drivers
(StageFrame, StageFrameB, BossEngineTick), whose state sits in C statics.

## Native mode

Once every reachable address is a hook:

* `CallLong(addr)` looks the hook up and calls it directly (no interpreter).
* A wait loop address is "end of frame": run the NMI handler (native), draw
  the frame (ppu.c), feed the sound chip (spc.c), read the pad, continue at
  the loop's exit address.
* The main driver is a trampoline: `for (;;) hook_at(pc)();`.
* The hardware layer stays an emulation of the parts the game touches
  (PPU/DMA registers -> ppu.c, APU ports -> spc.c), like snesrev's ports.

Check: `hybrid ROM RUN -P prof` + `tools/sbm2/profile.py` must show only
wait loops (and nothing else) interpreted on R1, R3, R4 and the battle-mode
replays; then a `-X` strict mode (abort on any interpreted instruction that
is not a wait loop) makes it a test.

## C++ / SDL2, structured

With the game native and the per-frame twin check (machine A interpreted vs
machine B native, WRAM/PPU compared every logic frame) as the safety net,
the code can be restructured freely, piece by piece:

* modules by subsystem (player, bombs/blasts, enemies by type, bosses, stage
  setup/maps, items/panels, HUD, menus, sound commands, NMI/video);
* register passing (A/X/Y in `g_cpu`) turned into function arguments and
  return values inside a module once all its callers are native;
* named WRAM fields (typed accessors over the 128 KiB WRAM image, which stays
  the single source of game state so savestates/oracle copies stay a memcpy);
* SDL2 front-end (window, audio from spc.c, keyboard/gamepad) in C++;
* the bot (`agentrun`) links the same game library and plays it.

Every step is checked by the whole-game replays (R1/R3/R4 + battle) with
`hybrid -c`, and the bot must still clear the game (agent_game scenario).
