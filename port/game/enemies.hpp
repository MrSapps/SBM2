// Enemies: the walkers of worlds 1-5. An enemy is an Object (a 256-byte record in WRAM) with a type, a
// cell it stands in (Cell), a cell it heads for (target_cell) and a heading; the per-type AI moves it
// from cell centre to cell centre. Bosses are not here (boss.hpp).
//
// This header holds what every type shares: the walker core (enemy_walk.cpp), damage and death
// (enemy_damage.cpp), looking for the player (enemy_sight.cpp) and the chase (enemy_chase.cpp), and the
// entry points the rest of the game calls (enemies.cpp). Each family of types is a class derived from
// Enemy in its own header (enemy_puller.hpp, ...); Enemy::run() builds it from the record.
#pragma once
#include <cstdint>
#include <optional>

#include "enemy_types.hpp"
#include "objects.hpp"

namespace bombs { class Bomb; }
namespace player { class Player; }

namespace enemy {

class Enemy : public Object {
public:
    explicit Enemy(uint16_t p) : Object(p) {}

    EnemyType type() const { return EnemyType(uint8_t(u8(Kind))); }
    uint16_t target_cell() const { return u16(off_target); }
    Heading heading() const { return Heading(uint16_t(u16(off_heading))); }
    // (The heading is a set of bits: a record that never got one (0) counts as horizontal.)
    bool moves_horizontally() const { return uint16_t(heading()) < uint16_t(Heading::Down); }
    bool heads(Heading h) const { return uint16_t(u16(off_heading)) & uint16_t(h); }
    bool has(Move flag) const { return (move_flags() & flag) != Move::None; }
    bool moving() const { return has(Move::Moving); }

    // enemies.cpp: the entry points of the rest of the game.
    // C1:61E8  Whether the screen is bright enough for the enemies to act (they freeze in fades).
    static bool awake_screen();
    // C1:61E8  Run the type's routine (when the screen is bright enough).
    void dispatch() const;
    // Run the routine `routine` of the table C1:623E.
    void run(Routine routine) const;
    // C1:623E  The routine of this type (the table is indexed by the type's low 6 bits).
    uint32_t ai_routine() const;
    // C1:5518  The player touches a harmful enemy: a rider dismounts, a player with hearts loses
    // one and flashes, one without dies.
    static void touch_player(const player::Player &p);
    // C1:558E  The first harmful enemy whose cell is `cell` (the players are in the list too).
    static std::optional<Enemy> on_cell(uint16_t cell);
    // Whether this object is a harmful enemy standing on `cell`.
    bool hurts_on(uint16_t cell) const;
    // C1:5624  Whether its type is one of those that never hurt (the list C5:D850).
    bool never_hurts() const;

    // C1:9661  Catch the first player standing on its cell (8 pixels each way): it rides the
    // object (+$C0 bit 14), stands still on its position, its pad cleared. True: it did. (The jump
    // pads and the carts, enemy_jump_pad.cpp.)
    bool catch_player() const;

    // enemy_walk.cpp: cells, neighbours and the walk from one cell to the next.
    // C1:6554  Another enemy stands in `cell` or heads for it (the lists ObjectCells and
    // ObjectTargetCells, from the first enemy on).
    static bool cell_taken(uint16_t cell);
    // C1:64FE  Write the cells it stands in and heads for in the lists (nothing when it is hidden).
    void note_cells() const;
    // C1:6631  Note the graphics index of the cell it stands on (+$AA; the original leaves it in
    // $46 too, where the next direction pick reads it).
    uint16_t note_gfx_cell() const;
    // C1:6571  Remember the four neighbour cells and their tiles (nothing at the top edge).
    void read_neighbours() const;
    // The tile of the neighbour in direction `h` (0-3: up, down, left, right), as read_neighbours() left it.
    uint16_t neighbour_tile(uint16_t h) const;
    // The index (0-3: up, down, left, right) of a heading in the picks of C1:6466.
    static uint16_t heading_index(Heading h);
    // C1:6466  Wait out the pause, then try a random direction. True: it set the target, heading and
    // step; start_move() sets it off.
    bool try_pick_direction() const;
    // The wait of C1:6466 / 6751: a pause that is not over counts down. True: still waiting.
    bool count_down_wait() const;
    // C1:64D6  Free the object's own entry in ObjectCells / ObjectTargetCells (its old target
    // must not block it), unless an earlier enemy heads for the cell that was tested last.
    void release_own_entry() const;
    // Try the heading with index `h` (0-3): false when its tile is a wall or bomb, or another enemy
    // is there; true: picked.
    bool pick_heading(uint16_t h) const;
    // ... the cell part, once the neighbour's `tile` let it.
    bool take_heading(uint16_t h) const;
    // C1:63F6  Start the move: the speed in the direction of the heading.
    void start_move() const;
    // C1:640A  Set the speed along the heading, from Speed and SpeedFrac (the move flags stay).
    void set_velocity() const;
    // C1:63BB  Aim at the next cell on, if it is free (true): that cell is the new target.
    bool try_continue() const;
    // C1:77AD  Put the coordinate across the direction of movement on the middle of the cell.
    void keep_to_lane() const;
    // The head of the step routines: keeps to the lane, then looks at the target cell.
    Reach reach() const;
    // C1:C6CE  Stop, and stand on the centre of its cell (the fractions stay).
    void stop_on_cell_centre() const;
    // Stand on the centre of the cell and wait `rest` frames; `keep` is what stays of the move flags.
    void stop_for_a_while(Move keep, uint16_t rest) const;
    // C1:6366 / 83E0  One step of a move: stays in its lane and stops (waiting `rest` frames) in
    // front of a wall or bomb, or at the centre of a cell whose next cell is blocked.
    StepResult step_or_rest(uint16_t rest) const;
    StepResult move_step() const;
    // C1:6315  The same up to the target cell, where the move simply ends.
    StepResult finish_step() const;
    // The hurt check: a hurt enemy waits for its hurt animation to end (Frozen), then may start its
    // move again (Resumed).
    Resume hurt_check() const;
    // ... forgetting all but Moving and the type bit 14 of its move flags.
    void forget_hurt() const;
    // True: it is frozen by a hit; when the hurt animation is over it starts its move again.
    bool frozen_by_hurt() const;
    // C1:62F7  Go on with the move, or look around and pick a direction.
    Walked walk() const;
    // C1:6571 / 6466 / 63F6  Read the neighbours, pick a random direction and start the move. True: it set off.
    bool wander() const;
    // C1:62D7  The generic walker: the flame check and the tick, then it goes on with a move or
    // waits and picks a new direction.
    Walked update_generic() const;

