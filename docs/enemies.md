# Enemies (normal game, worlds 1-5)

How the enemies move, turn, attack and kill, written so that a bot can
predict them. The code is described in words; routine names are in
`tools/sbm2/symbols.txt`. Claims marked **[log]** were checked against
per-frame struct dumps from Mesen (idle runs and bot runs from
`build/states/*.mss`). The rest comes from reading the code.

## 1. Where it runs

* `StageFrame` (C0:FCA4) calls `ObjectsUpdate` (C1:52C5) once per frame.
  It walks the live-object pointer list `$7E2620` (`$FFFF`-terminated)
  from index 8. An object is an enemy when `+$7E` has bit 7 set.
  Enemies that are not dormant (`+4` bit 15 clear) get:
  `EnemyDispatch` (C1:61E8), then `EnemyNoteCells` (C1:64FE), then the
  animation step (C1:4E82), the screen wrap (C0:A146) and the `+$0C`
  timer (C1:53D4).
* `EnemyDispatch` runs **only while the screen is at full brightness**:
  INIDISP shadow `$30 & $F == $F` (in world 5, `>= 7`). Enemies freeze
  during fades.
* The per-type routine comes from the 3-byte pointer table C1:623E,
  indexed by `type & $3F`. So `$DF` and `$9F` share an entry, and so do
  `$E0` and `$A0`.
* `EnemyNoteCells` writes the enemy's current cell (`+$A8`) to
  `$7E26A0[i]` and its target cell (`+$4C`) to `$7E2720[i]`. It writes
  0 instead while the enemy is hidden (`+4` bit 6), and while a
  `$90`/`$98` has `+$BE` bit 14 set. Other enemies read these to avoid
  each other.
* `$000400` is a fresh random word every frame (`RandomPerFrame`
  C0:0CAA, which calls `Random` C0:0CDF). All the random enemy choices
  read it (or `$000402`). Several enemies that decide on the same frame
  therefore see the same random value.

### Spawn record

`EnemyInitFromRecord` (C1:2C52) copies an 8-byte record into the
object. The record comes from the pointer table C2:DAC6, indexed by the
spawn object's `+4`. The fields land at `+$40..+$47`:

| record byte | field | meaning |
|---|---|---|
| 0 | `+$40` | `type & $7F` |
| 1 | `+$41` | bit 7 = harmless (skipped by the contact test) |
| 3 | `+$43` | hit points (`& $7F == $7F` = immune) |
| 6 | `+$46` | speed, integer px/frame |
| 7 | `+$48` (high byte) | speed, fraction |

Defaults: almost every type has speed 0.5 px/f and 1 or 2 hp.
Exceptions: `$8A`/`$97` 1.25, `$86` 2.5, `$85` 1.5, and `$DC` 0.406.
`$8F` starts with hp `$FF`.

## 2. Struct fields used by enemy AI

Enemies use the same `$100`-byte layout as the player.

| offset | meaning |
|---|---|
| `+0` | bit 0: x velocity is negative; bit 1: y velocity is negative; `$9000` = live; `$A000` = live and off screen **[port probe]** (1-6: a `$83` below the screen read `$Axxx` and kept moving, `$9xxx` again once in view) |
| `+4` | bit 15 dormant/inactive; bit 6 hidden (no cell occupancy, no contact); bit 5 flashing (no contact, no flame damage) |
| `+$0C` | animation timer; `$0FFF` = animation finished (`EnemyTimerDone` C1:4ED5) |
| `+$10.+$12` | x (integer.fraction16). Map coordinate = x + `$7E5F01` |
| `+$18.+$1A` | y. Map coordinate = y + `$7E5EFB` |
| `+$14.+$16`, `+$1C.+$1E` | x and y speed, magnitude in px/frame (16.16). `ObjMove` C0:A380 adds or subtracts them |
| `+$43` | hit points (byte); `$FF` = immune |
| `+$46.+$48` | move speed, copied into the velocity each time a move starts |
| `+$4A` | cell step of the current direction: `-$80` up, `+$80` down, `-2` left, `+2` right |
| `+$4C` | target cell (the next cell centre it is heading for) |
| `+$4E` | wait counter (frames before it picks a new direction) |
| `+$6A` | animation index (direction animations are type-specific) |
| `+$6C` | direction bits: 8 up, 4 down, 2 left, 1 right (`< 4` = horizontal) |
| `+$7E` | type |
| `+$A8` | current cell `row*$80 + col*2` (`ObjTileUpdate`) |
| `+$B4` | tile under the enemy (1 = flame) |
| `+$C0` | movement flags: bit 15 moving; bit 12 hurt (frozen); bit 11 resume after hurt |
| `+$C2..+$C8`, `+$D2..+$D8` | neighbour cells and their tiles (up, down, left, right) |
| `+$D0` | chaser state (see 4.2), or a type-specific phase |
| `+$BA/+$BC/+$BE/+$DA/+$DE` | type-specific timers |

**Cell centre** (`CellCentreXY` C0:EE1C):

* x = col·16 − `$5F01` + 8
* y = row·16 − `$5EFB` + 7

Note the **+7** on y. A player standing still sits at +8, one pixel
lower (this matters for the sight test in 4.3).

## 3. Contact death

`PlayerEnemyContact` (C1:5518) runs from the player update (C1:54BE),
right after `PlayerHitCheck`. It is skipped while P1 has `+2` bit 15
(riding/launched), `+0` bit 10, `+2` bit 9 or `+4` bit 5 (flashing
after a heart loss). `EnemyOnPlayerCell` (C1:558E) then looks for an
object in `$7E2620` that meets all of these:

