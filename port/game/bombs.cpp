// Bombs and blasts: see bombs.hpp.
#include "bombs.hpp"

#include <utility>

#include "items.hpp"
#include "magnet.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A bomb's animation: the frame table for an animation set (0-$1F), or the alternate one.
inline uint32_t bomb_anim_table(uint16_t set) { return wram::rom24(data::at(data::Name::BombAnimTable) + set * 4u); }
constexpr data::Ref kBombAnimAlt = data::Name::BombAnimAlt;
inline uint16_t anim_frame(uint32_t table, uint8_t frame) { return wram::rom16(table + frame * 2u); }
// Frames a blast animation step lasts ($FF ends it).
inline uint8_t blast_step_length(uint8_t step) { return wram::rom8(data::at(data::Name::BombsBlastStepLength) + step); }
constexpr uint8_t kBlastEnd = 0xFF;
// Flame graphics: per segment type a table of graphics codes, indexed by 2 * blast step.
inline uint16_t flame_table(uint16_t segment) { return wram::rom16(data::at(data::Name::BombsFlameTable) + uint16_t(segment * 2u)); }   // (the index is a word that wraps)
inline uint16_t flame_gfx(uint16_t table, uint16_t step_offset) {
    return wram::rom16(0xC50000u + table + step_offset);   // ([dp],y: the add carries into the bank)
}
// Stage 5: cells whose flame plays a note ($FFFF ends the list).
inline uint16_t stage5_note_cell(uint16_t i) { return wram::rom16(data::at(data::Name::BombsStage5NoteCell) + i * 2u); }
}  // namespace rom

namespace bombs {
namespace {

constexpr uint16_t kWrappedAboveMap = 0x2000;     // a cell offset at or above this left the map's top
constexpr uint16_t kNoteStage = 5;                // the stage whose special cells play notes

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }

// The four sides, in the order a blast resolves them.
struct SideInfo {
    Side side;
    Side opposite;
    uint16_t push_dir;        // the numbering PushBlockStart uses: 0 right, 1 left, 2 down, 3 up
    uint16_t step;            // cell offset of one step
};
constexpr SideInfo kSideInfo[] = {   // in Side order
    {Side::Up, Side::Down, 3, 0xFF80},
    {Side::Down, Side::Up, 2, 0x0080},
    {Side::Left, Side::Right, 1, 0xFFFE},
    {Side::Right, Side::Left, 0, 0x0002},
};
const SideInfo &info_of(Side s) { return kSideInfo[int(s)]; }

// The cell a bomb stands on, drawn into BlastMap together with what its flames reach.
constexpr uint16_t kReached = 0xFFFF;

// Stage 5 plays a note while a flame crosses a special floor cell.

}  // namespace

std::optional<Bomb> Bomb::allocate() {
    for (int i = 0; i < kSlots; i++)
        if (!slot(i).live()) return slot(i);
    return std::nullopt;
}

void detonate_oldest(uint8_t owner) {
    constexpr uint8_t kRemoteFuse = 2;
    Bomb candidates[kSlots];
    int count = 0;
    for (int i = 0; auto bomb = listed(i); i++) {
        if ((bomb->state() & state::Exploding) || !(bomb->state() & state::Held) || bomb->owner() != owner) continue;
        // The lowest serial comes first; the others stay in no particular order.
        candidates[count] = *bomb;
        if (count > 0 && bomb->serial() < candidates[0].serial()) std::swap(candidates[0], candidates[count]);
        if (++count == kSlots) break;
    }
    if (!count) return;
    // One a magnet holds is passed over, unless there are only such.
    Bomb next = candidates[0];
    for (int i = 0; i < count; i++)
        if (!(candidates[i].state() & state::Frozen)) { next = candidates[i]; break; }
    next.fuse() = kRemoteFuse;
    next.state() |= state::TicksAlways;
}

std::optional<Bomb> listed(int i) {
    const uint16_t id = g_state->bombs.list[i];
    if (id == 0xFFFF) return std::nullopt;
    return Bomb(id);
}

