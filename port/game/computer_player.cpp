// The players the game plays itself: see computer_player.hpp.
#include "computer_player.hpp"

#include "objects.hpp"
#include "random.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The players the game plays itself (computer_player.cpp), by their level: frames on one cell before the route
// is given up, frames a bomb is held up, how near a rival it walks to, how near one may be for a bomb.
inline uint16_t ai_patience(uint16_t level) { return wram::rom16(0xC1CE02u + uint16_t(level * 2u)); }
inline uint16_t ai_holds_bomb(uint16_t level) { return wram::rom16(0xC1CDF0u + uint16_t(level * 2u)); }
inline uint16_t ai_closes_in_to(uint16_t level) { return wram::rom16(0xC1CE94u + uint16_t(level * 2u)); }
inline uint16_t ai_bombs_within(uint16_t level) { return wram::rom16(0xC1CEA6u + uint16_t(level * 2u)); }
// ... by its speed: how near the middle of a cell it turns.
inline uint16_t ai_turns_within(uint16_t speed) { return wram::rom16(0xC5D900u + speed * 2u); }
// ... by an even random number below 32: a way, the step to the cell there, and how many cells to go.
inline uint16_t ai_random_way(uint16_t random) { return wram::rom16(0xC1CE14u + random); }
inline uint16_t ai_random_step(uint16_t random) { return wram::rom16(0xC1CE34u + random); }
inline uint16_t ai_walk(uint16_t random) { return wram::rom16(0xC1CE54u + random); }
inline uint16_t ai_short_walk(uint16_t random) { return wram::rom16(0xC1CE74u + random); }
}  // namespace rom

namespace player {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kColumn = 2, kRow = 0x80, kMapEnd = 0x2000;
constexpr uint32_t kFrameRandom = 0x0400, kFrameRandom2 = 0x0402;
// The original keeps the tolerance for a cell's centre and other things here; the step of the last kick lies in
// the same place, which bombs on the move read.

// Fields of a computer player.
constexpr uint16_t kStuckCell = 0x38, kStuckFrames = 0xEC;   // how long it has been on that cell
constexpr uint16_t kLevel = 0xD2;                 // 0 - 8, 0 is the best
constexpr uint16_t kRival = 0xD4;                 // the player it goes for, 0: none
constexpr uint16_t kHoldsBomb = 0xD6;             // frames it has held up a bomb
constexpr uint16_t kSinceBomb = 0xD8;             // frames since it last placed a bomb, up to:
constexpr uint16_t kBombPause = 0x80;
constexpr uint16_t kStepAhead = 0xDA;
constexpr uint16_t kStepFrames = 0xDC;            // frames on this step of the route
constexpr uint16_t kCountedCell = 0xDE;           // the last cell of the route it has come to
constexpr uint16_t kJumpPause = 0xEE;             // byte
constexpr uint16_t kKeepsPause = 0xFE;            // byte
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

bool blast_reaches(uint16_t cell) { return wram::blast_map(cell); }

// Nobody walks through a bomb, a flame or a wall.
bool is_shut(uint16_t tile) { return tile == tile::BombTicking || tile == tile::Flame || (tile & tile::Solid); }

uint16_t distance(uint16_t a, uint16_t b) {
    const uint16_t d = uint16_t(a - b);
    return d & 0x8000 ? uint16_t(-d) : d;
}

bool is_out(const Player &p) { return p.u16(off::State) & state::Dying; }

}  // namespace

// The route: steps of two words, a direction (a heading bit, 0: wait) and the cells to go.
class ComputerPlayer::Route {
public:
    static constexpr uint16_t kEnd = 0xFFFF;
    static constexpr uint32_t kRoutes = 0x7E0500;

    explicit Route(int player) : base_(kRoutes + player * 0x100) {}
    wram::Ref<uint16_t> direction(int step) const { return wram::u16(base_ + 4 * step); }
    wram::Ref<uint16_t> cells(int step) const { return wram::u16(base_ + 4 * step + 2); }
    void end_at(int step) const { direction(step) = kEnd; }
    void set(int step, uint16_t way, uint16_t count) const {
        direction(step) = way;
        cells(step) = count;
    }

private:
    uint32_t base_;
};

