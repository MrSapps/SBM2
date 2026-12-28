# Enemies (normal game, worlds 1-5)

How the enemies move, turn, attack and kill, written so that a bot can predict them. Code is named as
`Class::method` or `function` with its file in `source/game/`. Claims marked **measured** were checked by running
the game and logging a per-frame dump of the object records (idle runs and bot runs). The rest comes from reading
the code.

## 1. Where it runs

* `GameFlow::begin_stage_frame` (game_flow.cpp) calls `enemy::update_objects` (enemies.cpp) once per frame, after
  `stage_frame::update_player`. It walks the live-object list (`GameState::objects.list`, ended by 0xFFFF) from entry
  4 on (the players come first). An object is an enemy when `ObjectRecord::kind` has bit 7 set; other kinds go to
  `object_kinds::update_in_stage`. Enemies that are not dormant (`flags` bit 15 clear) get: `Enemy::dispatch`,
  then `Enemy::note_cells`, then `Object::restart_own_animation`, `Object::wrap` (the screen wrap) and
  `Object::animate_own` (the animation step and its `timer`).
* `Enemy::dispatch` runs **only while the screen is at full brightness**: `GameState::frame.brightness` & 0xF == 0xF
  (in world 5, >= 7; `Enemy::awake_screen`). Enemies freeze during fades.
* The per-type routine comes from the table `kRoutines` (enemies.cpp), indexed by `kind & 0x3F` (`Enemy::routine`).
  So 0xDF and 0x9F share an entry, and so do 0xE0 and 0xA0. `Enemy::run` switches on the `Routine` enum and builds the
  class of the family (enemy_types.hpp has the type codes as `EnemyType`).
* `Enemy::note_cells` writes the enemy's current cell (`cell`) to `GameState::objects.cells[i]` and its target cell
  (`target`) to `objects.targets[i]`. It writes 0 instead while the enemy is hidden (`flags` bit 6), and while a
  0x90/0x98 is a mount or away (`mount_state`, section 5). Other enemies read these to avoid each other
  (`Enemy::cell_taken`).
* `GameState::random.numbers[0]` is a fresh random word every frame (`core::Random::next_frame`, random.hpp). All the
  random enemy choices read it (or `numbers[1]`). Several enemies that decide on the same frame therefore see the
  same random value.

### What the asset files say of an enemy

`enemy::read_tables` (enemy_tables.cpp) reads the enemy tables once, when the asset files are loaded, into `enemy::Tables`; the
game stops with a message if something in them makes no sense. `Tables::stages` has what stands in each stage
(`enemy::Placed`: x, y, kind), `Tables::kinds` what the enemies of a kind have in common (`enemy::Traits`).
`stage::spawn_level_objects` (stage_objects.cpp) makes the objects from them:

| `Traits` | object field | meaning |
|---|---|---|
| `tile_set` | `tile_set` | the tile set the object loads |
| `burst_sound` | `burst_sound` | bit 7 = harmless (skipped by the contact test) |
| `palette` | `palette_id` | the palette it loads |
| `hit_points` | `hit_points`, `home_hit_points` | hit points (`& 0x7F` == 0x7F = immune) |
| `score_class` | `score_class` | its score and the animation it dies with (`Tables::deaths`) |
| `speed` | `speed`, `speed_fraction`, and the `home_` ones | pixels a frame |
| `animations` | `animations` | its lists of animations, by `action` |
| `bomber` | `kit`, `bomb_interval` | of a mini boss: what it has, and the frames between two bombs |

To change them, edit `tables/enemies.csv` and `tables/stage_objects_and_windows.csv` (assets.md).

Defaults: almost every type has speed 0.5 px/f and 1 or 2 hp. Exceptions: 0x8A/0x97 1.25, 0x86 2.5, 0x85 1.5, and
0xDC 0.406. 0x8F starts with hp 0xFF.

## 2. Record fields used by enemy AI

Enemies use the same `ObjectRecord` (object_record.hpp) as the player. Many fields share storage; the names below are
the ones the enemy code uses.

| field | meaning |
|---|---|
| `state` | bit 0 (`Object::RunsLeft`): x velocity is negative; bit 1 (`RunsUp`): y velocity is negative; 0x9000 = live; 0xA000 = live and off screen **measured** (1-6: a 0x83 below the screen read 0xAxxx and kept moving, 0x9xxx again once in view) |
| `flags` | bit 15 dormant/inactive (`kDormantFlag`); bit 6 hidden (no cell occupancy, no contact); bit 5 flashing (`kFlashing`: no contact, no flame damage) |
| `timer` | animation timer; `kAnimationOver` (0x0FFF) = animation finished (`Enemy::timer_done`) |
| `x`, `x_fraction` | x (integer.fraction16). Map coordinate = x + `GameState::scroll.stage_x` |
| `y`, `y_fraction` | y. Map coordinate = y + `scroll.stage_y` |
| `x_speed`, `x_speed_fraction`, `y_speed`, `y_speed_fraction` | x and y speed, magnitude in px/frame (16.16). `Object::move` adds or subtracts them |
| `hit_points` | hit points (byte); 0xFF = immune (`Enemy::take_hit` and `flame_check` test `& 0x7F` == 0x7F) |
| `speed`, `speed_fraction` | move speed, copied into the velocity each time a move starts (`Enemy::set_velocity`) |
| `step` | cell step of the current direction: up -0x80, down +0x80, left -2, right +2 (`step_towards`, enemy_fields.hpp) |
| `target` | target cell (the next cell centre it is heading for) |
| `wait` | wait counter (frames before it picks a new direction) |
| `animation_number` | animation index (direction animations are type-specific) |
| `heading` | direction bits (`enemy::Heading`): 8 up, 4 down, 2 left, 1 right (`< 4` = horizontal) |
| `kind` | type (`enemy::EnemyType`) |
| `cell` | current cell (`Object::update_tile`) |
| `tile` | tile under the enemy (1 = flame) |
| `move` | movement flags (`enemy::Move`): bit 15 `Moving`; bit 12 `Hurt` (frozen); bit 11 `Recovered` (resume after hurt) |
| `neighbour_cells`, `neighbour_tiles` | the four neighbour cells and their tiles (up, down, left, right), `Enemy::read_neighbours` |
| `chase` | chaser state (see 4.2), or a type-specific phase (`rider_state`, `lunge_state`, `stun_guard` ...) |
| `animation_flags` | `enemy::AnimFlag`: bit 0 `Hurt` (immune while the hurt animation plays), bit 1 `Dying`, bit 2 `Bursting`, bit 3 `Gone` |
| `attack_count`, `blast_countdown`, `warm_count`, `dashed_cells`, `lunge_count`, `walked_frames`, `away_frames`, `pull_frames`, `moves_counted`, `hits_taken`, `noted_switch` | type-specific timers and counts |