// ---------------------------------------------------------------------------------------------
// The bomb list

void rebuild_list() {
    int n = 0;
    for (int i = 0; i < kSlots; i++)
        if (Bomb::slot(i).live()) g_state->bombs.list[n++] = Bomb::slot(i).ptr();
    g_state->bombs.list[n] = 0xFFFF;
}

namespace {

// C0:DF30  Battle-style upkeep: a bomb on a belt cell that is not about to go off slides away.
void bombs_on_belts() {
    rebuild_list();
    for (int i = 0; auto b = listed(i); i++) {
        if (!b->ticking()) continue;
        bool about_to_go_off = !b->held() && b->fuse() == 1;
        if (about_to_go_off) continue;
        uint16_t floor = cells::under(b->cell()) & tile::TypeMask;
        if (floor >= cell_item::BeltFirst && floor < cell_item::BeltEnd) thrown::Thrown::slide_from(*b);
    }
}

}  // namespace

bool update_all() {
    if (g_state->frame.shown & 1) return false;     // every other frame
    if (g_state->stage.belts_run & 0x8000) bombs_on_belts();
    else rebuild_list();
    for (int i = 0; auto b = listed(i); i++) {
        if (b->state() & state::Exploding) {
            b->blast_tick();
        } else {
            b->update();
            if (b->state() & state::Exploding) break;   // one explosion per update
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// One bomb

bool Bomb::fuse_waits() const {
    return held() || (!(state() & state::TicksInPause) && (g_state->mode.flags & game_mode::BombsWait));
}

void Bomb::update() const {
    if (state() & state::Frozen) return;
    bool flame_on_cell = cells::tile(cell()) == tile::Flame ||
                         (!in_battle() && cells::under(cell()) == cell_item::Fire);
    if (!flame_on_cell && !fuse_waits()) {
        uint8_t left = fuse() - 1;
        if (left) fuse() = left;
        else flame_on_cell = true;                  // the fuse ran out
    }
    if (flame_on_cell) {
        player::Player::owner_of(*this).bomb_went_off();
        explode();
        sound::play(sound::Effect::BombExplodes);
        return;
    }
    animate();
}

// C0:EA83  The bomb goes off: it starts exploding, and where each flame hits something the
// flame list is cut.
void Bomb::explode() const {
    state() |= state::Exploding;
    timer() = frame() = 0;
    g_state->bombs.random_step = 0;
    for (Side s : {Side::Up, Side::Down, Side::Right, Side::Left}) resolve_side(s);
}

// The bomb ticks: keeps its tile, steps through its animation, keeps its blast mark.
void Bomb::animate() const {
    if (state() & state::NoTile) return;
    cells::tile(cell()) = tile::BombTicking;
    uint32_t frames = (state() & state::AltAnim) ? rom::kBombAnimAlt : rom::bomb_anim_table(state() & state::AnimSet);
    timer() = timer() - 1;
    if (timer()) return;
    timer() = 2;
    uint8_t f = frame();
    frame() = f + 1;
    uint16_t gfx_code = rom::anim_frame(frames, f);
    if (gfx_code & 0x8000) {                        // end of the table: wrap round
        frame() = 0;
        gfx_code = rom::anim_frame(frames, 0);
    }
    cells::picture(gfx()) = uint16_t(attributes() << 8) | gfx_code;
    mark_blast(true);
}

// ---------------------------------------------------------------------------------------------
// What a flame meets

void Bomb::resolve_side(Side side) const {
    for (int i = 0; i < flame_length(); i++) {
        Flame &e = flame(side)[i];
        if (side == Side::Up && e.cell >= kWrappedAboveMap) { e.cut(); return; }
        if (e.is_end()) return;
        if (!flame_reaches(side, e)) { e.cut(); return; }
    }
}

// Does the flame get past this cell? (C0:EADE and the same code for the other three sides.)
bool Bomb::flame_reaches(Side side, const Flame &e) const {
    const SideInfo &s = info_of(side);
    uint16_t cell = e.cell;
    uint16_t type = cells::tile(cell) & tile::TypeMask;
    if (!in_battle()) {
        if (auto m = Magnet::hit_by_blast(cell, type)) { m->turn_by_blast(); return false; }
        if (type == tile_type::PushBlock) { items::push_block(cell, s.push_dir, s.step); return false; }
        if (type == tile_type::Barrel) {
            barrel_explodes(cell, e.picture, attributes());
            return false;
        }
    }
    if (type == tile_type::FlamePasses || type == tile_type::ExitOpen) return true;
    if (type == tile_type::Bomb) { items::flame_meets_bomb(e.picture, s.opposite); return false; }
    if (type == tile_type::BombFrame || type == tile_type::Item || type == tile_type::Trap) {
        items::flame_meets_item(type, cell, e.picture, *this);
        // A piercing flame burns the item and goes on.
        if (state() & state::Pierce) return true;
    }
    uint16_t t = cells::tile(cell);
    if (t & tile::Solid) return false;
    t &= tile::TypeMask;
    return t != tile_type::Stairs && t != tile_type::Item && t != tile_type::Trap;
}

// C1:26AA  A barrel burns: five small bombs go off at once, one on the barrel and four around it.
void barrel_explodes(uint16_t cell, uint16_t gfx, uint16_t attr) {
    struct Offsets { uint16_t cell, gfx; };
    constexpr Offsets kBlasts[] = {{0, 0}, {4, 4}, {0xFFFC, 0xFFFC}, {0x0100, 0x0080}, {0xFF00, 0xFF80}};
    constexpr uint16_t kSmallBombState = state::Live | state::NoTile | state::Pierce;
    cells::tile(cell) = 0;
    for (const Offsets &o : kBlasts) {
        auto b = Bomb::allocate();
        if (!b) return;
        uint16_t at = cell + o.cell;
        if (cells::tile(at) & tile::Occupied) continue;
        b->state() = kSmallBombState;
        b->gfx() = gfx + o.gfx;
        b->fuse() = 1;
        b->serial() = 0;
        b->owner() = 3;
        b->range() = 1;
        b->cell() = at;
        b->attributes() = attr;
        b->extend(Side::Up);
        b->extend(Side::Down);
        b->extend(Side::Left);
        b->extend(Side::Right);
    }
}

// ---------------------------------------------------------------------------------------------
// A blast burning

// The graphics code of a flame segment at the current animation frame.
uint16_t Bomb::flame_code(uint16_t segment) const {
    uint16_t frames = rom::flame_table(segment);
    return uint16_t(attributes() << 8) | rom::flame_gfx(frames, uint8_t(frame() << 1));
}

// Stage 5: a flame on a special floor cell plays a note (C0:E8F8, E919).
void Bomb::note_stage5(const Flame &e) const {
    if (g_state->stage.number != kNoteStage) return;
    uint16_t cell = e.cell;
    if (cells::under(cell) != cell_item::Special) return;
    bool listed = false;
    for (int i = 0; rom::stage5_note_cell(i) != 0xFFFF; i++)
        if (rom::stage5_note_cell(i) == cell) { listed = true; break; }
    // (a fire that rests starts, and its note is played)
    uint16_t &step = g_state->arena.fires[listed].step;
    if (step & 0x8000) {
        step = 0;
        sound::play(sound::Effect::Stage5Note);
    }
    g_state->arena.fire_colours[listed] = uint16_t(attributes() << 8);
}

void Bomb::draw_side(Side s) const {
    for (int i = 0; i < flame_length(); i++) {
        const Flame &e = flame(s)[i];
        // (the list ends on $FFFF; the upward one also on a position that wrapped above the map)
        if (s == Side::Up ? e.picture >= kWrappedAboveMap : e.is_end()) return;
        uint16_t code = flame_code(e.segment);
        note_stage5(e);
        if (!in_battle()) items::flame_over_ember(e.cell);
        cells::tile(e.cell) = tile::Flame;
        cells::picture(e.picture) = code;
    }
}

// C0:E0F0  Each flame frame lasts the time the table says ($FF ends the blast).
void Bomb::blast_tick() const {
    uint8_t t = timer();
    if (t) {
        t--;
        if (t) { timer() = t; return; }
    }
    cells::tile(cell()) = tile::Flame;               // the centre
    cells::picture(gfx()) = flame_code(0);
    for (Side s : {Side::Up, Side::Down, Side::Left, Side::Right}) draw_side(s);
    uint8_t length = rom::blast_step_length(frame());
    if (length != rom::kBlastEnd) {
        timer() = length;
        frame() = frame() + 1;
        return;
    }
    frame() = 0;
    finish_blast();
}

// C0:E14F  The blast is over: the bomb is cleared, every cell it burnt gets its floor back (and
// panels there flip), and its blast mark goes.
void Bomb::finish_blast() const {
    state() = 0;
    cells::picture(gfx()) = cells::first_picture(gfx());
    cells::tile(cell()) = cells::under(cell());
    for (Side s : {Side::Up, Side::Down, Side::Left, Side::Right}) restore_side(s);
    mark_blast(false);
}

void Bomb::restore_side(Side s) const {
    for (int i = 0; i < flame_length(); i++) {
        const Flame &e = flame(s)[i];
        if (e.is_end()) return;
        cells::picture(e.picture) = cells::first_picture(e.picture);
        cells::tile(e.cell) = cells::under(e.cell);
        items::flame_left_cell(e.cell);
    }
}

// C0:E174  BlastMap shows which cells a bomb's blast will reach (lit) or stops showing it.
// Lighting stops at a wall, an item or another bomb; clearing walks the same cells.
void Bomb::mark_blast(bool lit) const {
    cells::blast(cell()) = lit ? kReached : 0;
    for (Side s : {Side::Up, Side::Down, Side::Left, Side::Right}) {
        for (int i = 0; i < flame_length(); i++) {
            const Flame &e = flame(s)[i];
            if (s == Side::Up && e.cell >= kWrappedAboveMap) break;
            if (e.is_end()) break;
            if (lit) {
                uint16_t t = cells::tile(e.cell);
                if ((t & tile::Solid) || t == tile::Item || t == tile::BombTicking) break;
            }
            cells::blast(e.cell) = lit ? kReached : 0;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Placing a bomb: work out the blast

void Bomb::extend(Side s) const {
    struct Step { int16_t gfx, cell; uint16_t segment, end; };
    static constexpr Step kSteps[] = {
        {-0x40, -0x80, 5, 1},    // up
        {0x40, 0x80, 5, 2},      // down
        {-2, -2, 6, 3},          // left
        {2, 2, 6, 4},            // right
    };
    const Step &d = kSteps[int(s)];
    bool stopped = false;                       // a wall, item or bomb ended the flame earlier
    uint16_t gfx_pos = gfx(), at = cell();
    for (int i = 0; i < flame_length(); i++) {
        Flame &e = flame(s)[i];
        e.picture = gfx_pos += d.gfx;
        e.cell = at += d.cell;
        e.segment = d.segment;
        if (stopped) continue;                  // (later entries are still written)
        if (s == Side::Up && at >= kWrappedAboveMap) continue;
        const uint16_t t = cells::tile(at);
        stopped = (t & tile::Solid) || t == tile::Item || t == tile::BombTicking;
        if (stopped) continue;
        if (cells::under(at) == cell_item::Special) g_state->player.blast_on_special = 0xFFFF;
        cells::blast(at) = kReached;
    }
    flame(s)[flame_length() - 1].segment = d.end;
}

uint16_t light_cell(Bomb b) {
    cells::blast(b.cell()) = kReached;
    return cells::tile(b.cell());
}

void light_special_cells() {
    if (!g_state->player.blast_on_special) return;
    for (int n = 0; rom::stage5_note_cell(n) != 0xFFFF; n++) cells::blast(rom::stage5_note_cell(n)) = kReached;
}

}  // namespace bombs