* `+$A8 == P1 +$A8`. **Same cell, nothing else**: the cell that holds
  the enemy's x/y point is the cell that holds the player's point. There
  is no pixel-distance test. **[log]** Placing P1 on a `$94` killed it in
  the same frame.
* `+$7E` bit 7 set and bit 6 clear. Types `$C0-$FF` (gadgets such as
  `$DF`, `$DC`, `$DD`, `$E0`, `$E3`) never kill.
* `type & $7F` not in the list C5:D850 (`$30 $31 $16 $24-$28`).
* `+4 & $60 == 0` (not flashing, not hidden), `+4` bit 15 clear,
  `+$41` bit 7 clear, `+$68` bit 1 clear (not dying).
* `$98`/`$90`: not while `+$BE` bit 15 (`$98` hidden, `$90` turned into
  a mount). `$99`: only while `+$D0` bit 8.

On a hit, P1 loses a heart (`+$EF`; `$80+` = endless) and flashes for
`$C0` frames, or dies (C0:A675: `+$52 = $0801`).

Because enemy x/y moves continuously, the cell changes at the half-way
point between two centres. A moving enemy therefore "occupies" the next
cell as soon as it is 8 px from it.

Some attacks kill through the flame tile instead of contact: `$91` and
`$92` write tile `$01` into P1's cell, `$89` sets off a blast, and the
`$90` shot is a lethal object.

## 4. Movement

### 4.1 Generic walker (`EnemyGeneric` C1:62D7)

Used as-is by types `$83 $84 $8D $8F $94`. Most other types run this
same core, with additions.

```
each frame:
  EnemyFlameCheck   (tile under = 1 -> hurt, hp--)
  EnemyCommonTick   (ObjMove with the velocity, flash, ObjTileUpdate)
  if moving (+$C0 bit 15):                       EnemyMoveStep C1:6366
     snap the cross-axis coordinate to the cell centre
     if tile[+$4C] is solid (bit 7) or $43 (bomb):
        stop: x,y := centre of +$A8 (can jump up to ~8 px), velocity 0,
        +$4E = $20, moving off
     elif +$A8 == +$4C and |x-cx|,|y-cy| < tol (tol = 2,3,4,5,6 for speed 0,1,2,3,4+):
        next = +$4C + +$4A
        if next is not solid, not $43, and not any other enemy's current/target cell:
           +$4C = next                           (keep going straight)
        else stop as above (+$4E = $20)
  else:                                          EnemyPickRandomDir C1:6466
     refresh the neighbour tiles
     if +$4E > 1: +$4E--, wait
     else dir = $000400 & 3   (0 up, 1 down, 2 left, 3 right)
          if that neighbour is solid / $43 / another enemy's cell: retry next frame
          else +$4C = neighbour, start moving at +$46.+$48
```

Rules for prediction:

* **Never turns at junctions.** It goes straight until the cell ahead is
  blocked, then stops at the centre of its cell.
* **Waits exactly 32 frames**, then picks a uniformly random direction
  each frame until one is free. That direction can be the reverse, and
  can be the blocked one again. **[log]** `$94` at 0.5 px/f: stop at
  frame 454, `+$4E` = `$20` counted down, moved again at 493.
* **Blocked by:** solid tiles (`$80+`, including soft blocks `$C2`),
  bombs (tile `$43`), and the current or target cells of other enemies.
  Not blocked by flames or by the player.
* A bomb placed in its target cell while it is moving stops it at once,
  snapped back to the centre of its current cell.
* Speed 0.5 px/f means 32 frames per cell.

### 4.2 Shared chaser (`ChaseUpdate` C1:8843)

Used by `$82` (after a hit), `$85` (after it sees P1), `$89` (always),
`$93`, `$8A`, `$97` and `$91` (after they see P1). State lives in
`+$D0`: bit 7 chase on (never cleared by the chaser itself), bit 6
initial stop done, bit 5 leg planned, bit 15 detour, bit 14 detour
initialised, low nibble = direction to P1.

1. **Initial stop.** Finish the current step to the centre of `+$4C`,
   then stop (C1:6315).
2. **Plan a leg.** `ChaseDirToP1` (C1:906D) compares `x & $1F8` with P1
   x (`$7E8010`) and `y & $1F8` with P1 y (`$7E8018`). The nibble is
   1 = P1 to the right, 2 = left, 4 = below, 8 = above, and it is copied
   to `+$CE`. If the nibble is 0 it uses `$A`. The leg runs along the
   axis with the larger |delta| (ties go horizontal), or the only axis
   that has a component. It starts without checking for walls.
3. **Leg step** (`ChaseStep` C1:8EA9):
   * Target solid or `$43`: stop and start a detour.
   * At each cell centre: if the next cell is free (the generic test,
     including other enemies) **and** the nibble still equals `+$CE`,
     continue straight. Otherwise stop and start a detour.
   * The net effect is that it runs straight at you until it reaches
     your 8-px row or column band, then re-plans on the other axis.
4. **Detour** (`ChaseDetour` C1:8BA2, at most 3 cells, `+$CC = 3`):
   * Preferences (C1:8E05): reverse on the axis it was moving along;
     random (`$000400 & 1` or `$000402 & 1`) on the other axis.
   * First move: perpendicular if free, else back along the axis.
   * At each centre: perpendicular preference first, then along the
     axis. These turn tests only check solid tiles and `$43`, not other
     enemies.
   * After 3 cells, or when both options are blocked, it goes back to
     step 2.

**[log]** world 5 `$8A`: charge, blocked charge, 3-cell detour and
re-charge (frames 386-604) match exactly.

### 4.3 Sight tests