ComputerPlayer::Route ComputerPlayer::route() const { return Route(number()); }

void ComputerPlayer::begin(uint16_t plan) const {
    u16(off::Plan) = plan;
    u16(kStepFrames) = 0;
}

void ComputerPlayer::drop_plan() const {
    u16(off::Plan) &= kNoPlan;
    route().end_at(0);
}

// C0:C628  (Pressed anew, whether it was held or not.)
void ComputerPlayer::press_jump() const {
    u16(off::Pad) |= kJumpButton;
    u16(off::Ctrl) &= uint16_t(~ctrl::JumpHeld);
}

// C0:CCE6  With a bomb in its hands, or on a cell that takes none, it does not.
void ComputerPlayer::press_bomb() const {
    if (u16(off::Status) & status::CarriesBomb) return;
    if (wram::tile(u16(off::Cell)) == cell_item::Special) return;
    u16(off::Pad) |= kBombButton;
    u16(off::Ctrl) &= uint16_t(~ctrl::BombHeld);
    if (!u8(kKeepsPause)) u16(kSinceBomb) = 0;
}

// C0:CD2C  The cell before it, the way it presses.
uint16_t ComputerPlayer::cell_ahead() const {
    const uint16_t held = u16(off::Pad);
    uint16_t step = kRow;
    for (uint16_t way : {heading::Left, heading::Right, heading::Up})
        if (held & way) {
            step = step_along(way);
            break;
        }
    u16(kStepAhead) = step;
    return uint16_t(u16(off::Cell) + step);
}

bool ComputerPlayer::in_danger() const { return blast_reaches(u16(off::Cell)); }

void ComputerPlayer::think() const {
    const uint16_t is = u16(off::State);
    if (!(is & state::Live) || (is & state::Dying) || (u16(off::Status) & status::Stunned) || !(u16(off::Flags) & flag::Computer)) return;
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
    if (u16(off::Cell) != u16(kStuckCell)) {
        u16(kStuckCell) = u16(off::Cell);
        u16(kStuckFrames) = 0;
        return;
    }
    if (++u16(kStuckFrames) <= rom::ai_patience(u16(kLevel))) return;
    u16(kStuckFrames) = 0;
    drop_plan();
}

// ---- where to go ----

// C0:CE32  One look a frame: for soft blocks, items, a rival; if there is nothing it goes anywhere.
void ComputerPlayer::make_plan() const {
    if (u16(off::Plan) & kHasRoute) return;
    Object(ptr()).update_tile();
    u16(kCountedCell) = u16(off::Cell);
    enum Look : uint16_t { Nothing, Rival, Item, Block };
    const Look look = Look(wram::u16(addr::NmiFrames) & 3);
    switch (look) {
    case Nothing: return;
    case Block: go_for(tile::SoftBlock); break;
    case Item: go_for(tile::Item); break;
    case Rival:
        choose_rival();
        go_for_rival();
        break;
    }
    if (!(u16(off::Plan) & kHasRoute)) wander();
}