    // enemy_damage.cpp: flames, blows, hurt, dying and death (C1:4ED5 - 5177).
    // C1:50A4  A flame on the enemy's cell hurts it; a hurt enemy with no hit point left starts
    // dying.
    void flame_check() const;
    // The flame check and the tick every walker type starts its frame with.
    void flame_and_tick() const;
    // C1:65D2  What every enemy does each frame: the hurt timer, the movement, the platform drift,
    // the flash, and the tile it stands on.
    void common_tick() const;
    // C1:5110  Hurt: it stops and plays the hurt animation (a carrier lets go first).
    void hurt() const;
    // C1:1F41  ... the stop and the hurt animation alone.
    void freeze_hurt() const;
    // C1:1E54  A blast hits it: a Shooter or Teleporter is stunned, any other enemy is hurt.
    void struck() const;
    // C1:1E6F  Stunned (unless it is a mount, stunned already or busy): it stops, and flashes in
    // the stun animation until something lets it go.
    void stun() const;
    // C1:1EE2  Hit (unless immune, or a carrier busy carrying): hurt, and one hit point fewer; the
    // last one starts its dying.
    void take_hit() const;
    // C1:5177  A carrier lets go of what it carries and faces its way again.
    void let_go() const;
    // C1:51BE  A carrier drops what it carries: a free object (type $F1) appears at its position,
    // one row up (nothing happens when no object slot is free).
    void drop_carried() const;
    // C1:525E  The dropped object takes the carrier's heading and the graphics rows of that heading.
    void copy_carried_tiles(const Object &dropped) const;
    // C1:51BE / 7011  What it carries becomes a free object (type $F1) one row up, heading
    // `heading`, with the graphics rows of `tiles` for that heading.
    void release_carried(uint16_t heading, uint32_t tiles) const;
    // C1:4F25  The hurt animation is over: the walking animation again.
    void recover() const;
    // C1:50EE  The last hit point is gone: flashing, then the timer ends it.
    void start_dying() const;
    // C1:4ED5  The animation timer ran out: what happens next depends on the animation flags.
    void timer_done() const;
    // C1:5028  The enemy falls apart: score, or (a shooter or teleporter) its cell goes back to
    // what it was.
    void die() const;
    // C1:4FFB  The last animation of the death.
    void start_death_animation() const;
    // C1:4F6A  The flashing is over: a blast-type effect hands the stage a signal; any other
    // enemy bursts (sound, burst animation).
    void end_dying() const;