* `SeesP1` (C1:8AF9) checks the same row first: `(y & $1F8)` equal for
  enemy and P1. Failing that, it checks the same column: `(x & $1F8)`
  equal. It then steps up to `$7E5D96` cells toward P1's cell
  `$7E80A8`, stopping at solid or `$43` tiles unless `$7E5D98` bit 15
  is set. On success it sets `$50` to the direction bit.
* `SeesP1XRay` (C1:8AEB) uses range 8 and **ignores walls, soft blocks
  and bombs**.
* Quirk: an enemy's centre y is row·16+7, while P1 at rest is at +8, so
  the two are in different 8-px y bands. **The same-row test fails while
  both are centred.** It fires only while P1's y is between row·16+0 and
  +7 (slightly up, or mid-move vertically). The column test works
  normally. **[log]** k_w5: P1 at y `$B8` next to an enemy at `$B7` was
  never seen.

## 5. Per type

"Generic" means section 4.1. Speeds are the defaults from the spawn
records.

| type | seen in | routine | hp | speed | behaviour |
|---|---|---|---|---|---|
| `$94` | 1-x | C1:62D7 | 1 | 0.5 | generic **[log]** |
| `$8C` | 1-x | C1:844F | 1 | 0.5 | chaser (ChaseUpdate) that **pulls P1**. At a cell centre, if `SeesP1` (C1:8AF9) holds (P1 in the same 8 px row or column band, up to 4 cells, scan stopped by a tile with bit 7 or a bomb `$43`), it halts on its cell and sets P1's acceleration (`$8028` direction bits, `$8030/$8032` = `$8FFF`, C1:861F) toward itself. The pull holds while it still sees P1, for up to 320 frames (`+$BE` to `$140`); one `$8C` at a time (`$7E5D9A/$5D9C`). Walking beats it, but **a P1 standing still drifts into it** (~0.3-0.5 px/f) **[probe]** (1-3, P1 still at (7,18), pulled 7 px down into it at f866-888) |
| `$8D` | 2-x | C1:62D7 | 1 | 0.5 | generic **[log]** |
| `$8F` | 3-x | C1:62D7 | `$FF` | 0.5 | generic walker, **immune**. Dies only all together, see below **[log]** |
| `$83/$84` | | C1:62D7 | | | generic |
| `$82` | 2-x | C1:8B35 | 2 | 0.5 | generic. After a non-lethal hit it becomes a permanent chaser at **1.0 px/f** |
| `$85` | 5-x | C1:8A8F | 1 | 1.5 | generic until `SeesP1XRay` fires (checked every frame, through walls), then a permanent chaser **[log]** |
| `$86` | 2-x | C1:664B | 1 | 2.5 | does nothing for its first 64 frames. Then walks **at most 4 cells**, stops, rests **128 frames**. New direction: toward P1 if P1 is in sight (range 8, walls block), else random. Stops snap it back to the cell it just entered **[log]** |
| `$87` | 4-x | C1:CD70 | 1 | 0.5 | generic. On every 3rd move that starts after a wait, writes a **soft block `$C2`** into the floor cell it is leaving **[log]** |
| `$88` | 1-x | C1:87BB | 1 | 0.5 | `$89` with a shorter timer: always a chaser (sets `+$D0` bits 6-7 on its first move), and when `+$BE` reaches **`$140` (320 frames)** it sets `+$C0` bit 0 and blows up where it stands through the same C1:8890 (`EnemySpawnBlast`) **[asm, port probe: +$BE counts 1/frame]** |
| `$89` | 4-x | C1:86EB | 1 | 0.5 | always a chaser. Every **448 frames** (`+$BE` counts to `$1C0`) it stops, crouches (anim `$12`) and sets off a **blast centred on itself** (bomb slot, fuse 1): range 3 when `$1A < $40`, else 9 (full fire). It cannot be hurt during the attack, and aborts if it is standing on a tile `$40-$7F` |
| `$8B` | 3-x | C1:836E | 1 | 0.5 | **[port probe]** (3-6) rests while `+$4E` counts down from `$500` (crouches, anim `$16`, from `$20`), then walks (`+$C0` bit 15) to the cell at `+$4C` and blows up there (C1:8074, as `$89`), and rests again. Sits at the only landing of 3-6's left side between attacks |
| `$8A` | 5-x | C1:B85A | 2 | 1.25 / 0.5 | depends on the light switch `$7E5AAC`. **Even: 1.25 px/f, x-ray chaser. Odd: 0.5 px/f wanderer.** `$FFFF` (no switch): 1.25 wanderer. The mode is re-read at cell centres (`+$BE` caches it) **[log]** |
| `$97` | 5-x | C1:B81B | 2 | 1.25 / 0.5 | mirror of `$8A`: odd = 1.25 x-ray chaser, even or none = 0.5 wanderer **[log]** |
| `$8E` | | C1:CBE7 | 1 | 0.5 | **passes through soft blocks** and every solid tile except `$C5`/`$C6`; blocked by `$43`, flame `$01` and other enemies. While stopped it heads for P1 straight away if P1 is in sight (walls block the sight), else generic wait and random direction |
| `$90` | 3-x | C1:C091 | 1 | 0.5 | generic walker that **shoots**. Every 64 frames, at a centre, if P1 is within 10 cells in a straight line (walls block), it fires a type `$B2` shot (1.5 px/f horizontal, 2.0 vertical) that kills on contact and disappears on solid/`$43`. hp `$FF` while firing. A blast hit turns it into a harmless **mount** (`+$BE` bit 15) and spawns a `$99` rider |
| `$91` | 5-x | C1:BA6B | 2 | 0.5 | x-ray chaser. At a centre, if P1 is within 4 cells in line (walls block), it stops (hp `$FF`) and **writes a flame tile into P1's cell if P1 is in an adjacent cell**. The chase resets after the attack **[log: chase]** |
| `$92` | 2-x | C1:BDD9 | 1 | 0.5 | generic. Every **192 frames** (`+$BC` to `$C0`), at the next centre, it lunges: 160-frame attack, hp `$FF`. On attack frames 62-84 it **flames P1's cell if P1 is 1-3 cells straight ahead, with no wall check**. **[log]** attacks at frames 198, 551, 904, 1257 (353-frame cycle) |
| `$93` | 4-x | C1:CAEF | 2 | 0.5 | generic + `SeesP1XRay` every frame, then a permanent chaser. After its 1st/2nd/3rd hit: 1.0 / 1.5 / 1.5 px/f |
| `$95` | 4-x, 5-x | C1:B347 | 1 | 0.5 | **bomb eater**. Walks onto bombs (its target test ignores `$43`). At centres it turns toward the nearest bomb within 5 cells in a straight line (solid tiles block the search). On a bomb cell it **removes the bomb without an explosion** and gives it back to P1 (`+$F8--`) **[log]** |
| `$98` | 3-x | C1:C473 | 1 | 0.5 | generic + **teleport**. `+$BC` counts frames; at `$1C0` (448) it stops, hp `$FF`, plays a vanish animation, then is **hidden** (`+4` bit 6: no contact, no occupancy) for 192 frames (`+$BA` to `$C0`). It reappears on a random free cell (list `$7FE100`, skipping cells with other enemies), then hp 1 **[log]** |
| `$9F`/`$DF` | 2-x | C1:A8CE | - | - | furnace, harmless and fixed. A bomb in the cell **below** it is turned into a `$E3` object that slides 1 cell further down (1 px/f, 16 frames) and becomes a bomb there again |
| `$DC` | 4-x | C1:9C66 | - | 0.406 | shuttle platform on a lane of solid cells. Waits 64 frames at each end. P1 can ride it (P1 `+2` bit 15: no contact while riding) |
| `$DD` | 4-x | C1:A1ED | - | 0.5 | moving block on a `$4D` track. Stamps tile `$CD` (solid) at its cell and pushes P1 standing on the track ahead of it |
| `$E0`/`$A0` | 3-x | C1:A4FE | - | - | jump pads: catch P1 on the pad centre, 36 frames, launch 8 cells right (`$E0`) or left (`$A0`) |