**Cell centre** (`stage::Map::centre`, stage.cpp):

* x = column * 16 - `scroll.stage_x` + 8
* y = row * 16 - `scroll.stage_y` + 7

Note the **+7** on y (`kCentreY`). A player standing still sits at +8, one pixel lower (this matters for the sight
test in 4.3).

## 3. Contact death

`Enemy::touch_player` (enemies.cpp) runs from `Player::update` (player_update.cpp), right after `Player::hit_check`.
It does nothing while P1 has `player::mode::Absent` (riding a platform or launched), `player::state::Offstage`,
`player::mode::Untouchable` or `player::flag::Flashing` (after a heart loss). `Enemy::on_cell` then looks for an
object in the object list for which `Enemy::hurts_on` is true, meeting all of these:

* `cell` == P1's `cell`. **Same cell, nothing else**: the cell that holds the enemy's x/y point is the cell that holds
  the player's point. There is no pixel-distance test. **measured** Placing P1 on a 0x94 killed it in the same frame.
* `kind` bit 7 set and bit 6 clear. Types 0xC0-0xFF (gadgets such as 0xDF, 0xDC, 0xDD, 0xE0, 0xE3) never kill.
* `kind & 0x7F` not in the list `EnemyNeverHurts` (`Enemy::never_hurts`: 0x30, 0x31, 0x16, 0x24-0x28).
* `flags & 0x60 == 0` (not flashing, not hidden), `flags` bit 15 clear (not dormant), `burst_sound` bit 7 clear
  (not harmless), `animation_flags` has no `Dying`.
* 0x90/0x98: not while `mount_state` has `mount::Turned` (a 0x90 turned into a mount). 0x99 (`EnemyType::Rider`): only
  while `rider_state` bit 8 is set (armed).

On a hit, P1 loses a heart (`PlayerKit::hearts`; 0x80 and up = endless) and flashes (`flash_time` = 0xC0 frames), or
dies (`Player::die`), or, if it rides a mount (`mount` bit 15), loses the mount (`Player::lose_mount`).

Because enemy x/y moves continuously, the cell changes at the half-way point between two centres. A moving enemy
therefore "occupies" the next cell as soon as it is 8 px from it.

Some attacks kill through the flame tile instead of contact: 0x91 and 0x92 write `tile::Flame` into P1's cell, 0x89
sets off a blast (`Blaster::spawn_blast`), and the 0x90 shot (0xB2) is a lethal object.

## 4. Movement

### 4.1 Generic walker (`Enemy::update_generic`, enemy_walk.cpp)

Used as-is by types 0x83 0x84 0x8D 0x8F 0x94 (`Routine::Generic`). Most other types run this same core, with
additions.

```
each frame:
  Enemy::flame_check      (tile under = 1 -> hurt, hp--)
  Enemy::common_tick      (Object::move with the velocity, flash, Object::update_tile)
  if moving (Move::Moving):                      Enemy::move_step = step_or_rest(kStandStill)
     keep_to_lane: snap the cross-axis coordinate to the cell centre
     if tile[target] is solid (bit 7) or 0x43 (bomb):
        stop: x,y := centre of `cell` (can jump up to ~8 px), velocity 0,
        wait = 0x20 (kStandStill), moving off
     elif `cell` == `target` and |x-cx|,|y-cy| < tol (tol = 2,3,4,5,6 for speed 0,1,2,3,4+, table CentreTolerances):
        next = target + step
        if next is not solid, not 0x43, and not any other enemy's current/target cell (Enemy::try_continue):
           target = next                         (keep going straight)
        else stop as above (wait = 0x20)
  else:                                          Enemy::wander
     Enemy::read_neighbours: refresh the neighbour tiles
     if wait > 1: wait--, wait                   (Enemy::count_down_wait)
     else dir = random.numbers[0] & 3   (0 up, 1 down, 2 left, 3 right; Enemy::try_pick_direction)
          if that neighbour is solid / 0x43 / another enemy's cell: retry next frame
          else target = neighbour, start moving at speed.speed_fraction (Enemy::start_move)
```

Rules for prediction:

* **Never turns at junctions.** It goes straight until the cell ahead is blocked, then stops at the centre of its
  cell.
* **Waits exactly 32 frames**, then picks a uniformly random direction each frame until one is free. That direction
  can be the reverse, and can be the blocked one again. **measured** 0x94 at 0.5 px/f: stop at frame 454, `wait` =
  0x20 counted down, moved again at 493.
* **Blocked by:** solid tiles (0x80+, including soft blocks 0xC2), bombs (tile 0x43), and the current or target
  cells of other enemies. Not blocked by flames or by the player.
* A bomb placed in its target cell while it is moving stops it at once, snapped back to the centre of its current
  cell.
* Speed 0.5 px/f means 32 frames per cell.

### 4.2 Shared chaser (`Enemy::chase_update`, enemy_chase.cpp)

Used by 0x82 (after a hit), 0x85 (after it sees P1), 0x89 and 0x88 (always), 0x93, 0x8A, 0x97 and 0x91 (after they
see P1). State lives in `chase`: bit 7 chase on (`kChases`, never cleared by the chaser itself), bit 6 initial stop
done (`kStepDone`), bit 5 leg planned (`kLegStarted`), bit 15 detour due (`kDetourDue`), bit 14 detour started
(`kDetouring`), low nibble = direction to P1 (the aim).

1. **Initial stop.** Finish the current step to the centre of `target`, then stop.
2. **Plan a leg.** `Enemy::aim_at_player` compares `x & 0x1F8` with P1's x and `y & 0x1F8` with P1's y (`kBand`). The
   nibble is 1 = P1 to the right, 2 = left, 4 = below, 8 = above, and it is copied to `aim_copy`. If the nibble is 0
   it uses 0xA (`kDefaultAim`). `Enemy::start_leg` runs along the axis with the larger |delta| (ties go horizontal),
   or the only axis that has a component. It starts without checking for walls.
