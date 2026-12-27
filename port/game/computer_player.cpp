// The players the game plays itself: see computer_player.hpp.
#include "computer_player.hpp"

#include "objects.hpp"
#include "random.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The players the game plays itself (computer_player.cpp), by their level: frames on one cell before the route
// is given up, frames a bomb is held up, how near a rival it walks to, how near one may be for a bomb.
inline uint16_t ai_patience(uint16_t level) { return wram::rom16(data::at(data::Name::ComputerPatience) + uint16_t(level * 2u)); }
inline uint16_t ai_holds_bomb(uint16_t level) { return wram::rom16(data::at(data::Name::ComputerHoldsBomb) + uint16_t(level * 2u)); }
inline uint16_t ai_closes_in_to(uint16_t level) { return wram::rom16(data::at(data::Name::ComputerClosesInTo) + uint16_t(level * 2u)); }
inline uint16_t ai_bombs_within(uint16_t level) { return wram::rom16(data::at(data::Name::ComputerBombsWithin) + uint16_t(level * 2u)); }
// ... by its speed: how near the middle of a cell it turns.
inline uint16_t ai_turns_within(uint16_t speed) { return wram::rom16(data::at(data::Name::CentreTolerances) + speed * 2u); }
// ... by an even random number below 32: a way, the step to the cell there, and how many cells to go.
inline uint16_t ai_random_way(uint16_t random) { return wram::rom16(data::at(data::Name::ComputerRandomWay) + random); }
inline uint16_t ai_random_step(uint16_t random) { return wram::rom16(data::at(data::Name::ComputerRandomStep) + random); }
inline uint16_t ai_walk(uint16_t random) { return wram::rom16(data::at(data::Name::ComputerWalk) + random); }
inline uint16_t ai_short_walk(uint16_t random) { return wram::rom16(data::at(data::Name::ComputerShortWalk) + random); }
}  // namespace rom

namespace player {
namespace {


constexpr uint16_t kColumn = 2, kRow = 0x80, kMapEnd = 0x2000;
// The original keeps the tolerance for a cell's centre and other things here; the step of the last kick lies in
// the same place, which bombs on the move read.

// Fields of a computer player.
constexpr uint16_t kBombPause = 0x80;
constexpr uint16_t kBombButton = 0x0080, kJumpButton = 0x4000;   // Pad

// Plan
constexpr uint16_t kHasRoute = 0x8000, kFlees = 0x4000;
constexpr uint16_t kNoPlan = uint16_t(~(kHasRoute | kFlees));

constexpr uint16_t kStageWithShortWalks = 5;

uint16_t step_along(uint16_t direction) {
    return direction == heading::Right  ? kColumn
           : direction == heading::Left ? uint16_t(-kColumn)
           : direction == heading::Down ? kRow
                                        : uint16_t(-kRow);
}

// A step up may leave the map; the other ways a wall comes first.
bool off_the_map(uint16_t direction, uint16_t cell) { return direction == heading::Up && cell >= kMapEnd; }

bool blast_reaches(uint16_t cell) { return cells::blast(cell); }

// Nobody walks through a bomb, a flame or a wall.
bool is_shut(uint16_t tile) { return tile == tile::BombTicking || tile == tile::Flame || (tile & tile::Solid); }

uint16_t distance(uint16_t a, uint16_t b) {
    const uint16_t d = uint16_t(a - b);
    return d & 0x8000 ? uint16_t(-d) : d;
}

bool is_out(const Player &p) { return p->state & state::Dying; }

}  // namespace

// The way it goes, step by step.
class ComputerPlayer::Route {
public:
    static constexpr uint16_t kEnd = 0xFFFF;