### Immunity and vulnerability

* `$8F` (world 3): hp `$FF` from its spawn record, so flames do nothing.
  At stage init, the cells holding tile `$68` are listed in `$7E5AD4`
  (`Check8FPanels` C1:239D). Each entry is marked done when its tile
  becomes `$6F` (a blast lights it, like the gold panel `$69` -> `$70`).
  When every entry is done, `KillAllType8F` (C1:2413) kills **every
  `$8F` at once**. In stage 3-1 there is a single `$68` at row 6,
  column 7, inside the central walled block.
* `$98`, `$90`, `$91`, `$92` and `$89` have temporary hp `$FF`, or skip
  flame checks, during their attack or teleport phases. Flames only hurt
  outside those phases.
* After a non-lethal hit, any enemy freezes (velocity 0, anim `$10`,
  `+$C0` bit 12) and is immune (`+$68` bit 0) until the hurt animation
  ends, then resumes (`EnemyHurt` C1:5110, `EnemyHurtDone` C1:4F25).

### Dormant enemies

An enemy with `+4` bit 15 set (`$CC00` / `$AC00`) is **dormant**:

* it has no update, no cell (`+$A8` = 0) and no contact;
* it sits inside a soft block.

**[log]** In 4-1 (b_w4), `$87` woke when a flame reached the soft block
at its cell. Its `+4` became `$0C20` (flashing: no contact, no flame
damage) for 128 frames, then `$0C00`. Dormant enemies sit on soft-block
cells. The bot should expect one to appear wherever such a block is
blasted, and treat it as harmless for those 128 frames. The code that
wakes them was not traced.

**[log]** A dormant enemy's x/y (`+$10`/`+$18`, screen pixels) do not
follow the scroll: only objects that update get moved when the view
scrolls. In a scrolling stage, screen + origin drifts, so the enemy is
where it was first seen dormant. 4-6 (`$45`): the `$93` in slot 6 sat at
screen y 8. Its reading, screen + origin, went from (11,15) to (11,6) as
the view scrolled up. It woke when the bomb at (11,14) reached the
(11,15) block, with the view at y 88. The slot 5 `$93` (first seen in the
(3,7) block) read as inside the wall above the gate.

## 6. Prediction cheat-sheet

* Position: x/y `+$10`/`+$18` with sub-pixel parts `+$12`/`+$1A`.
  Velocity `+$14.+$16` / `+$1C.+$1E`, sign from `+0` bits 0 (−x) and
  1 (−y). Moving flag `+$C0` bit 15. Target cell `+$4C`, current cell
  `+$A8`, wait `+$4E`.
* A generic enemy moving toward `+$4C` keeps going in direction `+$4A`
  until the next cell is solid, a bomb or another enemy's cell, then
  stands still for 32 frames plus a random retry. So "cells along `+$4A`
  until the first blocker" is an exact path prediction.
* A chaser's next leg is toward P1's 8-px band along the longer axis;
  once it is level with P1 it turns.
* Deadly set at any frame: every harmful enemy's `+$A8`. Add the cell
  ahead along `+$4A` once the enemy is within 8 px of crossing into it.
  Add `$92`'s 3 cells ahead during attack frames 62-84, the cells next
  to an attacking `$91`, the blast cross of `$89` every 448 frames, and
  `$B2` shots (moving 1.5-2 px/f).