3. **Leg step** (`Enemy::chase_leg`):
   * Target solid or 0x43: stop and start a detour.
   * At each cell centre: if the next cell is free (the generic test, including other enemies) **and** the nibble
     still equals `aim_copy`, continue straight. Otherwise stop and start a detour.
   * The net effect is that it runs straight at you until it reaches your 8-px row or column band, then re-plans on
     the other axis.
4. **Detour** (`Enemy::detour`, at most 3 cells, `detour_legs` = 3):
   * Preferences (`Enemy::choose_detour_sides`): reverse on the axis it was moving along; random
     (`random.numbers[0] & 1` or `numbers[1] & 1`) on the other axis.
   * First move (`first_detour_move`): perpendicular if free, else back along the axis.
   * At each centre (`turn_aside`): perpendicular preference first, then along the axis. These turn tests only check
     solid tiles and 0x43, not other enemies.
   * After 3 cells, or when both options are blocked, it goes back to step 2.

**measured** world 5 0x8A: charge, blocked charge, 3-cell detour and re-charge (frames 386-604) match exactly.

### 4.3 Sight tests

* `Enemy::look_for_player` (enemy_sight.cpp) checks the same row first: `(y & 0x1F8)` equal for enemy and P1. Failing
  that, it checks the same column: `(x & 0x1F8)` equal. It then steps up to `range` cells toward P1's cell
  (`Enemy::look_along`), stopping at solid or 0x43 tiles unless `through_walls`. On success it returns the heading
  and the cell step towards P1 (`Sight`). `Enemy::look_around` sets the stage's sight words
  (`GameState::enemies.sight_range`, `sight_flags`; bit 15, `kSightThroughWalls`, means it goes through walls) first.
* `Enemy::look_through_walls` uses range 8 and **ignores walls, soft blocks and bombs**.
* Quirk: an enemy's centre y is row*16+7, while P1 at rest is at +8, so the two are in different 8-px y bands.
  **The same-row test fails while both are centred.** It fires only while P1's y is between row*16+0 and +7
  (slightly up, or mid-move vertically). The column test works normally. **measured** world 5: P1 at y 0xB8 next to
  an enemy at 0xB7 was never seen.

## 5. Per type

"Generic" means section 4.1. Speeds are the defaults from the spawn records. The class of each type is in
`Enemy::run` (enemies.cpp).