    // enemy_sight.cpp: looking for the player.
    // C1:9325 / 937D / 93D2 / 942A  Walk cell by cell from the enemy towards the player's cell along
    // a row or column, up to `range` steps; solid tiles and bombs stop it unless `through_walls`.
    // Note::Target: a sighting makes the next cell towards the player the target.
    std::optional<Sight> look_along(Axis axis, Note note, uint16_t range, bool through_walls) const;
    // C1:8AF9  The player is in the same 8-pixel row or column band: look along it (C1:91D3 notes
    // the target).
    std::optional<Sight> look_for_player(uint16_t range, bool through_walls, Note note = Note::Heading) const;
    // The same for a look of `range` cells that walls and bombs stop; the stage's sight words (range,
    // through walls) are set first, and the looks that set them leave them there.
    std::optional<Sight> look_around(uint16_t range) const;
    // C1:8AEB  Look 8 cells through walls and bombs (it sets the stage's sight words so first).
    bool look_through_walls() const;
    // The aim of a chaser: the low nibble of +$D0 holds the directions the player is in, as Heading
    // bits (both an x and a y bit when it is diagonal).
    // C1:906D  Work out the aim from the positions (8-pixel resolution).
    void aim_at_player() const;

    // enemy_chase.cpp: the chase.
    // C1:8F58  Start a leg towards the player along the axis it is further away on (ties:
    // horizontal); an aim with one axis starts along that one.
    void start_leg() const;
    // C1:8FB3 / C1:9010  Start a leg to the right or left / down or up: stop, speed from the record,
    // one cell step, target and heading from the aim.
    void start_leg_horizontal() const;
    void start_leg_vertical() const;
    // The detour of a chaser (C1:8BA2-8E05): +$DC / +$DE say which side it turns to on the row /
    // column axis (0: right / down, 1: left / up); a chaser prefers to turn back on the axis it
    // is moving on and picks a random side on the other. +$CC counts the legs it may still go.
    // C1:8E05  Choose the sides from the heading and the random word.
    void choose_detour_sides() const;
    // C1:8DCF / C1:8D99  Head along the row (right or left) / the column (down or up), one cell.
    void turn_to(Axis axis) const;
    // C1:8C18  At a cell centre: turn to the side that is free (the first side the heading
    // prefers, then the other). False: both are blocked.
    bool turn_aside() const;
    // C1:8D29  The first move of a detour: aside along the other axis when that is free.
    void first_detour_move() const;
    // C1:8D0E  Start a detour.
    void start_detour() const;
    // C1:8BC1  One step of the detour. True: it is over (it stopped).
    bool detour_step() const;
    // C1:8BA2  The detour (started on the first call); when it is over the chase goes on.
    void detour() const;
    // C1:8EA9  One step of a chase leg: it stops (and detours) when blocked or when the player
    // has moved to another side.
    void chase_leg() const;
    // C1:8843  The chaser's frame: finish the step, then detour or start a leg and take a step.
    void chase_update() const;
    // Whether it chases (+$D0 bit 7).
    bool chasing() const;
    // It chases from now on.
    void chase_for_good() const;
    // A walker that is a chaser from its first move on (+$D0 bits 6-7), then a step of the walk.
    void walk_then_chase() const;
    // C1:8F11 / 8A48 / CB53  Show the animation of its heading when the heading changed since it
    // last looked (+$DA); the action starts over (not for C1:CB53).
    enum class Action { Restart, Keep };
    void face_heading(const HeadingAnims &anims, Action action = Action::Restart) const;

    // Shared by the machines, the mounts, the hunters and the moving bombs (enemy_shared.cpp).
    // C1:BCC1 / BCF8 / BC4E / BC85  The first player within `cells` cells that way, nothing between.
    bool player_ahead(Heading heading, int cells) const;
    // Shared by the machines, the mounts and the moving bombs.
    // A new object at its position, in its palette, starting to move (C1:C790, C1D1).
    std::optional<Object> launch(uint16_t kind) const;
    // On the centre of its cell, showing `anim` from its start.
    void pose_on_centre(uint16_t anim) const;
    // C1:9C53  The animation starts over.
    void restart_animation() const;
    // Move, drift and note the tile: a machine's frame has no hurt timer or flash.
    void move_and_tile() const;

    // Fields of the record (beyond the Object ones).
    static constexpr uint16_t off_speed = 0x46;          // whole pixels per frame
    static constexpr uint16_t off_speed_frac = 0x48;
    static constexpr uint16_t off_step = 0x4A;           // the cell offset of one step on the heading
    static constexpr uint16_t off_target = 0x4C;         // the cell it heads for
    static constexpr uint16_t off_wait = 0x4E;           // frames to stand still before the next move
    static constexpr uint16_t off_kind = 0x44;           // index of the kind in the score / animation tables
    static constexpr uint16_t off_action = 0x50;         // what the type is busy with (0 = nothing)
    static constexpr uint16_t off_heading = 0x6C;
    static constexpr uint16_t off_move = 0xC0;

    Move move_flags() const { return Move(uint16_t(u16(off_move))); }
    void set_move_flags(Move f) const { u16(off_move) = uint16_t(f); }
};

// C1:52C5  The per-frame update of every live object from the first enemy on: non-enemies, then
// the awake enemies' AI and cell notes, then everyone's animation, wrap and timer.
void update_objects();

}  // namespace enemy