* Safe: types `$C0+`, flashing (`+4` bit 5), hidden (`+4` bit 6),
  dormant (`+4` bit 15).
* Dormant enemies still keep the exit gate shut. **[probe]** 1-2: three
  sat above row 0 (y < 16) after the visible ones were dead and came
  down by themselves later. 3-6 (`$35`): `$8E`/`$96` stayed dormant in
  the water column and on the islands, which are reached only by spring
  pads.

## 6a. 1-8 boss (stage `$17`)

From the code (CC:9A85-9CA7) and port probes:

* **Path.** `CC:9ABA` moves the body at **1 px/f** (`BossMoveXFacing`,
  `$40` = `$0100`) in its facing (`+$0F` bit 7: left) while `+$34` counts
  down (64 after the intro, then 128). `CC:9B54` stands still 50 frames
  (`+$3A`), flips the facing and sets `+$34` = 128. So x swings over
  64..192 on a fixed beat. y stays 64.
* **Strike.** In either state, once the cooldown `+$38` is 0 and P1 is in
  a sight box (x -40..-16 or +16..+40, y 0..224 below, CC:9E9A/9EA2), it
  goes to `CC:9BDD` for `$C0` frames (`+$36`): the hand on that side
  (`CC:A203`, box +-16) shoots from (+-28, +36) straight down to +124 at
  4 px/f. Then `+$38` = `$80` and the path resumes. The hand objects are
  stored back at the body's position after each frame; only the contact
  check (CC:A538/A569, X = the object) sees where they are.
* **Hurt** (`CC:9CA7`): the body stays put; its own box (x +-32, y
  -32..+56) is checked, the hands hang at rest.
* Contact checks run every other frame (`BossFrameCount` bit 0).
* **The bot** (no rewinds): shadows the gap between the hands (+-11 px of
  the body's x, rows 8/10/12), sets a bomb where it stands when the
  predicted x (`Boss.sunX`) 150 frames on is 14-36 px off that column, then
  leaves the bomb's row at an even column inside the gap (anywhere while
  the body is hurt). 2/2 seeds from the 1-8 start on one life, 0 deaths,
  frame 6691.

## 6b. 2-8 boss (stage `$27`): bomb drops

**[port probe]** (`build/lib/stage_27.mss`, P1 idle with endless hearts;
the boss code around CC:AB00-B400 is not disassembled yet). The body
(`$1000`, states CC:ABC4 / CC:AC45 / CC:AE84, HP 10, contact box
x -40..+40, y -40..+48) launches bombs:

* CC:B078 -> CC:B0A9: a bomb rises from the body at 4 px/f off the top of
  the screen, then waits there as CC:B0D5 (y = -3). CC:B2B1 is the launch
  effect on the ground.
* Later a waiting one becomes CC:B189 at the top of some column and falls
  at **2 px/f**; at the same time a **marker CC:B2F1** appears at the
  landing point (seen at (128,120), (128,168), (176,168), (80,168): cell
  centres).
* On landing it is a bomb in the marker's cell with flags `$C0` (already
  exploding), **range 10**, not pierce.
* The bot (`readBombs`) lists each marker as a bomb due in
  (marker y - faller y) / 2 - 3 frames (60 when no faller is seen).
  Without rewinds 2-8 went from not cleared (6 deaths) to cleared at
  frame 12968 (2 deaths): one in a dead-end corridor where a drop's
  row cross left no way out past P1's own bomb.

## 7. Final boss (5-8, stage `$57`)

The fight does not use the enemy structs. **[probe]** marks facts checked
in Mesen from `build/g_w5c/stage.mss`, with P1 standing still and kept
alive by forcing `+$EF` = `$FF`.

### 7.1 Where it lives

* The type `$AE` object in slot `$8500` (x = 400, off screen) is only a
  spawner. Its pointer-table entry (`$2E`) goes through a trampoline at
  CC:EA9D to `FinalBossSpawn` (CC:EC7B). If `$001000` is empty, that
  routine starts the **boss engine** (`BossEngineReset` CC:EB31), with
  the controller object at **`$001000`**.
* Boss engine objects are `$40` bytes each, in `$001000-$0017FF`. `+0..+2`
  holds a 24-bit code pointer, which is the current state. The controller
  is run every frame by `BossEngineTick` (CC:EAC4), and then the child
  list starting at `$1040`. Child objects are created by
  `BossSpawnChild` (CC:E64F) and removed by `BossObjDelete` (CC:E70A).
* Controller fields: `+$11` x and `+$14` y. Both are 16-bit **screen
  pixels**, with fractions in `+$10`/`+$13`. Adding `+$100` to x hides the
  body, and the code does this to make it blink. `+$0F` bit 7 is the
  facing. **`+$20` = HP**. `+$24` = "hit this frame" (`$FFFF`). `+$26` =
  hurt timer. `+$34..+$3C` are state timers.
* Map cell of a boss point: col = (x + `StageOriginX`) >> 4, row =
  (y + `StageOriginY`) >> 4. In 5-8 the origin is x 8, y 0 **[probe]**.
* Type `$A4` is the routine at C1:6B90, shared with `$A6`. It is in the
  contact-exempt list C5:D850, so touching it never kills, and it has no
  part in the win.

### 7.2 How it kills

