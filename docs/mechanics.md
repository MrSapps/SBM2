# Stage mechanics (normal game, worlds 1-5)

What the special tiles do, which code handles them, which state changes, and a recipe a bot can follow. Code is
named as `Class::method` or `function` with its file in `source/game/`. Enemies (including the moving platforms
0xDC, the track blocks 0xDD, the furnace 0xDF and the jump-pad objects 0xE0/0xA0) are in `docs/enemies.md`.

Claims marked **measured** were checked by running the game with a scripted input and a per-frame log of P1's cell,
every tile change and the code that wrote it. The rest comes from reading the code.

Notation: cell `(r,c)` = row r, column c. A cell is a number (field.hpp) used as an index into the maps:
`cells::tile(cell)` is TileMap (what is on the cell now), `cells::under(cell)` is CellItems (what lies under it),
`cells::picture(n)` and `cells::first_picture(n)` are the pictures of the cell now and as they were (TileGfxMap and
TileGfxMap2 in older notes). "type" = `tile & tile::TypeMask` (0x3F). `GameState::stage.number` = world << 4 |
(stage - 1) with world **1-based** (0x20 is stage 2-1, 0x52 is stage 5-3). Tile and enemy codes are written 0xC2.

## 0. General rules that explain most gimmicks

* **Solid** = bit 7 set (`tile::Solid`, 0x80-0xFF): 0xC2 soft block (`tile::SoftBlock`), 0xC3-0xCF hard, 0xD0 water
  (3-x), 0xD3 hole (`tile::Hole`), 0xE2 push block, 0xE7 furnace cell, 0xF5 hidden push block, magnets
  0xD2/0xD5/0xE0/0xE1, 0xCD track block. A blast stops on any solid cell, and also on types 0x04
  (`tile_type::Item`), 0x0B (`tile_type::Trap`) and 0x26 (`tile_type::Stairs`, tile 0x66); see
  `Bomb::flame_reaches` (bombs.cpp). Types 0x0F (`tile_type::FlamePasses`) and 0x09 (`tile_type::ExitOpen`) let
  flames through.
* **TileMap vs CellItems.** CellItems is the "floor underneath". When a blast ends (`Bomb::finish_blast`,
  `Bomb::restore_side` in bombs.cpp), every flamed cell gets **TileMap := CellItems** and its picture back from
  `cells::first_picture`, and then `items::flame_left_cell` (items.cpp) runs for that cell: it flips the light switch
  (`toggle_switch_panel`) and the gold panels (`toggle_gold_panels`). So "bombing" a tile turns it into whatever
  CellItems holds there: 0x6B -> 0x72, 0x68 -> 0x6F, 0x69 -> 0x70 **measured**. To predict the result of bombing a
  cell, read CellItems at that cell.
* **Per-tile player handler.** `Player::feel_floor` (player_floor.cpp) runs every frame for P1 and switches on the
  type of the cell it stands on. Only these types do anything:

  | type | tiles seen | code | effect |
  |---|---|---|---|
  | 0x09 | 0x49 | `OnStageFloor::enter_exit` | open exit gate: the stage ends once the exit is open and P1 is near the cell centre |
  | 0x0B, 0x23 | 0x4B, 0x63 | `OnStageFloor::spring_trap` | trap: P1 loses a heart or dies (section 3) |
  | 0x0C | 0x4C | `Player::stand_on_spring` (player_spring.cpp) | spring pad (section 5) |
  | 0x17-0x1A | (none in any normal stage) | `Player::be_pulled` | conveyor (section 7) |
  | 0x25 | 0x25, 0x65 | `stage_world::step_on_crumbling_floor` | crumbling floor (section 2) |

  Everything else (0x00, 0x0E, 0x36, 0x4D, 0x66, 0x68, 0x69, 0x6B, 0x74 ...) is plain walkable floor for P1.
* **Per-world code.** `stage_frame::update_player` also calls `stage_world::update` (stage_world.cpp), which
  switches on the world: world 1 `update_world1` (magnets), 2 `update_world2` (furnace, fuse, hidden push block),
  3 `update_world3` (belts), 4 `update_world4` (spawns a second 0xDC platform), 5 `update_world5` (crumbling floor,
  traps, light colours). Battle mode has its own floor code (`Player::feel_arena_floor`, player_arena.cpp); none of
  that runs in the normal game.

## 1. Push blocks 0xE2 and holes 0xD3 (worlds 2 and 5)