// C0:D112, D0E7  The first way, straight from its cell, on which there is such a tile and nothing in between.
void ComputerPlayer::go_for(uint16_t wanted) const {
    for (uint16_t way : {heading::Down, heading::Up, heading::Left, heading::Right}) {
        uint16_t cell = u16(off::Cell), between = 0;
        bool found = false;
        for (;; between++) {
            cell += step_along(way);
            if (off_the_map(way, cell)) break;
            const uint16_t tile = wram::tile(cell);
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
    u16(kRival) = 0;
    for (uint8_t n : kOrder[number()])
        if (!is_out(numbered(n))) {
            u16(kRival) = numbered(n).ptr();
            return;
        }
}

// C0:CE91  It closes in until it is near enough, more or less.
void ComputerPlayer::go_for_rival() const {
    constexpr uint16_t kCells = 4;
    if (!u16(kRival)) return;
    const Player rival(u16(kRival));
    const uint16_t near = rom::ai_closes_in_to(u16(kLevel));
    struct Axis { uint16_t position, back, ahead; };
    for (const Axis &axis : {Axis{Object::X, heading::Left, heading::Right}, Axis{Object::Y, heading::Up, heading::Down}}) {
        const uint16_t from = u16(axis.position), to = rival.u16(axis.position);
        const bool is_ahead = uint16_t(from - to) & 0x8000;
        const uint16_t way = is_ahead ? axis.ahead : axis.back;
        wram::u16(wram::addr::LastStep) = step_along(way);
        // (A slip of the original: ahead of it, it compares the step to the next cell, not the distance. So it
        // never comes nearer to the right, and always goes down.)
        if ((is_ahead ? step_along(way) : distance(from, to)) < near) continue;
        route().set(0, way, kCells);
        route().end_at(1);
        u16(off::Plan) = kHasRoute;
        return;
    }
}

// C0:D441
void ComputerPlayer::wander() const {
    constexpr uint16_t kRandomMask = 0x1E, kPause = 0x10;
    core::Random::next_frame();
    const uint16_t by_chance = wram::u16(kFrameRandom) & kRandomMask;
    if (wram::tile(uint16_t(u16(off::Cell) + rom::ai_random_step(by_chance))) & tile::Solid) {   // C0:D4BB
        u16(off::Pad) &= uint16_t(~heading::Any);
        u16(off::Plan) &= kNoPlan;
        route().set(0, 0, kPause);
    } else {
        const uint16_t length = wram::u16(kFrameRandom2) & kRandomMask;
        const bool short_walks = wram::u16(addr::CurrentStage) == kStageWithShortWalks;
        route().set(0, rom::ai_random_way(by_chance), short_walks ? rom::ai_short_walk(length) : rom::ai_walk(length));
    }
    route().end_at(1);
    begin(u16(off::Plan) | kHasRoute);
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
    for (uint16_t cell = u16(off::Cell);;) {
        cell += step_along(direction);
        if (off_the_map(direction, cell)) return way;
        const uint16_t tile = wram::tile(cell);
        if (tile == cell_item::Special || is_shut(tile)) return way;
        way.cells++;
        way.found = !blast_reaches(cell);
        if (way.found) return way;
        for (uint16_t corner : corners) {
            const uint16_t beside = uint16_t(cell + step_along(corner));
            if (is_shut(wram::tile(beside)) || blast_reaches(beside)) continue;
            way.found = true;
            way.then = corner;
            return way;
        }
    }
}

// C0:C990
void ComputerPlayer::look_out() const {
    if (!(u16(off::Plan) & kFlees) && in_danger()) flee();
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
    begin(u16(off::Plan) | kHasRoute | kFlees);
    // C0:CA26 leaves the choice between up and down where the last kick's step lies.
    constexpr uint16_t kChoseDown = 4, kChoseUp = 8;
    wram::u16(wram::addr::LastStep) = !along.found ? uint16_t(0) : along.direction == heading::Down ? kChoseDown : kChoseUp;

    const WayOut way = along.found && (!across.found || along.cells < across.cells) ? along : across;
    route().set(0, way.direction, way.cells);
    if (way.then) route().set(1, way.then, 1);
    route().end_at(way.then ? 2 : 1);
}

// C0:CBCC, CBF2  No way out: into a hole, a pipe or a teleport beside it, or it jumps and waits.
void ComputerPlayer::wait_or_jump() const {
    constexpr uint16_t kHole = 0x55, kPipeMouth = 0x49, kTeleport = 0x50, kLongWait = 0x0FFF;
    for (uint16_t way : {heading::Right, heading::Left, heading::Up, heading::Down}) {
        const uint16_t tile = wram::tile(uint16_t(u16(off::Cell) + step_along(way)));
        if (tile != kHole && tile != kPipeMouth && tile != kTeleport) continue;
        // (A slip of the original: for this one it goes right, wherever it is.)
        route().set(0, tile == kHole ? heading::Right : way, 1);
        route().end_at(1);
        u16(off::Plan) |= kHasRoute | kFlees;
        return;
    }
    press_jump();
    u16(off::Plan) |= kHasRoute | kFlees;
    if (route().direction(0)) route().set(0, 0, kLongWait);
}

// ---- along the route ----

// C0:CC97  When it stands about it looks out for bombs again; when a step takes too long it thinks of another.
void ComputerPlayer::doubt_route() const {
    constexpr uint16_t kTooLong = 0x10;
    if (!(u16(off::Pad) & heading::Any)) {
        if (in_danger()) flee();
        return;
    }
    if (u16(kStepFrames) < kTooLong) return;
    drop_plan();
    bomb_block_ahead();
    if (wram::u16(addr::NmiFrames) & 3) wander();
}

// C0:CCCC
void ComputerPlayer::bomb_block_ahead() const {
    if (wram::tile(cell_ahead()) == tile::SoftBlock) press_bomb();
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
    u16(off::Pad) = (u16(off::Pad) & ~heading::Any) | route.direction(step);
    ++u16(kStepFrames);
    if (!(u16(off::Plan) & kFlees)) stop_before_danger(step);

    if (u16(off::Cell) == u16(kCountedCell)) return;
    const uint16_t tolerance = rom::ai_turns_within(u8(off::Level) & 7);
    wram::u16(wram::addr::LastStep) = tolerance;
    if (!Object(ptr()).near_cell_centre(tolerance)) return;
    u16(kCountedCell) = u16(off::Cell);
    u16(kStepFrames) = 0;
    if (route.cells(step)) --route.cells(step);
}

// C0:CDF1  It does not walk into a flame, a bomb or the reach of one.
void ComputerPlayer::stop_before_danger(int step) const {
    constexpr uint16_t kTolerance = 4;
    const uint16_t ahead = cell_ahead(), tile = wram::tile(ahead);
    if (tile != tile::Flame && tile != tile::BombTicking && !blast_reaches(ahead)) return;
    wram::u16(wram::addr::LastStep) = kTolerance;
    if (!Object(ptr()).near_cell_centre(kTolerance)) return;
    u16(off::Pad) &= uint16_t(~heading::Any);
    // (The cells left become what is left on the pad: nothing, mostly, which ends the step.)
    route().cells(step) = u16(off::Pad);
}

// ---- the buttons ----

// C0:C843, C86D  Now and then it puts a bomb down when somebody is near.
void ComputerPlayer::use_bombs() const {
    if (u16(off::Status) & status::CarriesBomb) {
        throw_bomb();
        return;
    }
    u16(kHoldsBomb) = 0;
    if (u16(kSinceBomb) < kBombPause) {
        ++u16(kSinceBomb);
        return;
    }
    const uint16_t reach = rom::ai_bombs_within(u16(kLevel));
    for (int n = 0; n < kPlayers; n++) {
        const Player other = numbered(uint8_t(n));
        if (n == number() || is_out(other)) continue;
        if (distance(u16(Object::X), other.u16(Object::X)) < reach && distance(u16(Object::Y), other.u16(Object::Y)) < reach) press_bomb();
    }
}

// C0:C63D  After a while it turns to somebody and lets go of the buttons.
void ComputerPlayer::throw_bomb() const {
    if (++u16(kHoldsBomb) <= rom::ai_holds_bomb(u16(kLevel))) return;
    aim_at_rivals();
    u16(off::Pad) &= heading::Any;
    u16(kHoldsBomb) = 0;
}

// C0:C66E  The last one in line with it that somebody plays.
void ComputerPlayer::aim_at_rivals() const {
    constexpr uint16_t kHalfCell = 0x00F8;
    for (int n = 0; n < kPlayers; n++) {
        const Player other = numbered(uint8_t(n));
        if (n == number() || is_out(other) || (other.u16(off::Flags) & flag::Computer)) continue;
        const auto level = [&](uint16_t at) { return (u16(at) & kHalfCell) == (other.u16(at) & kHalfCell); };
        if (level(Object::X)) u16(off::Pad) = u16(Object::Y) >= other.u16(Object::Y) ? heading::Up : heading::Down;
        else if (level(Object::Y)) u16(off::Pad) = u16(Object::X) >= other.u16(Object::X) ? heading::Left : heading::Right;
    }
}

// C0:C5DB  Every so often it tries to jump over the wall before it.
void ComputerPlayer::jump_at_walls() const {
    constexpr uint8_t kFrames = 0x40;
    if (++u8(kJumpPause) < kFrames) {
        u16(off::Pad) &= uint16_t(~kJumpButton);
        return;
    }
    u8(kJumpPause) = 0;
    if ((wram::tile(cell_ahead()) & tile::Solid) && !(u16(off::Status) & status::CarriesBomb)) press_jump();
}

}  // namespace player