    explicit Route(int player) : steps_(g_state->computers.routes[player]) {}
    uint16_t &direction(int step) const { return steps_[step].way; }
    uint16_t &cells(int step) const { return steps_[step].cells; }
    void end_at(int step) const { direction(step) = kEnd; }
    void set(int step, uint16_t way, uint16_t count) const { steps_[step] = {way, count}; }

private:
    RouteStep *steps_;
};

ComputerPlayer::Route ComputerPlayer::route() const { return Route(number()); }

void ComputerPlayer::begin(uint16_t plan) const {
    r_->plan = plan;
    r_->step_frames = 0;
}

void ComputerPlayer::drop_plan() const {
    r_->plan &= kNoPlan;
    route().end_at(0);
}

// C0:C628  (Pressed anew, whether it was held or not.)
void ComputerPlayer::press_jump() const {
    r_->pad |= kJumpButton;
    r_->control &= uint16_t(~ctrl::JumpHeld);
}

// C0:CCE6  With a bomb in its hands, or on a cell that takes none, it does not.
void ComputerPlayer::press_bomb() const {
    if (r_->status & status::CarriesBomb) return;
    if (cells::tile(r_->cell) == cell_item::Special) return;
    r_->pad |= kBombButton;
    r_->control &= uint16_t(~ctrl::BombHeld);
    if (!r_->kit.gloves) r_->since_bomb = 0;
}

// C0:CD2C  The cell before it, the way it presses.
uint16_t ComputerPlayer::cell_ahead() const {
    const uint16_t held = r_->pad;
    uint16_t step = kRow;
    for (uint16_t way : {heading::Left, heading::Right, heading::Up})
        if (held & way) {
            step = step_along(way);
            break;
        }
    r_->step_ahead = step;
    return uint16_t(r_->cell + step);
}

bool ComputerPlayer::in_danger() const { return blast_reaches(r_->cell); }

void ComputerPlayer::think() const {
    const uint16_t is = r_->state;
    if (!(is & state::Live) || (is & state::Dying) || (r_->status & status::Stunned) || !(r_->flags & flag::Computer)) return;
    give_up_if_stuck();
    make_plan();
    look_out();
    doubt_route();
    follow_route();
    use_bombs();
    jump_at_walls();
}

// C1:06D8  Too long on one cell: the route leads nowhere.
void ComputerPlayer::give_up_if_stuck() const {
    if (r_->cell != r_->stuck_cell) {
        r_->stuck_cell = r_->cell;
        r_->stuck_frames = 0;
        return;
    }
    if (++r_->stuck_frames <= rom::ai_patience(r_->computer_level)) return;
    r_->stuck_frames = 0;
    drop_plan();
}

// ---- where to go ----

// C0:CE32  One look a frame: for soft blocks, items, a rival; if there is nothing it goes anywhere.
void ComputerPlayer::make_plan() const {
    if (r_->plan & kHasRoute) return;
    Object(ptr()).update_tile();
    r_->counted_cell = r_->cell;
    enum Look : uint16_t { Nothing, Rival, Item, Block };
    const Look look = Look(g_state->frame.shown & 3);
    switch (look) {
    case Nothing: return;
    case Block: go_for(tile::SoftBlock); break;
    case Item: go_for(tile::Item); break;
    case Rival:
        choose_rival();
        go_for_rival();
        break;
    }
    if (!(r_->plan & kHasRoute)) wander();
}

// C0:D112, D0E7  The first way, straight from its cell, on which there is such a tile and nothing in between.
void ComputerPlayer::go_for(uint16_t wanted) const {
    for (uint16_t way : {heading::Down, heading::Up, heading::Left, heading::Right}) {
        uint16_t cell = r_->cell, between = 0;
        bool found = false;
        for (;; between++) {
            cell += step_along(way);
            if (off_the_map(way, cell)) break;
            const uint16_t tile = cells::tile(cell);
            found = tile == wanted;
            if (found || tile == tile::BombTicking || (tile & tile::Solid)) break;
        }
        if (!found) continue;
        route().direction(0) = way;
        if (wanted == tile::SoftBlock && !between) return;   // (it stands before the block already)
        route().cells(0) = between + 1;
        // (The original forgets to end the route to a block: what was left of the last one follows.)
        if (wanted != tile::SoftBlock) route().end_at(1);
        begin(kHasRoute);
        return;
    }
}

// C0:CF7C-D093  Everybody has an order of its own.
void ComputerPlayer::choose_rival() const {
    static constexpr uint8_t kOrder[kPlayers][kPlayers - 1] = {{2, 1, 3}, {3, 0, 2}, {0, 3, 1}, {1, 2, 0}};
    r_->rival = 0;
    for (uint8_t n : kOrder[number()])
        if (!is_out(numbered(n))) {
            r_->rival = numbered(n).ptr();
            return;
        }
}

// C0:CE91  It closes in until it is near enough, more or less.
void ComputerPlayer::go_for_rival() const {
    constexpr uint16_t kCells = 4;
    if (!r_->rival) return;
    const Player rival(r_->rival);
    const uint16_t near = rom::ai_closes_in_to(r_->computer_level);
    struct Axis { ObjectRecord::Word position; uint16_t back, ahead; };
    for (const Axis &axis : {Axis{&ObjectRecord::x, heading::Left, heading::Right}, Axis{&ObjectRecord::y, heading::Up, heading::Down}}) {
        const uint16_t from = r_->*axis.position, to = rival->*axis.position;
        const bool is_ahead = uint16_t(from - to) & 0x8000;
        const uint16_t way = is_ahead ? axis.ahead : axis.back;
        g_state->objects.last_step = step_along(way);
        // (A slip of the original: ahead of it, it compares the step to the next cell, not the distance. So it
        // never comes nearer to the right, and always goes down.)
        if ((is_ahead ? step_along(way) : distance(from, to)) < near) continue;
        route().set(0, way, kCells);
        route().end_at(1);
        r_->plan = kHasRoute;
        return;
    }
}

// C0:D441
void ComputerPlayer::wander() const {
    constexpr uint16_t kRandomMask = 0x1E, kPause = 0x10;
    core::Random::next_frame();
    const uint16_t by_chance = g_state->random.numbers[0] & kRandomMask;
    if (cells::tile(uint16_t(r_->cell + rom::ai_random_step(by_chance))) & tile::Solid) {   // C0:D4BB
        r_->pad &= uint16_t(~heading::Any);
        r_->plan &= kNoPlan;
        route().set(0, 0, kPause);
    } else {
        const uint16_t length = g_state->random.numbers[1] & kRandomMask;
        const bool short_walks = g_state->stage.number == kStageWithShortWalks;
        route().set(0, rom::ai_random_way(by_chance), short_walks ? rom::ai_short_walk(length) : rom::ai_walk(length));
    }
    route().end_at(1);
    begin(r_->plan | kHasRoute);
}

// ---- out of the reach of the bombs ----

// The nearest cell out of reach, straight along one way or round the first corner on it.
struct ComputerPlayer::WayOut {
    bool found = false;
    uint16_t direction = 0, cells = 0;
    uint16_t then = 0;                            // round the corner, 0: straight on
};

// C1:7CA9, 7D5B, 7E08, 7EB5
ComputerPlayer::WayOut ComputerPlayer::way_out(uint16_t direction) const {
    const bool along_x = direction == heading::Right || direction == heading::Left;
    const uint16_t corners[2] = {along_x ? heading::Up : heading::Left, along_x ? heading::Down : heading::Right};
    WayOut way;
    way.direction = direction;
    for (uint16_t cell = r_->cell;;) {
        cell += step_along(direction);
        if (off_the_map(direction, cell)) return way;
        const uint16_t tile = cells::tile(cell);
        if (tile == cell_item::Special || is_shut(tile)) return way;
        way.cells++;
        way.found = !blast_reaches(cell);
        if (way.found) return way;
        for (uint16_t corner : corners) {
            const uint16_t beside = uint16_t(cell + step_along(corner));
            if (is_shut(cells::tile(beside)) || blast_reaches(beside)) continue;
            way.found = true;
            way.then = corner;
            return way;
        }
    }
}

// C0:C990
void ComputerPlayer::look_out() const {
    if (!(r_->plan & kFlees) && in_danger()) flee();
}

// C0:C9A8  Of right and left, and of down and up, the original takes the longer way out (it compares the wrong
// way round); of these two the shorter one, and up or down only when that is really shorter.
void ComputerPlayer::flee() const {
    const auto longer = [](const WayOut &a, const WayOut &b) { return !b.found || (a.found && a.cells >= b.cells) ? a : b; };
    const WayOut across = longer(way_out(heading::Right), way_out(heading::Left));
    const WayOut along = longer(way_out(heading::Down), way_out(heading::Up));
    if (!across.found && !along.found) {
        wait_or_jump();
        return;
    }
    begin(r_->plan | kHasRoute | kFlees);
    // C0:CA26 leaves the choice between up and down where the last kick's step lies.
    constexpr uint16_t kChoseDown = 4, kChoseUp = 8;
    g_state->objects.last_step = !along.found ? uint16_t(0) : along.direction == heading::Down ? kChoseDown : kChoseUp;

    const WayOut way = along.found && (!across.found || along.cells < across.cells) ? along : across;
    route().set(0, way.direction, way.cells);
    if (way.then) route().set(1, way.then, 1);
    route().end_at(way.then ? 2 : 1);
}

// C0:CBCC, CBF2  No way out: into a hole, a pipe or a teleport beside it, or it jumps and waits.
void ComputerPlayer::wait_or_jump() const {
    constexpr uint16_t kHole = 0x55, kPipeMouth = 0x49, kTeleport = 0x50, kLongWait = 0x0FFF;
    for (uint16_t way : {heading::Right, heading::Left, heading::Up, heading::Down}) {
        const uint16_t tile = cells::tile(uint16_t(r_->cell + step_along(way)));
        if (tile != kHole && tile != kPipeMouth && tile != kTeleport) continue;
        // (A slip of the original: for this one it goes right, wherever it is.)
        route().set(0, tile == kHole ? heading::Right : way, 1);
        route().end_at(1);
        r_->plan |= kHasRoute | kFlees;
        return;
    }
    press_jump();
    r_->plan |= kHasRoute | kFlees;
    if (route().direction(0)) route().set(0, 0, kLongWait);
}

// ---- along the route ----

// C0:CC97  When it stands about it looks out for bombs again; when a step takes too long it thinks of another.
void ComputerPlayer::doubt_route() const {
    constexpr uint16_t kTooLong = 0x10;
    if (!(r_->pad & heading::Any)) {
        if (in_danger()) flee();
        return;
    }
    if (r_->step_frames < kTooLong) return;
    drop_plan();
    bomb_block_ahead();
    if (g_state->frame.shown & 3) wander();
}

// C0:CCCC
void ComputerPlayer::bomb_block_ahead() const {
    if (cells::tile(cell_ahead()) == tile::SoftBlock) press_bomb();
}

// C0:CD53
void ComputerPlayer::follow_route() const {
    const Route route = this->route();
    int step = 0;
    while (!(route.direction(step) & 0x8000) && !route.cells(step)) step++;
    if (route.direction(step) & 0x8000) {
        drop_plan();
        return;
    }
    r_->pad = (r_->pad & ~heading::Any) | route.direction(step);
    ++r_->step_frames;
    if (!(r_->plan & kFlees)) stop_before_danger(step);

    if (r_->cell == r_->counted_cell) return;
    const uint16_t tolerance = rom::ai_turns_within(r_->kit.level & 7);
    g_state->objects.last_step = tolerance;
    if (!Object(ptr()).near_cell_centre(tolerance)) return;
    r_->counted_cell = r_->cell;
    r_->step_frames = 0;
    if (route.cells(step)) --route.cells(step);
}

// C0:CDF1  It does not walk into a flame, a bomb or the reach of one.
void ComputerPlayer::stop_before_danger(int step) const {
    constexpr uint16_t kTolerance = 4;
    const uint16_t ahead = cell_ahead(), tile = cells::tile(ahead);
    if (tile != tile::Flame && tile != tile::BombTicking && !blast_reaches(ahead)) return;
    g_state->objects.last_step = kTolerance;
    if (!Object(ptr()).near_cell_centre(kTolerance)) return;
    r_->pad &= uint16_t(~heading::Any);
    // (The cells left become what is left on the pad: nothing, mostly, which ends the step.)
    route().cells(step) = r_->pad;
}

// ---- the buttons ----

// C0:C843, C86D  Now and then it puts a bomb down when somebody is near.
void ComputerPlayer::use_bombs() const {
    if (r_->status & status::CarriesBomb) {
        throw_bomb();
        return;
    }
    r_->holds_bomb = 0;
    if (r_->since_bomb < kBombPause) {
        ++r_->since_bomb;
        return;
    }
    const uint16_t reach = rom::ai_bombs_within(r_->computer_level);
    for (int n = 0; n < kPlayers; n++) {
        const Player other = numbered(uint8_t(n));
        if (n == number() || is_out(other)) continue;
        if (distance(r_->x, other->x) < reach && distance(r_->y, other->y) < reach) press_bomb();
    }
}

// C0:C63D  After a while it turns to somebody and lets go of the buttons.
void ComputerPlayer::throw_bomb() const {
    if (++r_->holds_bomb <= rom::ai_holds_bomb(r_->computer_level)) return;
    aim_at_rivals();
    r_->pad &= heading::Any;
    r_->holds_bomb = 0;
}

// C0:C66E  The last one in line with it that somebody plays.
void ComputerPlayer::aim_at_rivals() const {
    constexpr uint16_t kHalfCell = 0x00F8;
    for (int n = 0; n < kPlayers; n++) {
        const Player other = numbered(uint8_t(n));
        if (n == number() || is_out(other) || (other->flags & flag::Computer)) continue;
        const auto level = [&](ObjectRecord::Word at) { return (r_->*at & kHalfCell) == (other->*at & kHalfCell); };
        if (level(&ObjectRecord::x)) r_->pad = r_->y >= other->y ? heading::Up : heading::Down;
        else if (level(&ObjectRecord::y)) r_->pad = r_->x >= other->x ? heading::Left : heading::Right;
    }
}

// C0:C5DB  Every so often it tries to jump over the wall before it.
void ComputerPlayer::jump_at_walls() const {
    constexpr uint8_t kFrames = 0x40;
    if (++r_->kit.jump_pause < kFrames) {
        r_->pad &= uint16_t(~kJumpButton);
        return;
    }
    r_->kit.jump_pause = 0;
    if ((cells::tile(cell_ahead()) & tile::Solid) && !(r_->status & status::CarriesBomb)) press_jump();
}

}  // namespace player