Rows of 0xE2/0xD3 that separate map areas are a Sokoban puzzle, not a switch.

* 0xE2 = **push block** (`tile_type::PushBlock`, solid). 0xD3 = **hole** (`tile::Hole`, solid, impassable for P1, and
  the blast stops on it). Neither changes on its own.
* **A blast that reaches an 0xE2 pushes it one cell in the blast's direction**: `Bomb::flame_reaches` calls
  `items::push_block` (items.cpp). The flame stops at the block. Not in battle mode.
* The push only happens if the target cell passes `push_target_free` (items.cpp): it is 0xD3, or it is empty
  (tile 0x00, so no bomb, item or block there), is not one of the cells in `FieldState::grow_places` (a soft block
  would grow back there, section 9b) and no live object (enemy or player) is on it. Otherwise nothing moves.
* While it moves, a block object (kind 0xE2, `Machine::update_push_block` in enemies_gadgets.cpp, started by
  `Machine::start_pushing`) stamps 0xC5 on both the source and the target cell, in TileMap and in CellItems. Once
  the block is in the target cell the source becomes 0x00. When the block has settled (`Machine::settle_block`) the
  target becomes **0x00 if it was a hole 0xD3** (the block fills it), or 0xE2 again if it was floor. One push =
  exactly one cell.
* Timing **measured** (5-3): the bomb at (14,4) exploded at f238. (13,4) 0xE2 and (12,4) 0xD3 both became 0xC5 at
  f239, the source became 0x00 at f261 and the filled hole became 0x00 at f396. So wait about 160 frames after the
  explosion before walking over it.

**Bot recipe.** For every 0xE2 next to a 0xD3, put a bomb on the cell on the **opposite** side of the block (bomb,
block and hole in a straight line, bomb adjacent to the block). Walk out of the blast and wait for both cells to
read 0x00. Plan with the map: pushing a block onto floor in the wrong direction can make a hole unfillable (there
are fewer 0xE2 than 0xD3 in 5-4). Examples: 5-3 (13,4) up into (12,4) **measured**; 5-2 row 7 `E2 D3 D3 E2`: push
(7,9) right and (7,12) left; 2-2 row 5: bomb at (5,17) pushes (5,18) right into (5,19), and the panel at (5,20)
becomes reachable; 2-2 row 11: bomb at (11,6) pushes (11,5) left into (11,4).

### Hidden push block 0xF5 and button 0x6B (world 2)

`goes_down` and `update_world2` (stage_world.cpp). At stage start `find_special_cells` (special_cells.cpp) lists the
single 0x6B cell in `FieldState::button` and the single 0xF5 in `FieldState::button_block`. Each frame, if the
picture at the 0x6B cell equals 0x1CC8 (the "pressed" art), the 0xF5 cell becomes 0xE2 (push block, picture 0x1C0E)
and bit 0 of `GameState::stage.switches_done` is set (once).

**Bot recipe.** Get a flame onto the 0x6B cell. Bombs can't be placed on 0x6B, so use a bomb on an adjacent cell.
When the flames clear, 0x6B becomes 0x72 and 0xF5 becomes 0xE2 **measured** (2-2: bomb at (9,23), 0x6B (10,23),
0xF5 (7,27) -> 0xE2 at f243). Then push it: in 2-2, bomb at (8,27) pushes (7,27) up into the hole (6,27), and the
gold panel at (5,27) becomes reachable.

## 2. Crumbling floor 0x25 -> 0x65 -> 0xD3 (world 5)

