// Enemies: the walkers of worlds 1-5. An enemy is an Object (a 256-byte record) with a type, a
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

    EnemyType type() const { return EnemyType(uint8_t(uint8_t(r_->kind))); }
    uint16_t target_cell() const { return r_->target; }
    Heading heading() const { return Heading(r_->heading); }
    // (The heading is a set of bits: a record that never got one (0) counts as horizontal.)
    bool moves_horizontally() const { return uint16_t(heading()) < uint16_t(Heading::Down); }
    bool heads(Heading h) const { return r_->heading & uint16_t(h); }
    bool has(Move flag) const { return (move_flags() & flag) != Move::None; }
    bool moving() const { return has(Move::Moving); }

    // enemies.cpp: the entry points of the rest of the game.
    // Whether the screen is bright enough for the enemies to act (they freeze in fades).
    static bool awake_screen();
    // Run the type's routine (when the screen is bright enough).
    void dispatch() const;
    // What an enemy that behaves like `routine` does in a frame.
    void run(Routine routine) const;
    // How this type behaves.
    Routine routine() const;
    // The player touches a harmful enemy: a rider dismounts, a player with hearts loses
    // one and flashes, one without dies.
    static void touch_player(const player::Player &p);
    // The first harmful enemy whose cell is `cell` (the players are in the list too).
    static std::optional<Enemy> on_cell(uint16_t cell);
    // Whether this object is a harmful enemy standing on `cell`.
    bool hurts_on(uint16_t cell) const;
    // Whether its type is one of those that never hurt (a list of types).
    bool never_hurts() const;

    // Catch the first player standing on its cell (8 pixels each way): it rides the
    // object (`move` bit 14), stands still on its position, its pad cleared. True: it did. (The jump
    // pads and the carts, enemy_jump_pad.cpp.)
    bool catch_player() const;

    // enemy_walk.cpp: cells, neighbours and the walk from one cell to the next.
    // Another enemy stands in `cell` or heads for it (the lists ObjectCells and
    // ObjectTargetCells, from the first enemy on).
    static bool cell_taken(uint16_t cell);
    // Write the cells it stands in and heads for in the lists (nothing when it is hidden).
    void note_cells() const;
    // Note the graphics index of the cell it stands on (`place`; the original keeps it in
    // a scratch word too, where the next direction pick reads it).
    uint16_t note_gfx_cell() const;
    // Remember the four neighbour cells and their tiles (nothing at the top edge).
    void read_neighbours() const;
    // The tile of the neighbour in direction `h` (0-3: up, down, left, right), as read_neighbours() left it.
    uint16_t neighbour_tile(uint16_t h) const;
    // The index (0-3: up, down, left, right) of a heading in the direction picks.
    static uint16_t heading_index(Heading h);
    // Wait out the pause, then try a random direction. True: it set the target, heading and
    // step; start_move() sets it off.
    bool try_pick_direction() const;
    // The wait of the direction picks: a pause that is not over counts down. True: still waiting.
    bool count_down_wait() const;
    // Free the object's own entry in ObjectCells / ObjectTargetCells (its old target
    // must not block it), unless an earlier enemy heads for the cell that was tested last.
    void release_own_entry() const;
    // Try the heading with index `h` (0-3): false when its tile is a wall or bomb, or another enemy
    // is there; true: picked.
    bool pick_heading(uint16_t h) const;
    // ... the cell part, once the neighbour's `tile` let it.
    bool take_heading(uint16_t h) const;
    // Start the move: the speed in the direction of the heading.
    void start_move() const;
    // Set the speed along the heading, from Speed and SpeedFrac (the move flags stay).
    void set_velocity() const;
    // Aim at the next cell on, if it is free (true): that cell is the new target.
    bool try_continue() const;
    // Put the coordinate across the direction of movement on the middle of the cell.
    void keep_to_lane() const;
    // The head of the step routines: keeps to the lane, then looks at the target cell.
    Reach reach() const;
    // Stop, and stand on the centre of its cell (the fractions stay).
    void stop_on_cell_centre() const;
    // Stand on the centre of the cell and wait `rest` frames; `keep` is what stays of the move flags.
    void stop_for_a_while(Move keep, uint16_t rest) const;
    // One step of a move: stays in its lane and stops (waiting `rest` frames) in
    // front of a wall or bomb, or at the centre of a cell whose next cell is blocked.
    StepResult step_or_rest(uint16_t rest) const;
    StepResult move_step() const;
    // The same up to the target cell, where the move simply ends.
    StepResult finish_step() const;
    // The hurt check: a hurt enemy waits for its hurt animation to end (Frozen), then may start its
    // move again (Resumed).
    Resume hurt_check() const;
    // ... forgetting all but Moving and the type bit 14 of its move flags.
    void forget_hurt() const;
    // True: it is frozen by a hit; when the hurt animation is over it starts its move again.
    bool frozen_by_hurt() const;
    // Go on with the move, or look around and pick a direction.
    Walked walk() const;
    // Read the neighbours, pick a random direction and start the move. True: it set off.
    bool wander() const;
    // The generic walker: the flame check and the tick, then it goes on with a move or
    // waits and picks a new direction.
    Walked update_generic() const;

    // enemy_damage.cpp: flames, blows, hurt, dying and death.
    // A flame on the enemy's cell hurts it; a hurt enemy with no hit point left starts
    // dying.
    void flame_check() const;
    // The flame check and the tick every walker type starts its frame with.
    void flame_and_tick() const;
    // What every enemy does each frame: the hurt timer, the movement, the platform drift,
    // the flash, and the tile it stands on.
    void common_tick() const;
    // Hurt: it stops and plays the hurt animation (a carrier lets go first).
    void hurt() const;
    // ... the stop and the hurt animation alone.
    void freeze_hurt() const;
    // A blast hits it: a Shooter or Teleporter is stunned, any other enemy is hurt.
    void struck() const;
    // Stunned (unless it is a mount, stunned already or busy): it stops, and flashes in
    // the stun animation until something lets it go.
    void stun() const;
    // Hit (unless immune, or a carrier busy carrying): hurt, and one hit point fewer; the
    // last one starts its dying.
    void take_hit() const;
    // A carrier lets go of what it carries and faces its way again.
    void let_go() const;
    // A carrier drops what it carries: a free object (a thrown bomb) appears at its position,
    // one row up (nothing happens when no object slot is free).
    void drop_carried() const;
    // The dropped object takes the carrier's heading and the graphics rows of that heading.
    void copy_carried_tiles(const Object &dropped) const;
    // What it carries becomes a free object (a thrown bomb) one row up, heading
    // `heading`, with the graphics rows of `tiles` for that heading.
    void release_carried(uint16_t heading, uint32_t tiles) const;
    // The hurt animation is over: the walking animation again.
    void recover() const;
    // The last hit point is gone: flashing, then the timer ends it.
    void start_dying() const;
    // The animation timer ran out: what happens next depends on the animation flags.
    void timer_done() const;
    // The enemy falls apart: score, or (a shooter or teleporter) its cell goes back to
    // what it was.
    void die() const;
    // The last animation of the death.
    void start_death_animation() const;
    // The flashing is over: a blast-type effect hands the stage a signal; any other
    // enemy bursts (sound, burst animation).
    void end_dying() const;

    // enemy_sight.cpp: looking for the player.
    // Walk cell by cell from the enemy towards the player's cell along
    // a row or column, up to `range` steps; solid tiles and bombs stop it unless `through_walls`.
    // Note::Target: a sighting makes the next cell towards the player the target.
    std::optional<Sight> look_along(Axis axis, Note note, uint16_t range, bool through_walls) const;
    // The player is in the same 8-pixel row or column band: look along it (it notes
    // the target).
    std::optional<Sight> look_for_player(uint16_t range, bool through_walls, Note note = Note::Heading) const;
    // The same for a look of `range` cells that walls and bombs stop; the stage's sight words (range,
    // through walls) are set first, and the looks that set them leave them there.
    std::optional<Sight> look_around(uint16_t range) const;
    // Look 8 cells through walls and bombs (it sets the stage's sight words so first).
    bool look_through_walls() const;
    // The aim of a chaser: the low nibble of `chase` holds the directions the player is in, as Heading
    // bits (both an x and a y bit when it is diagonal).
    // Work out the aim from the positions (8-pixel resolution).
    void aim_at_player() const;

    // enemy_chase.cpp: the chase.
    // Start a leg towards the player along the axis it is further away on (ties:
    // horizontal); an aim with one axis starts along that one.
    void start_leg() const;
    // Start a leg to the right or left / down or up: stop, speed from the record,
    // one cell step, target and heading from the aim.
    void start_leg_horizontal() const;
    void start_leg_vertical() const;
    // The detour of a chaser: `row_side` / `column_side` say which side it turns to on the row /
    // column axis (0: right / down, 1: left / up); a chaser prefers to turn back on the axis it
    // is moving on and picks a random side on the other. `detour_legs` counts the legs it may still go.
    // Choose the sides from the heading and the random word.
    void choose_detour_sides() const;
    // Head along the row (right or left) / the column (down or up), one cell.
    void turn_to(Axis axis) const;
    // At a cell centre: turn to the side that is free (the first side the heading
    // prefers, then the other). False: both are blocked.
    bool turn_aside() const;
    // The first move of a detour: aside along the other axis when that is free.
    void first_detour_move() const;
    // Start a detour.
    void start_detour() const;
    // One step of the detour. True: it is over (it stopped).
    bool detour_step() const;
    // The detour (started on the first call); when it is over the chase goes on.
    void detour() const;
    // One step of a chase leg: it stops (and detours) when blocked or when the player
    // has moved to another side.
    void chase_leg() const;
    // The chaser's frame: finish the step, then detour or start a leg and take a step.
    void chase_update() const;
    // Whether it chases (`chase` bit 7).
    bool chasing() const;
    // It chases from now on.
    void chase_for_good() const;
    // A walker that is a chaser from its first move on (`chase` bits 6-7), then a step of the walk.
    void walk_then_chase() const;
    // Show the animation of its heading when the heading changed since it
    // last looked (`facing_shown`); the action starts over (unless Action::Keep).
    enum class Action { Restart, Keep };
    void face_heading(const HeadingAnims &anims, Action action = Action::Restart) const;

    // Shared by the machines, the mounts, the hunters and the moving bombs (enemy_shared.cpp).
    // The first player within `cells` cells that way, nothing between.
    bool player_ahead(Heading heading, int cells) const;
    // Shared by the machines, the mounts and the moving bombs.
    // A new object at its position, in its palette, starting to move.
    std::optional<Object> launch(uint16_t kind) const;
    // On the centre of its cell, showing `anim` from its start.
    void pose_on_centre(uint16_t anim) const;
    // The animation starts over.
    void restart_animation() const;
    // Move, drift and note the tile: a machine's frame has no hurt timer or flash.
    void move_and_tile() const;

    Move move_flags() const { return Move(r_->move); }
    void set_move_flags(Move f) const { r_->move = uint16_t(f); }
};

// The per-frame update of every live object from the first enemy on: non-enemies, then
// the awake enemies' AI and cell notes, then everyone's animation, wrap and timer.
void update_objects();

}  // namespace enemy