| type | seen in | code | hp | speed | behaviour |
|---|---|---|---|---|---|
| 0x94 | 1-x | `Enemy::update_generic` | 1 | 0.5 | generic **measured** |
| 0x8C | 1-x | `Puller` (enemy_puller.cpp) | 1 | 0.5 | chaser (`chase_update`) that **pulls P1**. At a cell centre, if `look_around(4)` holds (P1 in the same 8 px row or column band, up to 4 cells, scan stopped by a tile with bit 7 or a bomb 0x43), it halts on its cell and sets P1's pull (`Puller::pull_player`: `x_pull`/`y_pull` held at fraction 0x8FFF, `pulled_to`) toward itself. The pull holds while it still sees P1, for up to 320 frames (`pull_frames` to 0x140); one 0x8C at a time (`GameState::enemies.pull_claim` / `pull_owner`). Walking beats it, but **a P1 standing still drifts into it** (~0.3-0.5 px/f) **measured** (1-3, P1 still at (7,18), pulled 7 px down into it at f866-888) |
| 0x8D | 2-x | generic | 1 | 0.5 | generic **measured** |
| 0x8F | 3-x | generic | 0xFF | 0.5 | generic walker, **immune**. Dies only all together, see below **measured** |
| 0x83/0x84 | | generic | | | generic |
| 0x81 | | `Charger` (enemy_charger.cpp) | | 0.5 | generic walker that, after a 32-frame wait, charges at 1.5 px/f at P1 seen in line within 6 cells |
| 0x82 | 2-x | `HurtChaser` (enemy_chasers.cpp) | 2 | 0.5 | generic. After a non-lethal hit it becomes a permanent chaser at **1.0 px/f** |
| 0x85 | 5-x | `XRayChaser` | 1 | 1.5 | generic until `look_through_walls` fires (checked every frame, through walls), then a permanent chaser **measured** |
| 0x86 | 2-x | `Dasher` (enemy_dasher.cpp) | 1 | 2.5 | does nothing for its first 64 frames (`warm_count`). Then walks **at most 4 cells** (`dashed_cells`), stops, rests **128 frames**. New direction: toward P1 if P1 is in sight (range 8, walls block), else random. Stops snap it back to the cell it just entered **measured** |
| 0x87 | 4-x | `BlockLayer` (enemy_block.cpp) | 1 | 0.5 | generic. On every 3rd move that starts after a wait (`moves_counted`), writes a **soft block 0xC2** into the floor cell it is leaving **measured** |
| 0x88 | 1-x | `Blaster` (enemy_blaster.cpp), `BlastKind::Plain` | 1 | 0.5 | like 0x89 with a shorter timer: always a chaser (`walk_then_chase` sets `chase` bits 6-7 on its first move), and when `attack_count` reaches **0x140 (320 frames)** it sets `Move::Attacking` and blows up where it stands through the same `Blaster::attack` |
| 0x89 | 4-x | `Blaster`, `BlastKind::Piercing` | 1 | 0.5 | always a chaser. Every **448 frames** (`attack_count` counts to 0x1C0) it stops, crouches (animation 0x12) and sets off a **blast centred on itself** (a bomb with fuse 1 owned by player 1, `Blaster::spawn_blast`): range 3 when stage number < 0x40, else 9 (full fire). The flames go through items (`bombs::state::Pierce`). It cannot be hurt during the attack, and aborts if it is standing on a tile 0x40-0x7F |
| 0x8B | 3-x | `Lurker` (enemy_dasher.cpp) | 1 | 0.5 | generic walker that rests where a move stopped: `wait` counts down from 0x500 (crouches, animation 0x16, for the last 0x20 frames). Sits at the only landing of 3-6's left side between moves **measured** |
| 0x8A | 5-x | `SwitchChaser`, `SwitchParity::Even` (enemy_chasers.cpp) | 2 | 1.25 / 0.5 | depends on the light switch (`FieldState::light_switch[0].state`). **Even: 1.25 px/f, x-ray chaser. Odd: 0.5 px/f wanderer.** 0xFFFF (no switch): 1.25 wanderer. The state is re-read at cell centres (`noted_switch` caches it; `SwitchChaser::switch_ways` restarts the walk) **measured** |
| 0x97 | 5-x | `SwitchChaser`, `SwitchParity::Odd` | 2 | 1.25 / 0.5 | mirror of 0x8A: odd = 1.25 x-ray chaser, even or none = 0.5 wanderer **measured** |
| 0x8E | | `BlockPasser` (enemy_block.cpp) | 1 | 0.5 | **passes through soft blocks** and every solid tile except 0xC5/0xC6; blocked by 0x43, flame 0x01 and other enemies. While stopped it heads for P1 straight away if P1 is in sight (range 8, walls block the sight), else generic wait and random direction |
| 0x90 | 3-x | `World3Enemy::update_shooter` (enemies_world3.cpp) | 1 | 0.5 | generic walker that **shoots**. Every 64 frames (`kReloadFrames`), at a centre, if P1 is within 10 cells in a straight line (walls block), it fires a type 0xB2 shot (`Shot`, 1.5 px/f horizontal, 2.0 vertical) that kills on contact and disappears on solid/0x43. hp 0xFF while firing. A blast hit turns it into a harmless **mount** (`mount_state` bit 15, `mount::Turned`) and spawns a 0x99 rider |
| 0x91 | 5-x | `Hunter::update_igniter` (enemies_hunters.cpp) | 2 | 0.5 | x-ray chaser. At a centre, if P1 is within 4 cells in line (walls block), it stops (hp 0xFF) and **writes a flame tile into P1's cell if P1 is in an adjacent cell** (`ignite_neighbour`). The chase resets after the attack (`end_igniting`) **measured** (chase) |
| 0x92 | 2-x | `Lunger` (enemy_lunger.cpp) | 1 | 0.5 | generic. Every **192 frames** (`lunge_count` to 0xC0), at the next centre, it lunges: 160-frame attack, hp 0xFF. On attack frames 62-84 (`strike`) it **flames P1's cell if P1 is 1-3 cells straight ahead, with no wall check**. **measured** attacks at frames 198, 551, 904, 1257 (353-frame cycle) |
| 0x93 | 4-x | `QuickeningChaser` (enemy_chasers.cpp) | 2 | 0.5 | generic + `look_through_walls` every frame, then a permanent chaser. After its 1st/2nd/3rd hit (`hits_taken`): 1.0 / 1.5 / 1.5 px/f |
| 0x95 | 4-x, 5-x | `Hunter::update_bomb_eater` | 1 | 0.5 | **bomb eater**. Walks onto bombs (its step test ignores 0x43: `step_over_bombs`). At centres it turns toward the nearest bomb within 5 cells in a straight line (solid tiles block the search, `smell`). On a bomb cell it **removes the bomb without an explosion** and gives it back to its owner (`Hunter::eat_bomb`, `Player::bomb_went_off`) **measured** |
| 0x96 | 3-x | `Hunter::update_extra_life` | | | wanders (generic); the player that touches it gets a life (`give_life`) |
| 0x98 | 3-x | `World3Enemy::update_teleporter` | 1 | 0.5 | generic + **teleport**. `walked_frames` counts frames; at 0x1C0 (448) it stops, hp 0xFF, plays a vanish animation, then is **hidden** (`mount_state` bit 14) for 192 frames (`away_frames` to 0xC0). It reappears on a random free cell (a random entry of `FieldState::empty_cells`, skipping cells with other enemies), then hp 1 **measured** |
| 0x9F/0xDF | 2-x | `Machine::update_furnace` (enemies_gadgets.cpp) | - | - | furnace, harmless and fixed. A bomb in the cell **below** it is turned into a 0xE3 object (`Machine::spit_out`) that slides 1 cell further down (1 px/f, 16 frames) and becomes a bomb there again (`update_spat_bomb`) |
| 0xDC | 4-x | `Machine::update_shuttle` | - | 0.406 | shuttle platform on a lane of solid cells. Waits 64 frames at each end. P1 can ride it (`player::mode::Absent` while riding: no contact) |
| 0xDD | 4-x | `Machine::update_track_block` | - | 0.5 | moving block on a 0x4D track. Stamps tile 0xCD (solid) at its cell and pushes P1 standing on the track ahead of it |
| 0xE0/0xA0 | 3-x | `JumpPad` (enemy_jump_pad.cpp) | - | - | jump pads: catch P1 on the pad centre, 36 frames (`kPadHold`), launch 8 cells right (0xE0) or left (0xA0) |

### Immunity and vulnerability

* 0x8F (world 3): hp 0xFF from its spawn record, so flames do nothing. At stage init, the cells holding tile 0x68
  are listed in `FieldState::switch_panels` (`find_special_cells`). Each entry is marked lit when its tile becomes 0x6F
  (a blast lights it, like the gold panel 0x69 -> 0x70; `stage::SwitchPanels::check_lit`). When every entry is lit,
  `SwitchPanels::strike_all` hurts **every 0x8F at once** (hit points set to 0, `Enemy::start_dying`). In stage 3-1
  there is a single 0x68 at row 6, column 7, inside the central walled block.
* 0x98, 0x90, 0x91, 0x92 and 0x89 have temporary hp 0xFF, or skip flame checks, during their attack or teleport
  phases. Flames only hurt outside those phases.
* After a non-lethal hit, any enemy freezes (velocity 0, animation 0x10, `Move::Hurt`; `Enemy::freeze_hurt`) and is
  immune (`AnimFlag::Hurt`) until the hurt animation ends, then resumes (`Enemy::timer_done` -> `Enemy::recover`,
  `Move::Recovered`, `Enemy::hurt_check`).

### Dormant enemies

An enemy with `flags` bit 15 set (0xCC00 / 0xAC00) is **dormant**:

* it has no update, no cell (`cell` = 0) and no contact;
* it sits inside a soft block.

**measured** In 4-1, a 0x87 woke when a flame reached the soft block at its cell. Its `flags` became 0x0C20
(flashing: no contact, no flame damage) for 128 frames, then 0x0C00. The code that wakes them is
`blocks::DissolvingBlock::let_hidden_object_out` (blocks.cpp): when the block on `home_cell` has dissolved, the object
that waits there (`flags` 0x4000) flashes for 0x80 frames. Dormant enemies sit on soft-block cells. The bot should
expect one to appear wherever such a block is blasted, and treat it as harmless for those 128 frames.