`update_world5` (stage_world.cpp) lists every 0x25 cell in `FieldState::crumbling` (`SpecialCell`: `state`, `cell`,
`picture`). `stage_world::step_on_crumbling_floor` sets bit 15 of the entry under P1. `update_crumbling_floor` acts on
an entry once P1 has **left** the cell (cell != P1's cell, tile type still 0x25):

* first time: the tile gets bit 6 (`tile::Occupied`; 0x25 -> 0x65, cracked) **measured**.
* second time: the tile becomes **0xD3, a hole** (solid, permanent). The entry is retired (bit 0).

**Bot recipe.** 0x25 and 0x65 are walkable, but a 0x65 cell turns into a wall as soon as you step off it. Treat
0x65 as a cell you can cross only once, and never route through a 0x25 twice if the second pass is needed later. A
crumbled hole can be refilled with a push block (section 1).

## 3. Traps 0x63 and 0x4B (world 5)

* Types 0x0B/0x23 share `OnStageFloor::spring_trap` (player_floor.cpp). Unless P1 is stunned (`player::status::Stunned`),
  it clears CellItems, starts a "break" animation on the cell (`blocks::DissolvingBlock::start_trap`, record type 4)
  and checks `survives_trap`. With a heart (`PlayerKit::hearts` != 0, values 0x80 and up are endless) P1 loses it and
  flashes (`player::flag::Flashing`, `flash_time` = 0xC0). With no heart, P1 **dies** (`Player::die`).
  **measured**: 5-3, P1 (no heart) walked onto 0x63 at (8,4) and `Player::die` ran on that frame. Lives went 3 -> 2. The tile
  showed 0x41 and then became 0x00, so a sprung trap is gone for good.
* 0x63 looks like floor. `update_traps` (stage_world.cpp; the list `FieldState::traps` is made by `list` on the first
  frame of the stage) makes a trap blink only while P1 is on one of the 4 neighbouring cells. **A blast clears a
  0x63** **measured**: 5-5, the bomb at (4,10) with fire 2 went off at f115; the flame wrote 0x01 on (4,10), (5,10)
  and (6,10), and the trap at (5,10) read 0x00 from then on (P1 walked over it at f223 with its heart kept). The
  mechanism: type 0x23 is not one that stops a flame, so the flame passes over it, writes `tile::Flame`, and when
  the blast ends the cell gets CellItems back, which is 0x00.
* 0x4B (type 0x0B) is the visible kind. A blast destroys it like a soft block (`items::flame_meets_item` turns it
  into a burning item, break kind 4, the flame stops there) and leaves floor.
* `survives_trap` does nothing while P1 flashes: after a heart is spent `flash_time` = 0xC0 counts down once a frame
  (`Object::flash`, object_motion.cpp), so for about 190 frames every further trap P1 walks onto is sprung (and
  becomes 0x00) for free.
* **measured** A death does **not** keep the trap sprung. 5-3, P1 put on the trap (8,2) with no heart: the tile went
  0x41 at once and 0x00 60 frames later, but after the death animation (about 300 frames) the whole map was cleared
  and the stage reloaded: row 8 all 0x63 again, 14 soft blocks again, lives 2 -> 1. The list of traps is rebuilt from
  the map at stage load.
* So a trap crossing only sticks with a heart (or during the flash after one). Hearts come from heart items only: no
  other item flashes P1.

### Items and hearts

Items hidden in soft blocks are listed in `FieldState::hidden` (`{cell, item}` pairs, 0xFFFF ends; bit 14 of the
item is set when the block breaks and `DissolvingBlock::show_hidden_item`, blocks.cpp, writes `tile::Item` (0x44)
and the item's picture from the `ItemPictures` table). Picking an item up (`Player::pick_up_item`, player_items.cpp)
switches on the picture of the cell (`item_picture::`). Kind 11 (picture 0x1640, `item_picture::Heart`) is the
**heart**: `PlayerKit::hearts` += 1. Kinds 0/2 raise `bombs`/`flames` (`ExtraBomb`, `LongerFlame`, at most 9), 3 sets
fire to full (`FullFlame`: `flames` = `range` = 9), 4 is speed (`Speed`: `speeds` += 1, at most 5), 1/5/9/10 **set**
`bomb_kind` = 4 (`PierceBomb`) / 1 (`RemoteBomb`) / 2 (`PowerBomb`) / 8 (`JellyBomb`): one bomb kind at a time, the
last picked up wins, 12/13/7/8 count up `block_pass`, `bomb_pass`, `gloves`, `kicks`, 14/15 add score. In the
stages: 5-2 hides a heart at (26,11) and 5-6 one at (13,4); 5-3 and 5-5 hide none (5-3 starts with 0 hearts, 5-5
with 1). 5-3 can still be cleared without crossing a trap (a bot run did it in 14230 frames); 5-5's corridors to the
holes at column 25 would need about 8 separate crossings on foot, but bombs clear the traps, so no heart is needed.

**Bot recipe.** Never step on 0x63 or 0x4B without a heart (treat them as solid). Bomb them: a blast clears both.
Walking on one with a heart (or during the flash after one) also clears it, but costs the heart; the planner only
does that when no bomb will. Chain traps that lie close together inside one flash. In 5-3 row 8 is a full line of
0x63; in 5-5 the corridors to the holes at column 25 hold 8 traps between block pushes.

## 4. Gold panels and the light switch

* Mode 0 (0x69, worlds 1-2): bombing a panel makes it 0x70 (from CellItems). The exit opens when every listed cell
  reads 0x70 (`stage::Exit::check_gold_panels`, stage.cpp; `GameState::exit.panels` bit 15 = all done, bit 0 = mode 1).
* Mode 1 (0x74/0x73, worlds 3-5): **every flame cleanup over a panel toggles it** (`toggle_gold_panels` in items.cpp,
  called from `items::flame_left_cell`): the entry's state bit 0 flips, picture 0x1246 <-> 0x1248. The exit opens when
  every entry has bit 0 set. Bombing the same panel twice undoes it. Two bombs whose flames both cover a panel toggle
  it twice. So which spots to bomb is a parity puzzle (XOR over the panels each spot's blast covers). In 4-2 every
  spot next to (26,12) also covers a finished panel, but (26,9) and (28,9) each reach only one.
* Light switch 0x64 (or 0x6E), world 5: `find_light_switch` (special_cells.cpp) lists it in
  `FieldState::light_switch` (the entry's `state` becomes 0xFFFF when there is none). Each flame cleanup over the switch
  cell flips bit 0 of its `state` (`toggle_switch_panel`, items.cpp). Stepping on it does nothing **measured**. It
  doesn't change the map. It changes the palette (`show_world5` in screen.cpp, `update_world5`), and the speed and AI
  of enemies 0x8A/0x97 (see `docs/enemies.md`).

## 5. Spring pads 0x4C (world 3)

0x4C (type 0x0C) is a spring. In 3-1, two 0x4C connect the outer ring to the walled centre, which holds the gold
panel and the 0x68.

* Stepping on the pad centre: `Player::stand_on_spring` (player_spring.cpp) locks P1 (`status` = 0x0801, `Stunned` and
  `OutOfReach`) for about 20 frames while the spring animation plays. Then it takes the direction **held when the lock
  ends** (`OnSpring::leave_spring`, via `Player::wanted_direction`; the run where Down was released before the launch
  bounced in place) and P1 flies along a ballistic arc (x speed 1.19 px/f, it ignores walls and water, steered in
  the air by `OnSpring::steer_in_air`), and lands on the cell it reaches (`Player::fly_off_spring`). `status` = 0x1801
  (`status::ThrownUp` added) during the flight.
* **measured** 3-1: pad (6,4), holding Right -> landed on the pad at (6,9) at f150 (5 cells, over 0xC5/0x68/0xC5).
  Still holding Right, it bounced again and landed at (6,14). With nothing held, P1 bounced straight up and came back
  down on the same pad.
* Landing on a pad launches again in the held direction.
* Distances (`leave_spring` picks the take-off from the held direction): Up (`kUpwards`) and Down (`kDownwards`) set
  the landing y to the start -/+ 0x30, so they land **exactly 3 cells** away if the direction is let go in the air
  (below). Left and Right fly at 1.19 px/f along an arc, also 3 cells when let go. Nothing held (`kOther`): a bounce
  in place. In 3-1 pad (9,6) Down lands on (9,9), inside the walled centre with the panel.
* **measured** 3-6: after a flight `status` reads 0x0809 for about 20 frames while P1 settles (on or next to the
  target pad), then 0x0801 on the pad or clear. A death is 0x0801 off a pad, so check bit 3 before calling a lock a
  death. Pads there are 3-5 cells apart vertically. (10,24) Up chained to (10,18), then (10,14), (10,10) and (10,6),
  which climbs from the start area (rows 24-27) to the upper area with the soft blocks and the gate. A jump from
  (5,24) Up drowned.
* **measured** 3-1, P1 just landed on pad (9,6): after a landing P1 is free (`status` = 0) for one frame, then the
  pad locks it (0x0801) for 19 frames and launches. Holding the direction **through the launch and letting go once
  airborne** (0x1801), every direction flies exactly 3 cells (~49 px): Down lands on (9,9) (the panel, inside the
  centre), Up on (9,3), Right on (12,6). **Keeping it held in the air carries P1 further** (the faster or slower
  drift of `steer_in_air`): Down held lands at (9,10), a wall, and P1 is pushed on to (9,12) (`Player::leave_solid_cell`,
  player_pushed_off.cpp); Right held reaches (13,6) and walks on. A landing in a wall slides P1 on in the flight
  direction to the next free cell or pad: Left from (9,6) landed in (6,6) 0xC5 and slid to the pad at (4,6) (the
  "5 cells" seen before).

**Bot recipe.** Walk onto the 0x4C, hold the direction you want to fly while the pad holds P1 (0x0801), and let go
once airborne (0x1801). P1 lands 3 cells away, or slides on past walls to the next cell it can stand on. Treat a pad
as an edge to that cell in each direction (the bot learns the real landing per pad and direction). Whether P1 can
leave a pad it landed on without being launched again (by releasing the pad) was not tested. Enemies near the
landing cell are dangerous: in the run with nothing held, P1 died to an enemy right after landing.

## 5b. Submarines 0xDA/0xDB (3-5)

The two 0x66 stairs on 3-5's top corridor, (10,4) and (20,4), each hold a purple submarine object (enemy kinds 0xDA
and 0xDB, `Machine::update_cart` in enemies_gadgets.cpp, `Routine::Cart`). Walking onto one boards it (P1 gets
`player::mode::Absent`, as on a world 4 platform) and it carries P1 along a fixed path through the 0xD0 water to
the island's stairs, (12,10) or (18,10), where P1 steps off **measured**. Holding Down on the island beside the
docked sub boards it again and it goes back: from (18,9), (18,12) at +30 frames, (23,11) at +90, (21,6) at +170. So
the island in the middle (gold panels at (13,7) and (17,7)) is reached only by sub.

P1 walks rows at y = r\*16+7 (map pixels, origin 0), not +8: off the sub at (18,9) P1 stood at y 152, and holding
Right moved it to 150 and then 151 as it walked. Steering that wants the cross axis within 1 px of +8 fights this
nudge; a tolerance of 2 px is needed.

## 6. Crystals 0x68 (world 3)

Bombing a 0x68 makes it 0x6F (CellItems). When every 0x68 of the stage is 0x6F, all 0x8F enemies (otherwise immune)
die (`stage::SwitchPanels::check_lit`, `finish_when_all_lit` and `strike_all` in switch_panels.cpp; details in
`docs/enemies.md`). Stepping on 0x68 does nothing **measured**. 0x66 (stairs) is walkable floor that stops blasts
**measured**.

## 7. Conveyors (types 0x17-0x1A)

The code exists (`Player::be_pulled` in player_floor.cpp, called from `Player::feel_floor`). Each call clears P1's
pull and sets it again: about 0.56 px/f (fraction 0x8FFF/65536), or about 2.3 px/f when bit 0 of `GameState::arena.belts`
is set. The direction follows the tile: type 0x17 right (`cell_item::BeltRight`), 0x18 left, 0x19 up, 0x1A down.
Bit 1 of `arena.belts` reverses it. In a stage `arena.belts` is only ever cleared (stage_reset.cpp), so there is no
fast or reversed mode. The bits are toggled only by the battle-mode lever tiles (`Thrown::pull_lever`,
battle_arena.cpp).

**No normal-game stage checked has a type 0x17-0x1A tile** (the start maps of 1-1, 1-2, 2-1..2-6, 3-1, 4-2, 4-3,
4-4, 5-2..5-6). What looks like conveyors in world 4 is the following:

* 0x4D = track (walkable), 0xCD = the cell the track block 0xDD sits on right now (solid). The block
  (`Machine::update_track_block`) shuttles along the track at 0.5 px/f, 32 frames per cell **measured** (4-2: tracks
  on columns 4 and 8, rows 6-10), and pushes P1 standing on the track ahead of it (`Machine::push_player`). Bot:
  treat 0xCD as solid and predict it moving one cell every ~32 frames.
* 0x36 cells sit at the two ends of lanes of solid cells (4-2: (9,12) and (9,16) around the solid lane (9,13)-(9,15);
  (8,17) and (4,17) under the exit (3,17)). The 0xDC platform (`Machine::update_shuttle`) runs along those lanes,
  and P1 can ride it (`docs/enemies.md`). The 0x36 cells are the boarding points that join otherwise unconnected
  areas: they are the "warp rooms" of 4-2. No code compares a tile with 0x36 (the lane is the run of solid cells,
  `Machine::pick_lane`). **measured** 4-2: standing on the 0x36 does nothing. Stepping toward the lane while the
  0xDC waits on the first lane cell boards it. P1 has `player::mode::Absent` while riding, and goes where the
  platform goes (back and forth) until it steps off onto the far 0x36 while the platform waits there. (12,9) to
  (16,9) and (17,8) to (17,4) took 100 frames each. `update_world4` (stage_world.cpp) spawns one more 0xDC
  (`add_shuttle`) when the picture of the 0x6A cell becomes 0x0B26 (after bombing 0x6A; the position per stage comes
  from the `StageWorldSecondShuttleCell` table).

## 8. Magnets (world 1, tiles 0xD2 0xD5 0xE0 0xE1)

`Magnet::find_all` (magnet.cpp) lists up to 4 magnets in `FieldState::magnets` (`MagnetRecord`: `cell`, `picture`,
`tile`, `facing`). The tile gives the facing: 0xD2 up (facing 0), 0xD5 right (2), 0xE0 down (4), 0xE1 left (6). Cell
steps of the scan: up, right, down, left.

* `Magnet::update`, every frame per magnet: walk up to 4 cells from the magnet in its facing direction. Stop at the
  first cell whose tile has bit 6 or 7 set (wall, soft block, item ...). If that cell is a bomb (`tile::BombTicking`,
  0x43) that is still ticking (fuse >= 3, not exploding, not already moving), the magnet **pulls it**
  (`Magnet::pull_bomb_at`): the bomb gets `bombs::state::Frozen` and a carrier object (kind 0xE9) slides it toward
  the magnet (`MovingBomb::update_pulled_bomb`, enemies_carried.cpp). An object standing on the scanned line with the
  right flags is caught the same way (`Magnet::catch_object`).
* A blast that reaches a magnet (`Magnet::hit_by_blast`, types 0x12/0x15/0x20/0x21) **rotates it 90 degrees
  clockwise** (`Magnet::turn_by_blast`: facing + 2) and rewrites its tile and picture. The flame stops there.

* **measured** (1-6): the pull starts within a few frames of placing. While held, the bomb's table entry keeps its
  **old cell**, and the carrier's tile 0x54 sits on the cell next to the magnet (in the scan's way). The fuse runs at
  about half speed (~4 frames a unit). When it is nearly out, the bomb lands (`MovingBomb::land_bomb`) on the cell
  next to the magnet. There `MovingBomb::reset_range` sets the range to 9 (**length 10**) if that cell is a power spot
  (the 0x14 pads beside every world-1 magnet), else P1's fire, and it goes off at once. A range-5 bomb pulled onto (7,9)
  flamed (7,2)..(7,9).
* P1 is **not** pulled by magnets: only bombs, and objects in the object list that can be caught. The drift seen next
  to magnets was a 0x8C pulling P1 (docs/enemies.md section 5).

**Bot recipe.** A bomb placed in a magnet's line of sight, within 4 cells with nothing solid in between, does not stay
where it was placed: it slides up to the magnet. Predict its blast from the cell next to the magnet, or avoid those
lines. To aim a magnet, bomb it (each hit turns it a quarter turn clockwise).

## 9. Other world 1 / world 2 tiles

* 0x14 (world 1) = **power spot**. `update_world1` lists them in `FieldState::special`. A bomb placed while P1 stands on
  one gets range 9, i.e. **length 10** (`Bomber::blast_range` in player.cpp, which also does this in stage number 6);
  so does a magnet-pulled bomb landing on one (section 8). Useful for reaching far targets.
* 0xD6 (type 0x16, `tile_type::Barrel`, 1-2) = **barrel**. A blast reaching it (`bombs::barrel_explodes`) clears it to
  0x00 and sets off 5 range-1 explosions: on the barrel cell and on the cells 2 away in each direction (skipped where
  the tile has bit 6 set). Keep 3+ cells away when a barrel is in a blast's path.
* 0x0E (world 2, `cell_item::Special`) = fuse line (drawn as a dotted line). Walkable, bombs can be placed on it, and a
  blast over it just sets `GameState::player.blast_on_special` (`bombs::light_special_cells`) **measured**.
  `update_world2` lists the 0xE7 furnace cells (`FieldState::special`) and the 0x0E cells (`FieldState::fuses`). When a
  bomb **explodes while its cell is an 0xE7 cell**, `start_machine` sets bit 0 of `GameState::stage.furnace`.
  64 frames later, and then every 640 frames, `light_fuses` gives every fuse cell TileMap = `tile::Flame` and
  CellItems = `cell_item::Fire` (sound `Effect::FuseLit`). `Bomb::update` explodes any bomb lying on a
  `cell_item::Fire` cell immediately. This was not observed. Getting a bomb into the furnace cell involves the 0xDF
  furnace object (see `docs/enemies.md`); it is not needed to clear 2-2, which only needs the gold panels (sections 1
  and 4).
* Soft blocks in world 2 reappear about 190 frames after being blown up (seen on cells patrolled by enemy 0x86)
  **measured**. The full rule is in section 9b.

## 9b. Soft blocks that grow back (blocks.cpp, namespace `regrowth`)

On stages for which the `BlocksGrowBack` table is non-zero (0x0B, 0x20-0x25, 0x50-0x55), the stage start
(`regrowth::list_blocks`) lists every 0xC2 cell with no item under it (CellItems 0) in `FieldState::grow_places`.
Each frame `regrowth::update`:

* World 2 (stage number & 0xF0 == 0x20, `grows_in_rushes`, a "rush"): every 0x140 frames (`kRushPause`) a rush starts:
  every listed cell in order that is empty and passes the object check below grows, one after the other.
* Otherwise (`grow_at_random`): the countdown `GameState::blocks.frames_to_next` runs down. Once it reaches 1 the
  routine adds a random step (`random.numbers[1] & 0x1E`) to the list position `blocks.place` (wrapping to 0 at the
  end) and looks at that cell. It grows only if its tile is 0 (a bomb, an item or a block there stops it) and no live
  object (the object list, cell `ObjectRecord::cell`) is on it or next to it (`can_grow_on`, `occupied`). Otherwise it
  tries again the next frame. So with the countdown out, an empty gap with P1 beside it grows back **the moment P1
  steps away** (5-1: P1 held (4,4) open, walked off, and it closed).
* A pick sets the countdown to a random entry of the `BlocksRegrowthDelay` table (64, 128, 192, 256 x3, 320 x2, 384
  x2, 448 x2, 640, 832, 1024, 1280 frames) and grows the block over 16 frames (4 steps of 4, `grow`, pictures from
  `BlocksGrowingBlockGfx`). The tile is 0xC2 from the first step (`FieldState::growing`).

The agent reads the list, the countdown and a block growing now into the world view's `regrow` line
(source/bot/capture.cpp), and puts covers whose walk crosses a gap after the countdown and away from it last.

## 10. Remote-control bombs (all worlds)

A bomb's `bombs::state::Held` bit (bit 0, copied from the owner's `bomb_kind` by `Bomber::place_bomb` in player.cpp)
stops its fuse (`Bomb::fuse_waits`). The bomb sits forever until the detonate button (button B, key Z) is pressed, and
each press sets off the **oldest** remote bomb of that player, one per press (`Player::detonate_button`,
`bombs::detonate_oldest`: it sets the fuse to 2 and `TicksAlways`) **measured** (2-2: P1 `bomb_kind` = 1, 4
unexploded bombs, `bombs_left` = 0, so the bomb button did nothing until B freed a slot). A bot that picked up the
remote must press B, about 20 frames apart per bomb, after retreating.

## 10b. Glove: lift and throw

* The glove item (`item_picture::Glove`, picture 0x1626, handler `Collector::collect` in player_items.cpp) adds 1 to
  `PlayerKit::gloves`.
* **Keeping it.** `stage::keep_kit` (player_start.cpp, called by `GameFlow::end_stage`) copies P1's kit to
  `GameState::player.kept_kit` when a stage is left, and `take_kit` gives it back at the next stage start once bit 15
  of `player.continues` is set. If the stage was left by a clear, everything stays except diseases, `flames_kept`,
  `serial`, `placed`, `press_count` and `disease_clock`. If P1 died, only `bombs` and `flames` stay (speed back to 1,
  so gloves, hearts and the remote are lost). The first time (bit 15 clear) passwords 5-9
  (`GameState::password.index` >= 5: the same worlds as 0-4) give speed 2, bombs 6, fire 5, the remote and the glove;
  passwords 0-4 give the plain start (speed 1, 1 bomb, fire 0).
* **5-8 needs one carried in.** Form 2 is hurt only by thrown bombs and the 5-8 arena has no soft blocks (so no
  items); nothing in form 1's death drops an item. 5-7 hides a glove at (13,10). A 5-8 start without a glove (made
  from a password 0-4 run that never picked one up, or after a death in 5-8) cannot be won.