The only killer is `BossTouchP1` (`$001C78`). `BossContactP1` (CC:A538)
sets it when P1's x/y (`$7E8010`/`$7E8018`) is inside a box around an
object. The box is half-open: [x+a, x+b) by [y+c, y+d). On the next
`ObjTileUpdate`, P1's tile-under `+$B4` becomes `$41`, and P1 loses a
heart or dies **[probe]**: `+$B4` = `$41`, then `+$52` = `$0801`, one
frame later.

| object | box (dx, dy) |
|---|---|
| form 1 body (`FinalBossTouchP1`, CC:CA20) | x −38..+37, y −48..+35 |
| ball (CC:DC11) | x −8..+7, y −8..+7 |
| form 2 body (CC:D26A) | x −24..+23, y −24..+23 |

The arm and head sprites (CC:D5CE, CC:DD21) have no contact test.

### 7.3 Form 1 (skull mech, HP 28)

Start: `FinalBossInit` (CC:C63D). HP = `$1C`, body at x 128, y 80.
States (`$001000`) **[probe]**:

* `C884` appear: blinks for 256 frames, and P1 is locked
  (`$7E5E38` = `$FFFF`).
* `C8D6` patrol: moves 1 px/f along x. It reverses after 136 moving
  frames plus 80 still frames (`+$34` from `$D8`), so the sweep is about
  x 59..196 at y 80 **[probe]**.
  * **Slam** (`CAC4`): starts when the 32-frame cooldown `+$38` is spent
    and P1 is within x −16..+15 of the body and anywhere below it
    (box CC:D59B). It holds still for 24 frames, then drops about 72 px
    to y ≈ 152, holds 64 frames, and rises 1 px/f back to y 80. The
    contact box goes down with it. **[probe]** y 80 -> 152 -> 80.
  * **Ball attack** (`CB56`): starts once 512 moving frames have passed
    (`+$3A`) and x is a multiple of 32. The body stops for 224 frames.
    The arm (`FinalBossArm`) drops, and at `+$3C` = `$A0`, `$60` and
    `$20` it spawns a launcher at (x & ~31, y 120). After 16 frames the
    launcher becomes a **ball** (`FinalBossBall` CC:DAA8). A ball:
    * moves 1 px/f up, right, down or left (table CC:DC19);
    * every 32 frames re-aims: it keeps its direction if P1 is in the
      64 px wide lane ahead, turns toward P1 if P1 is in a side lane
      (boxes CC:DC39), and otherwise picks a random direction;
    * turns clockwise when the point 16 px ahead is a bomb (`$43`) or a
      hard block (`$C5`/`$C6`);
    * lives 512 frames (only 60 more once form 1 dies).

    **[probe]** P1 standing at (128,166) was killed by a ball at frame
    766. This is the usual death.
* **Damage** (`BossFlameSense` CC:A266, offsets at CC:A384). There are
  25 sensing points at x + {−32, −16, 0, 16, 32} and
  y + {−48, −32, −16, 0, 16}, a 5×5 block of cells: columns c−2..c+2 and
  rows r−3..r+1 around the body cell (r, c). If any of these cells has
  tile `$01` (flame), it is a hit (`+$24`). A thrown bomb object
  (section 7.4) inside x −16..+15, y −1..+31 also hits
  (`BossBombObjHit`, CC:97E0).
  * **A bomb lying on a sensing cell is removed with no blast** and given
    back to its owner (`BossEatBomb` CC:A2C4). So bombs must be placed
    outside the 5×5 block, with fire long enough to reach into it, and
    they must not be overrun before they go off.
* `BossHurtTick` (CC:A5BC): a hit plays a sound and sets `+$26` = `$3F`.
  Hits are ignored while it counts down, and at the end HP drops by 1.
  **[probe]** A flame written at (x+32, y+16) gave `+$24` the next frame
  and HP 28 -> 27, 66 frames later. So it takes 28 separate bombs.
* At HP 21 and HP 13, an explosion effect plays and the animation set
  changes (`FinalBossAnimByHP`). Timings and attacks do not change.
* `BossNoDieWhileP1Dies` (CC:9C76): while P1 is dying (`+0` bit 3), HP 0
  is put back to 1.

### 7.4 Form 2 (HP 6)

After `FinalBossForm1Dead` (CC:CBE1), `BossDefeated` (CC:9C62) saves
P1's hearts, and `BossP1Invuln` (`$1C72`) keeps P1 invulnerable. During
the cut scene (`CC4B` -> `CEEA` -> `CF14` -> `CF52` -> `CF82` -> `CFB6`
-> `D03A`, about 1550 frames **[probe]**), P1 is moved to (128,197) and
locked. `D0B8` sets HP = 6. After 224 frames the fight resumes in `D139`
(`BossFightResumes` gives the hearts back).

* **Movement.** The body flies toward one of 16 waypoints (CC:D272,
  screen x 64..208, y 64..200). It re-aims every 16 frames in one of 16
  directions. When the body is within ±24 px of the waypoint, it picks a
  new random one. Speed is 1.0 px/f at HP ≥ 5, 1.25 at HP 3-4 and 1.5 at
  HP ≤ 2 (tables CC:E16F/E1AF/E1EF). It ignores walls. **[probe]** path
  logged.
* **Damage.** The 20 points at x + {−32..32}, y + {−32..16} still remove
  bombs. A flame on them sets `+$24`, but `D139` clears `+$24` straight
  away, so **flames do not hurt form 2** **[probe]**. The only hit is a
  bomb object (`+$7E` = `$0100`) with `+$52` bit 4 inside x ±24, y ±24
  (CC:97E8). That is the bomb a player carries and throws (created by
  C0:A743 above the player's head). Bomb objects with bit 5 (made at a
  cell centre by C0:B03F) are swallowed and do no damage.