**measured** A dormant enemy's x/y (`x`/`y`, screen pixels) do not follow the scroll: only objects that update get
moved when the view scrolls (`Object::drift`). In a scrolling stage, screen + origin drifts, so the enemy is where it
was first seen dormant. 4-6 (0x45): the 0x93 in slot 6 sat at screen y 8. Its reading, screen + origin, went from
(11,15) to (11,6) as the view scrolled up. It woke when the bomb at (11,14) reached the (11,15) block, with the view
at y 88. The slot 5 0x93 (first seen in the (3,7) block) read as inside the wall above the gate.

## 6. Prediction cheat-sheet

* Position: `x`/`y` with sub-pixel parts `x_fraction`/`y_fraction`. Velocity `x_speed.x_speed_fraction` /
  `y_speed.y_speed_fraction`, sign from `state` bits 0 (-x) and 1 (-y). Moving flag `Move::Moving`. Target cell
  `target`, current cell `cell`, wait `wait`.
* A generic enemy moving toward `target` keeps going in direction `step` until the next cell is solid, a bomb or
  another enemy's cell, then stands still for 32 frames plus a random retry. So "cells along `step` until the first
  blocker" is an exact path prediction.
* A chaser's next leg is toward P1's 8-px band along the longer axis; once it is level with P1 it turns.
* Deadly set at any frame: every harmful enemy's `cell`. Add the cell ahead along `step` once the enemy is within 8
  px of crossing into it. Add 0x92's 3 cells ahead during attack frames 62-84, the cells next to an attacking 0x91,
  the blast cross of 0x89 every 448 frames, and 0xB2 shots (moving 1.5-2 px/f).
* Safe: types 0xC0+, flashing (`flags` bit 5), hidden (`flags` bit 6), dormant (`flags` bit 15).
* Dormant enemies still keep the exit gate shut (`object_list::update_exit_blocked`). **measured** 1-2: three sat
  above row 0 (y < 16) after the visible ones were dead and came down by themselves later. 3-6 (0x35): 0x8E/0x96
  stayed dormant in the water column and on the islands, which are reached only by spring pads.

## 6a. 1-8 boss (stage 0x17)

From the code (`SunBoss`, boss_sun.cpp; `SunHand`, boss_sun_parts.cpp) and measurements:

* **Path.** `SunBoss::walk` moves the body at **1 px/f** (`kWalkSpeed`, `Boss::move_along_facing`) in its facing
  (`boss_facing::Left`) while `walk_timer` counts down (64 after the intro, then 128). `SunBoss::turn_pause` stands still
  50 frames, flips the facing and sets `walk_timer` = 128. So x swings over 64..192 on a fixed beat. y stays 64. HP 11.
* **Strike.** In either state, once the cooldown (`strike_cooldown`) is 0 and P1 is in a sight box (`BossSunSightBoxLeft`
  / `Right`: x -40..-16 or +16..+40, y 0..224 below), it goes to `SunBoss::strike` for 0xC0 frames (`strike_timer`):
  the hand on that side (`SunHand::strike`, box `BossSunHandBox` +-16) shoots from (+-28, +36) straight down to +124
  at 4 px/f. Then `strike_cooldown` = 0x80 and the path resumes. The hand records are stored back at the body's
  position after each frame; only the contact check (`Boss::touch_player`, which sees the record) knows where they are.
* **Hurt** (`SunBoss::hurt`): the body stays put; its own box (`BossSunBodyBox`, x +-32, y -32..+56) is checked, the
  hands hang at rest.