* **No bomb on bit-6 tiles** (`Player::bomb_button` in player.cpp): when the tile under P1 (`ObjectRecord::tile`) has
  bit 6 set (`tile::Occupied`, 0x40-0x7F: bombs, stairs 0x66, panels 0x69, lit panels 0x70, 0x72 ...), the button
  places nothing (except the lift below). Seen live in 2-4: the bot waited on a lit panel to bomb from it and was
  sealed in.
* **Lift** (`Player::bomb_button` -> `Player::pick_up_bomb`): pressing the bomb button (an edge, `ctrl::BombHeld`) while
  standing on a bomb (tile under P1 has bit 6 and type `tile_type::Bomb`, 3) with `gloves` != 0 and `animation` != 8
  (not already lifting) lifts it, if it is P1's own and has at least 4 fuse ticks left. `status` becomes 3
  (`Stunned | CarriesBomb`), then 6 (`SpecialMove | CarriesBomb`) while the bomb is held overhead (about 14 frames).
* **Throw**: releasing the button while `status::SpecialMove` is set calls `Player::special_move`, which calls
  `thrown::Thrown::throw_from` (thrown.cpp). It creates a thrown-bomb object 16 px above P1, flying in the facing
  direction (`facing`; with none: down, up in stage x-6 and later) three cells unless a player or object is in the
  way. **measured** in 5-8: down from P1 y 176: y 160, 160, 172, 182, 191, 199, 206, 212, 217, 220, then it lands (~3
  cells). Left from x 128: x drops 4 px/frame for 12 frames while y arcs from -14 to -35 and back to -12. Then it is a
  normal bomb again (`Thrown::land`).