* A hit goes to `FinalBossForm2Hurt` (`D2E7`) for 63 frames, then HP
  drops by 1. HP 0 leads to `FinalBossForm2Dead` (`D338`).
* Form 2 has no other attacks. Contact is its only danger.

### 7.4b What the bot does (port scenarios `5-8_form1`, `5-8_form2`)

* **Glove.** Form 2's arena has no blocks and only thrown bombs hurt it,
  so the glove must be carried in: 5-7 hides one (item kind 7, art
  `$1626`) under its block at (13,10). The bot keeps 5-7's gate shut
  until it has it.
* **Form 1 shield.** Balls turn clockwise when the point 16 px ahead is a
  bomb, and their contact box is +-8 px, so P1 standing on its own
  remote bomb is safe from them. At (8,12) the body passes over P1 every
  sweep and slams; P1 then runs 3 cells along row 12 (below the slam's
  box) and the remote blast reaches the sense block at row 10. A few
  hits per 9000 frames so far; ball deaths off the bomb are the limit.
* **Form 2 aim.** The bot walks to a cell from which a throw made on
  arrival meets the body's predicted position (`Boss.aimGoal`), and only
  trusts a prediction until the body is within 24 px of its waypoint (it
  then picks a random new one). With no such cell it waits inside the
  waypoints' box, away from the body. No throws during the hurt state
  (D2E7). With the remote, a missed throw lands as a remote bomb: the bot
  sets it off before lifting the next one (B does nothing while holding).
  Port scenario: 6/6 seeds beat form 2 in 5600-7900 frames; the whole
  5-8 fight in 27-35k frames (the 10:00 timer is 36000).
* **Without rewinds** (`SBM2_NOREWIND=1`, port scenario `5-8_full`, 3
  seeds): 0 deaths, the ending at frame 27244. What it took:
  * A thrown bomb that hits blows up at once where it is, while P1 is
    still locked by the throw (~12 frames): only throws whose bomb cell at
    the hit is outside P1's blast cross (up/down throws stay in P1's
    column; left/right ones arc a row or two up). After a throw, its line
    is danger for 45 frames.
  * B with a remote out also sets off a thrown bomb that has just landed
    and is not listed yet: no detonate (and no new lift) for 40 frames
    after a throw, none while holding, and no throw right after a press.
  * The body's 16 possible next paths are contact windows from when it can
    reach its waypoint (`Boss.windows`, 48 frames of them, every 8).
  * Frames per tile follow P1's real pace (~11, not 20, in 5-8).
  * A final guard drops any direction that steps into a cell burning or
    blasting within 6 frames.
* `Boss.read` (bot/boss.lua) lists objects whose contact code ran last
  frame; the first frame of a slam it lists none.
* The stage timer is 10:00 here (6:00 in 2-6).

### 7.5 End of the fight

`D338`: P1 becomes invulnerable. Then come 320 frames of explosions
(`D382`) and +`$320` to `ScoreHundreds`. After that, `D3DD` waits 128
frames, and `FinalBossEscape` (`D416`) plays 640 frames in which P1's
pad is driven by `BossForcedPad` (`$1C76` -> `$C3`, applied by CC:96BB).
Finally, `FinalBossClear` (CC:D57B) sets `GameModeFlags` `|= $4000` and
`BossStageClear` (`$001C70`) = `$FFFF`. The stage-end code at CC:2817
then leaves the stage, and `$1A` becomes `$60` (ending) **[probe]**:
1268 frames from the form 2 kill to `$1A` = `$60`.

### 7.6 Ending the fight from outside (assist)

Both recipes use the game's own hurt and defeat path. Apply them only
while `+$26` (`$001026`) = 0 and P1 is alive.

* **Form 1** (`$001000` is `C8D6`, `CAC4` or `CB56`): write `$001020` = 1
  and `$001024` = `$FFFF`. About 66 frames later HP reaches 0 and the
  state becomes `CC4B` **[probe]**.
* **Form 2** (`$001000` = `D139`): write `$001003` = `$D139`,
  `$001005` = `$CC` (the return state), `$001000` = `$D2E7` (bank byte
  `$001002` stays `$CC`), `$001020` = 1, `$001024` = `$FFFF` and
  `$001026` = 0. HP reaches 0, then come `D338`, `D382`, `D3DD`, `D416`
  and `D59A`, and finally `$1A` = `$60` **[probe]**. Writing HP alone does
  nothing in `D139`, because that state never tests HP.

## 8. Boss engine in general (all bosses)

Every boss runs on the boss engine of section 7.1 (objects at
`$001000-$0017FF`, x/y in `+$11`/`+$14`, HP in `+$20`). Two shared routines
give the bot all it needs without knowing a boss's states:

* **Contact.** A killing object calls `BossContactP1` (CC:A538) with a box
  at `[$6D]`: four words, each `$1000` + an offset. P1 is caught when
  x + a < P1 x <= x + b − 1 and the same for y (`BoxHasP1` CC:A573,
  half-open). `BoxHasP1` is also called on its own with sight boxes that
  never kill (CC:9E5F), so only calls through `CC:A538` count.

  | box | dx | dy | used by |
  |---|---|---|---|
  | CC:9B4C | −32..+31 | −32..+55 | 1-8 sun body (CC:9AC7, 9B54, 9BDD, hurt) |
| CC:B66C | −32..+31 | −32..+31 | 3-8 body |
| CC:BC21 | −8..+7 | −8..+7 | 3-8 shots |
  | CC:A23F | −16..+15 | −16..+15 | `sub_CCA118` (CC:A1E0) |
  | CC:CA20 | −38..+37 | −48..+35 | 5-8 form 1 body |
  | CC:DC11 | −8..+7 | −8..+7 | 5-8 balls |