* Contact checks run every other frame (`GameState::boss.frames` bit 0).
* **Dodging:** shadow the gap between the hands (+-11 px of the body's x, rows 8/10/12), set a bomb where it stands when
  the predicted x 150 frames on is 14-36 px off that column, then leave the bomb's row at an even column inside the
  gap (anywhere while the body is hurt). A bot that did this cleared the stage on one life with 0 deaths (frame
  6691).

## 6b. 2-8 boss (stage 0x27): bomb drops

**measured** (P1 idle with endless hearts). The body (`BombDropper`, boss_dropper.cpp; HP 10, contact box
`BossDropperBox` x -40..+40, y -40..+48) launches bombs. Its mouth plays an animation (`BombDropper::drop`) and
`throw_bomb` makes a `DroppedBomb` at four of its steps:

* `DroppedBomb::launch` -> `rise`: a bomb rises from the body at 4 px/f off the top of the screen, then waits there
  (`wait`, y = -3). `LaunchPuff` is the launch effect on the ground.
* Later a waiting one becomes `fall` at the top of some column and falls at **2 px/f**; at the same time a **marker**
  (`DropMarker`) appears at the landing point (seen at (128,120), (128,168), (176,168), (80,168): cell centres).
* On landing (`DroppedBomb::land`, `boss_shared::put_down_bomb`) it is a bomb in the marker's cell with state
  `Exploding` (already going off), **range 9 (a flame ten cells long)**, kind 0x02, not pierce.
* The bot (`captureWorld` in source/bot/capture.cpp) lists each marker as a bomb due in (marker y - faller y) / 2 - 3
  frames (60 when no faller is seen). A dead-end corridor where a drop's row cross left no way out past P1's own bomb
  killed a run once.

## 7. Final boss (5-8, stage 0x57)

The fight does not use the enemy records. **measured** marks facts checked by running the game with P1 standing still
and kept alive by endless hearts (`PlayerKit::hearts` = 0xFF).

### 7.1 Where it lives

* The type 0xAE object in the object table (x = 400, off screen) is only a spawner (`Routine::FinalSpawner`). Its
  routine calls `BossEngine::start(BossEngine::Kind::Final)` (boss_engine.cpp). If the first boss record is free, that
  starts the **boss engine** (`BossEngine::reset`), with the controller record at `GameState::boss.records[0]`
  (`boss_shared::kBossController`).
* Boss records (`BossRecord`, boss_record.hpp) are `GameState::boss.records[kMostBossRecords]`. `state` is a function
  pointer: the current state. The controller is run every frame by `BossEngine::run_frame`, and then the other
  records in priority order. Child records are made by `Boss::spawn_child` / `insert_child` and removed by
  `BossEngine::remove` / `Boss::remove`.
* Controller fields: `x` and `y`, 16-bit **screen pixels**, with fractions in `x_fraction`/`y_fraction`. Adding 0x100
  to x hides the body (`kFlickerX`), and the code does this to make it blink. `facing` bit 7 (`boss_facing::Left`) is
  the facing. **`hit_points` = HP**. `hit` = "hit this frame" (0xFFFF). `hurt_timer` = hurt timer. `countdown`,
  `sweep_timer`, `slam_cooldown`, `volley_timer` ... are state timers.
* Map cell of a boss point: col = (x + `scroll.stage_x`) >> 4, row = (y + `scroll.stage_y`) >> 4. In 5-8 the origin is
  x 8, y 0 **measured**.
* Type 0xA4 (`Routine::Lifter`, the mini-boss lifter in enemy_lifter.cpp, shared with 0xA6) is in the list
  `EnemyNeverHurts`, so touching it never kills, and it has no part in the win.

### 7.2 How it kills

The only killer is `GameState::boss.touches_player`. `Boss::touch_player` (boss.cpp) sets it when P1's x/y is inside a
box around a record (`Boss::box_has_player`). The box is half-open: [x+a, x+b) by [y+c, y+d). On the next
`Object::update_tile`, P1's `tile` becomes 0x41, and P1 loses a heart or dies **measured**: `tile` = 0x41, then
`status` = 0x0801, one frame later.

| record | box (dx, dy) |
|---|---|
| form 1 body (`FinalBoss::touch`, `BossFinalForm1Box`) | x -38..+37, y -48..+35 |
| ball (`BossFinalBallTouchBox`) | x -8..+7, y -8..+7 |
| form 2 body (`BossFinalForm2Box`) | x -24..+23, y -24..+23 |

The arm and head sprites (`FinalBossArm`, `FinalBossHead`) have no contact test.

### 7.3 Form 1 (skull mech, HP 28)

Start: `FinalBoss::begin` (boss_final.cpp). `hit_points` = 0x1C, body at x 128, y 80. States (the record's `state`)
**measured**:

* `FinalBoss::appear`: blinks for 256 frames, and P1 is locked (`GameState::player.held` = 0xFFFF).
* `FinalBoss::patrol`: moves 1 px/f along x. It reverses after 136 moving frames plus 80 still frames (`sweep_timer`
  from 0xD8, it moves while 0x50 or more are left), so the sweep is about x 59..196 at y 80 **measured**.
  * **Slam** (`FinalBoss::slam`): starts when the 32-frame cooldown (`slam_cooldown`) is spent and P1 is within x
    -16..+15 of the body and anywhere below it (box `BossFinalForm1SlamBox`). It holds still for 24 frames, then
    drops about 72 px to y ~ 152, holds 64 frames, and rises 1 px/f back to y 80. The contact box goes down with it.
    **measured** y 80 -> 152 -> 80.
  * **Ball attack** (`FinalBoss::volley`): starts once 512 moving frames have passed and x is a multiple of 32. The
    body stops for 224 frames (`volley_timer`). The arm (`FinalBossArm`) drops, and at `volley_timer` = 0xA0, 0x60 and
    0x20 it drops a ball (`FinalBall::drop`) on a 32 px column (x & ~31, y 120). After 16 frames of blinking the ball
    is taken over by a second record (`FinalBall::take_over`). A ball (`FinalBall::roll_on`):
    * moves 1 px/f up, right, down or left (table `BossFinalBallSpeeds`);
    * every 32 frames re-aims (`FinalBall::aim`): it keeps its direction if P1 is in the 64 px wide lane ahead, turns
      toward P1 if P1 is in a side lane (boxes `BossFinalBallLanes`), and otherwise picks a random direction;
    * turns clockwise when the point 16 px ahead is a bomb (0x43) or a hard block (0xC5/0xC6)
      (`FinalBall::avoid_obstacles`);
    * lives 512 frames (only 60 more once form 1 dies).

    **measured** P1 standing at (128,166) was killed by a ball at frame 766. This is the usual death.
* **Damage** (`FinalBoss::sense_hits` -> `Boss::sense_flames` with `BossFinalForm1SenseList`). There are 25 sensing
  points at x + {-32, -16, 0, 16, 32} and y + {-48, -32, -16, 0, 16}, a 5x5 block of cells: columns c-2..c+2 and rows
  r-3..r+1 around the body cell (r, c). If any of these cells has tile 0x01 (flame), it is a hit (`hit`). A thrown
  bomb object (section 7.4) inside box `BossFinalForm1ThrownBombBox` (x -16..+15, y -1..+31) also hits
  (`Boss::sense_thrown_bombs`). In a volley, hits count only while `volley_timer` is between 0x11 and 0xD0.
  * **A bomb lying on a sensing cell is removed with no blast** and given back to its owner (`Boss::eat_bomb`). So
    bombs must be placed outside the 5x5 block, with fire long enough to reach into it, and they must not be overrun
    before they go off.
* `Boss::hurt_tick` (boss.cpp): a hit plays a sound and sets `hurt_timer` = 0x3F. Hits are ignored while it counts
  down, and at the end HP drops by 1. **measured** A flame written at (x+32, y+16) gave `hit` the next frame and HP
  28 -> 27, 66 frames later. So it takes 28 separate bombs.
* At HP 21 and HP 13, an explosion effect plays (`Boss::hurt_tick_splitting`) and the animation set changes
  (`FinalBoss::animate_by_hit_points`). Timings and attacks do not change.
* `Boss::keep_alive_while_player_dies`: while P1 is dying (`player::state::Dying`), HP 0 is put back to 1.

### 7.4 Form 2 (HP 6)

After `FinalBoss::collapse` (`Boss::defeated` saves P1's hearts in `boss.saved_hearts`, and `boss.player_safe` keeps P1
invulnerable), the cut scene runs: `collapse_scene` -> `pose` -> `vanish_form1` -> `reform`, about 1550 frames
**measured**. P1 is moved to (128,197) and locked. `vanish_form1` sets HP = 6 (`kForm2HitPoints`). After 224 frames
(`reform`) the fight resumes in `FinalBoss::fly` (`fight_resumes` gives the hearts back).

* **Movement.** The body flies toward one of 16 waypoints (`BossFinalWaypoints`, screen x 64..208, y 64..200). It
  re-aims every 16 frames (`FinalBoss::aim`) in one of 16 directions. When the body is within +-24 px of the waypoint
  (`BossFinalWaypointBox`), it picks a new random one. Speed is 1.0 px/f at HP >= 5, 1.25 at HP 3-4 and 1.5 at HP <= 2
  (tables `BossFinalForm2Speed1`-`3`). It ignores walls. **measured** path logged.
* **Damage.** The 20 points of `BossFinalForm2SenseList` at x + {-32..32}, y + {-32..16} still remove bombs. A flame
  on them sets `hit`, but `FinalBoss::fly` clears `hit` straight away, so **flames do not hurt form 2** **measured**.
  The only hit is a bomb object in flight (`status` bit 4, thrown, section 10b of mechanics.md) inside x +-24, y +-24
  (`BossFinalForm2ThrownBombBox`). That is the bomb a player carries and throws (`Thrown::throw_from`, created above
  the player's head). Rolling bomb objects (kicked) are swallowed and do no damage.
* A hit goes to `FinalBoss::hurt` for 63 frames, then HP drops by 1. HP 0 leads to `FinalBoss::start_dying`.
* Form 2 has no other attacks. Contact is its only danger.

### 7.4b What a player needs

* **Glove.** Form 2's arena has no blocks and only thrown bombs hurt it, so the glove must be carried in: 5-7 hides
  one (item kind 7, picture 0x1626) under its block at (13,10). The bot keeps 5-7's gate shut until it has it. A death
  loses it (mechanics.md 10b).
* **Form 1 shield.** Balls turn clockwise when the point 16 px ahead is a bomb, and their contact box is +-8 px, so
  P1 standing on its own remote bomb is safe from them. At (8,12) the body passes over P1 every sweep and slams; P1
  then runs 3 cells along row 12 (below the slam's box) and the remote blast reaches the sense block at row 10.
* **Form 2 aim.** Walk to a cell from which a throw made on arrival meets the body's predicted position, and only
  trust a prediction until the body is within 24 px of its waypoint (it then picks a random new one). With no such
  cell, wait inside the waypoints' box, away from the body. Do not throw during the hurt state. With the remote, a
  missed throw lands as a remote bomb: set it off before lifting the next one (the detonate button does nothing
  while holding).
* **Throw timing.** A thrown bomb that hits blows up at once where it is, while P1 is still locked by the throw (~12
  frames): only throws whose bomb cell at the hit is outside P1's blast cross are safe (up/down throws stay in P1's
  column; left/right ones arc a row or two up). After a throw, its line is danger for 45 frames. The detonate
  button with a remote out also sets off a thrown bomb that has just landed and is not listed yet: no detonate (and
  no new lift) for 40 frames after a throw, none while holding, and no throw right after a press.
* The body's 16 possible next paths are contact windows from when it can reach its waypoint. Frames per tile follow
  P1's real pace (~11, not 20, in 5-8). Drop any direction that steps into a cell burning or blasting within 6
  frames.
* The stage timer is 10:00 here (6:00 in 2-6).
* The C++ bot reads the boss's contact boxes and sense points as the game tests them (`BossView`,
  source/bot/play/boss_view.hpp, fed through `boss_watch::Watcher`) and tries its moves on a copy of the game.

### 7.5 End of the fight

`FinalBoss::start_dying` (`Boss::begin_dying`): P1 becomes invulnerable. Then come 320 frames of explosions
(`FinalBoss::dying`, `kForm2DeathFrames`) and +800 hundreds to `GameState::player.score_hundreds`. After that
`FinalBoss::silence` waits 128 frames, and `FinalBoss::escape` plays 640 frames in which P1's pad is driven by
`GameState::boss.forced_pad`. Finally `Boss::end_stage` sets the stage-end bit 0x4000 of `GameState::mode.flags`
(`game_mode::BombsWait` in tiles.hpp) and `boss.beaten` = 0xFFFF. The stage-end code (`GameFlow::end_stage`) then
leaves the stage, and `stage.number` becomes 0x60 (ending) **measured**: 1268 frames from the form 2 kill to the
stage number 0x60.

### 7.6 Ending the fight from a test

A test can end the fight through the game's own hurt and defeat path, only while `hurt_timer` of the controller is 0
and P1 is alive.

* **Form 1** (state `patrol`, `slam` or `volley`): set the controller's `hit_points` = 1 and `hit` = 0xFFFF. About 66
  frames later HP reaches 0 and the state becomes `collapse_scene` **measured**.
* **Form 2** (state `fly`): set `interrupted` = `fly`, `state` = `hurt`, `hit_points` = 1, `hit` = 0xFFFF and
  `hurt_timer` = 0. HP reaches 0, then come `start_dying`, `dying`, `silence`, `escape`, and finally the stage number
  is 0x60 **measured**. Writing HP alone does nothing in `fly`, because that state never tests HP.

## 8. Boss engine in general (all bosses)

Every boss runs on the boss engine of section 7.1 (`GameState::boss.records`, x/y in `x`/`y`, HP in `hit_points`).
The boxes, speeds, places and hurt colours of the bosses are in `boss_tables::Tables` (boss_tables.hpp), read once from
`tables/boss_*.csv` when the asset files are loaded; hit points and timers are constants in boss_*.cpp.
Two shared routines give the bot all it needs without knowing a boss's states:

* **Contact.** A killing record calls `Boss::touch_player(box)`, with a `boss_tables::Box` (its edges, from the record's
  place). P1 is caught when x + left < P1 x <= x + right - 1 and the same for y (`Boss::inside`, half-open).
  `Boss::box_has_player` is also called on its own with sight boxes that never kill (for example
  `boss_tables::Sun::beside_left`), so only calls through `touch_player` count.

  | box | dx | dy | used by |
  |---|---|---|---|
  | `BossSunBodyBox` | -32..+31 | -32..+55 | 1-8 sun body (`walk`, `turn_pause`, `strike`, `hurt`) |
  | `BossBouncerBox` | -32..+31 | -32..+31 | 3-8 body |
  | `BossBouncerPartBox` | -8..+7 | -8..+7 | 3-8 shots |
  | `BossSunHandBox` | -16..+15 | -16..+15 | the sun's hands (`SunHand::strike`) |
  | `BossFinalForm1Box` | -38..+37 | -48..+35 | 5-8 form 1 body |
  | `BossFinalBallTouchBox` | -8..+7 | -8..+7 | 5-8 balls |

* **Damage.** A hurtable record calls `Boss::sense_flames` with a list of (dx, dy) sense points (ended by 0x8000). A
  point on a flame tile (`stage::Map::cell_at` and `cells::tile` = 0x01) sets `hit`. A point on a bomb tile (0x43)
  removes the bomb and gives it back to its owner (`Boss::eat_bomb`), so a bomb must be set **outside** the sense
  points with its flame reaching in. Nothing is sensed while `hurt_timer` runs.
* Map cell of a point: col = (x + `scroll.stage_x`) >> 4, row = (y + `scroll.stage_y`) >> 4 (`stage::Map::cell_at`).

* **Thrown bombs.** `Boss::sense_thrown_bombs` checks bomb objects (kind 0x0100) against a box: one with `status` bit
  4 (thrown, docs/mechanics.md 10b) is a hit; one with bit 5 (rolling) is just removed.

### 8.1 3-8 (stage 0x37): the bouncer

The stage's spawn list puts a type 0xAC object at (400, 80) (`Routine::BouncerSpawner`). Its routine starts the boss
engine with `BossEngine::start(Kind::Bouncer)` (`Bouncer` in boss_bouncer.cpp). This is not the sun: the sun's code
(`SunBoss`) runs only on 1-8 (type 0xAA).

* HP 11 (`kBouncerHitPoints`). The body is a picture in the scene buffer. It comes down from y -64 for 0x180 frames
  while P1 is frozen (`Bouncer::descend`).
* Sense points: `BossBouncerSensePoints` (the sun's list), a 5x5 grid at x, y + {-32, -16, 0, 16, 32}. Any flame within
  two cells of the centre hurts it. Thrown bombs hit it in box `BossBouncerThrownBombBox`.
* Body contact: box `BossBouncerBox`, -32..+31 on both axes.
* **Bounce** (`Bouncer::bounce`): 0.5 px/frame on each axis. It turns back when x is below 0x30 or from 0xD1 on, and
  when y is below 0x30 or from 0xC1 on. After 0xC0 frames it stops (random table `kStops`) and either:
  * lets out a **ring** of 8 shots (`Bouncer::let_out_ring`, `BouncerShot`; speeds from a data table, 1.5 px/frame
    along the axes and about 1.03 / 1.13 px/frame per axis on the diagonals), or
  * lets out a **seeker** (`Bouncer::let_out_seeker`, `BouncerSeeker`).

  It then stands for 0x80 frames (`Bouncer::hold`).
* Shots fly straight until they leave the screen; contact box `BossBouncerPartBox` (+-8 px).
* A seeker turns one step of 16 towards P1 every 16 frames for 0x140 frames, then flies straight on. On a flame tile
  it bursts (`BouncerSeeker::burst`), which sets the body's `chase_timer` to 0x180.
* **Chase** (`Bouncer::chase`): while `chase_timer` is between 0x40 and 0xFF the body steers at P1 (one step every 16
  frames, speed by heading from the table `BossHeadingSpeeds`). At 0 it goes back to bouncing.
* Hurt (`Bouncer::hurt`): the hurt flash, then back to bouncing (or the chase).
* HP 0: P1 is frozen (`player.held`). After 0x140 frames of blasts the white-out runs, and 0x140 frames later
  `boss.beaten` ends the stage.
* Its eye (`BouncerEye`) follows the body and only draws.

### 8.2 4-8 (stage 0x47): the robot

* One record (`Robot`, boss_robot.cpp), HP 8. Contact box `BossRobotBox` (+-12 px).
* Every 0x2A frames it snaps to a 32 px grid and turns toward P1 (`Boss::direction_to_player` gives the angle; a data
  table maps it to up/right/down/left, speeds 0.75 px/frame), so it moves two cells per step (`Robot::step_on_grid`).
* **Damage**: only a flame on the cell under its centre (`Robot::sense_flame_under_centre` -> `Boss::sense_flame_at`
  with offset (0,0); a bomb on that cell is swallowed by `Boss::eat_bomb`). With the remote, the bot sets a bomb near it
  and fires when the centre cell is in the blast.
* Within +-32 px of P1 (sight box `BossRobotSightBox`) it drops a bomb of its own (`Robot::drop_bomb`, a `RobotBomb`
  child) and waits 0x80 frames. **measured** The bomb is a boss record (x/y in `x`/`y`). It is **not on the map**
  while `fuse_timer` counts down from 0x80. At 0 (`RobotBomb::fuse`) it writes 0x43 at its cell and goes off the next
  frame, with range `kRobotBombRange` (1), and it puts the scorch tile 0xD6 on the empty cells beside it. A run measured
  the flames covering the whole row (7+ cells). Modelling it as a bomb due in `fuse_timer` frames made the bot flee
  more and die to the robot itself (3 of 4 scenarios worse), so the bot does not do this yet.

### 8.3 5-8 form 2 path

Form 2 (`FinalBoss::fly`) heads for waypoint `waypoint & 15` (table `BossFinalWaypoints`) and picks a new random one
when it gets within box `BossFinalWaypointBox` of it. The bot predicts it straight to the waypoint.

### 0xA7 bomber (3-7) **measured**

Harmless on contact (`EnemyNeverHurts` lists type 0x27 as never killing). It is a juggler (`MiniBoss`,
enemy_juggler.cpp: `MiniBoss::play_bomb` makes the bombs of the special thrower walk in world 3) and sends out 0xB0
**walking bombs** (`Routine::WalkingBomb`, `MovingBomb::update_walking_bomb`). These are enemy objects with the generic walker fields:
step `step` (1 px/f), target cell `target`, wait `wait`. They are also harmless on contact (type 0x30 is in the same
list) but blow up where they stop. In 3-7 one walked right to its target (11,12) and went off there. Another
shuttled between (6,11) and (6,12), its wait ran to 0, and it went off: a blast of 4+ cells along row 12. The bot
skips them, so their blasts come unseen. Treating every 0xB0 as a bomb due in 24 frames with blast 5 did not help
(4/8 seeds vs 5/8). The trigger (target reached? wait expired?) needs pinning down before modelling.