* A held bomb is thrown by itself when P1 dies (`Thrown::scatter_from`, random direction).
* **A thrown bomb hurts the enemy it lands on.** On landing (normal game, not battle) `Thrown::come_down` calls
  `Thrown::hits_enemy` (moving_bomb.cpp), which walks the object list for an object on the landing cell: objects with a
  gadget kind (bit 6, 0xC0 and up) are skipped (except 0xE9), and so is one with `Move::Hurt` already set. The bomb
  bounces on. Types `kind & 0x3F` below 0x1A (all normal enemies 0x82-0x98) or 0x24-0x28 get `Enemy::struck`: 0x90 and
  0x98 are stunned (`Enemy::stun`), any other enemy goes through `Enemy::take_hit`: `hit_points` & 0x7F == 0x7F is
  immune, else hit points - 1; at the last one `Enemy::start_dying` sets `AnimFlag::Dying`, `Flashing` (no contact)
  and `flash_time` = 0xFF. **measured** (1-1): two 0x94 hit at f376 and f565 went through `Enemy::die` at f570 and
  f752, ~190 frames later, harmless (flashing) meanwhile. No fuse wait: a throw is a ranged kill 3 cells ahead.
* Only a bomb object in flight (`status` bit 4) hurts bosses that call `Boss::sense_thrown_bombs`: 5-8 form 2 (box
  +-24, `BossFinalForm2ThrownBombBox`). Rolling bomb objects (kicked, `status` bit 5) are swallowed by it without
  hurting.