* **Damage.** A hurtable object calls `BossFlameSense` (CC:A266) with a
  list of (dx, dy) sense points at `[$70]` (ended by `$8000`). A point on
  a flame tile (`MapTileAtXY` = `$01`) sets `+$24` (hit). A point on a
  bomb tile (`$43`) removes the bomb and gives it back to its owner
  (`BossEatBomb` CC:A2C4), so a bomb must be set **outside** the sense
  points with its flame reaching in. Nothing is sensed while the hurt
  timer `+$26` runs.
* Map cell of a point: col = (x + `StageOriginX`) >> 4, row =
  (y + `StageOriginY`) >> 4 (`MapTileAtXY` C0:BFE2).

* **Thrown bombs.** `BossBombObjHit` (CC:96D9) checks bomb objects
  (`+$7E` = `$0100`, list `$7E262A`) against a box at `[$6D]`: one with
  `+$52` bit 4 (thrown, docs/mechanics.md 10b) is a hit; bit 5 just
  removes it.

### 8.1 3-8 (stage `$37`): the bouncer

The stage's spawn list (C5:DB84 by stage) puts a type `$AC` object at
(400, 80). Its routine (C:EA4F) starts the boss engine with the setup
C:B33F (`Bouncer` in boss_bouncer.cpp). This is not the sun: the sun's code
(C:97F0, 9A85...) runs only on 1-8 (type `$AA`).

* HP 11 (`+$20` = `$0B`, set by the setup). The body is a picture in
  the scene buffer. It comes down from y −64 for `$180` frames while P1
  is frozen (C:B4E9).
* Sense points: CC:A31E (the sun's list), a 5×5 grid at x, y +
  {−32, −16, 0, 16, 32}. Any flame within two cells of the centre hurts
  it. Thrown bombs hit it in box CC:97D0.
* Body contact: box CC:B66C, −32..+31 on both axes.
* **Bounce** (C:B549): 0.5 px/frame on each axis. It turns back when x
  is below `$30` or from `$D1` on, and when y is below `$30` or from
  `$C1` on. After `$C0` frames it stops (random table CC:B674) and
  either:
  * lets out a **ring** of 8 shots (C:B6EF; speeds from table CC:E0EF,
    1.5 px/frame along the axes and about 1.03 / 1.13 px/frame per axis
    on the diagonals), or
  * lets out a **seeker** (C:B6A4).

  It then stands for `$80` frames (C:B76D).
* Shots (C:BC5C) fly straight until they leave the screen; contact box
  CC:BC21 (±8 px).
* A seeker (C:BB56) turns one step of 16 towards P1 every 16 frames for
  `$140` frames, then flies straight on. On a flame tile it bursts
  (C:BC03), which sets the body's chase timer `+$3C` to `$180`.
* **Chase** (C:B7E9): while `+$3C` is between `$40` and `$FF` the body
  steers at P1 (one step every 16 frames, speed by heading from table
  CC:E12F). At 0 it goes back to bouncing.
* Hurt (C:B940): the hurt flash, then back to bouncing (or the chase).
* HP 0: P1 is frozen (`PlayerCutsceneLock`). After `$140` frames of
  blasts the white-out runs, and `$140` frames later `BossStageClear`
  ends the stage.
* Its eye (C:BCB6) follows the body and only draws.

### 8.2 4-8 (stage `$47`): the robot

* One object at `$10C0`, state CC:C050, HP 8. Contact box CC:C339
  (±12 px).
* Every `$2A` frames it snaps to a 32 px grid and turns toward P1
  (`CCDF53` gives the angle; table CC:C4FA maps it to up/right/down/left,
  speeds CC:C4EA = 0.75 px/frame), so it moves two cells per step.
* **Damage**: only a flame on the cell under its centre (CC:C4B9 ->
  `MapTileAtXY`, then `BossEatBomb`). A bomb on that cell is swallowed.
  With the remote, the bot sets a bomb near it and fires when the centre
  cell is in the blast.
* Within ±32 px of P1 (sight box CC:C498) it drops a bomb of its own
  (child CC:C554) and waits `$80` frames.
  **[port probe]** (4-8_r44) The bomb is a boss child (`$1100`+, state
  CC:C596, x/y at `+$11`/`+$14`). It is **not on the map** while `+$34`
  counts down from `$80`. At 0 it writes `$43` at its cell and goes off the
  next frame. The flames cover the whole row (7+ cells). Modelling it as a
  bomb due in `+$34` frames made the bot flee more and die to the robot
  itself (3 of 4 scenarios worse), so the bot does not do this yet.

### 8.3 5-8 form 2 path

Form 2 (CC:D139) heads for waypoint `+$28 & 15` (table CC:D272) and picks
a new random one when it gets within box CC:D262 of it. The bot predicts
it straight to the waypoint.


### $A7 bomber (3-7) **[port probe]**

Harmless on contact (C5:D850 lists type $27 as never killing). It sends out
`$B0` **walking bombs**. These are enemy objects with the generic walker
fields: step `+$4A` (1 px/f), target cell `+$4C`, wait `+$4E`. They are also
harmless on contact (type $30 is in the same table) but blow up where they
stop. In 3-7_r51 one walked right to its target (11,12) and went off there.
Another shuttled between (6,11) and (6,12), its wait ran to 0, and it went
off: a blast of 4+ cells along row 12. The bot skips them (SAFE_TYPES), so
their blasts come unseen. Treating every `$B0` as a bomb due in 24 frames
with blast 5 did not help (4/8 seeds vs 5/8). The trigger (target reached?
wait expired?) needs pinning down before modelling.