## 11. Stage notes

* **2-2** (0x21): three 0x69 panels at (5,20), (5,27), (10,3). (5,20): push (5,18) right (bomb at (5,17)). (5,27):
  bomb next to 0x6B (10,23), then push the new 0xE2 (7,27) up (bomb at (8,27)). (10,3): push (11,5) left (bomb at
  (11,6)), clear soft (11,3), bomb the panel from (11,3). Then the exit (4,16) opens.
* **4-2** (0x41): exit (3,17) is above a solid lane (4..7,17). Reach it through the 0x36/0xDC platform lanes (section
  7). The start area (columns 2-12) joins the rest only through the lane (9,12)-(9,16). The middle (columns 15-19) and
  right (21-28) areas are joined by row 8. The exit is reached by the lane (8,17)-(4,17).
* **5-2** (0x51): rows of `E2 D3` pairs (section 1), traps 0x4B row 12.
* **5-3** (0x52): push (13,4) up into (12,4) **measured**, then go up column 4: (10,4) is crumble (once). Row 8 is
  all 0x63 traps (section 3), and the exit (3,4) is beyond it.
* **5-4** (0x53): row 11 is all holes 0xD3; the only push block (10,14) must be pushed down (bomb at (9,14)) to fill
  (11,14) and reach the 0x74 panels on row 12.
