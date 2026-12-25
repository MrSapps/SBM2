// Bombs and blasts: see bombs.hpp.
#include "bombs.hpp"

#include <utility>

#include "dead_scratch.h"
#include "items.hpp"
#include "magnet.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

extern "C" {
#include "hook.h"

// The tables in the ROM that only this file reads.
namespace rom {
// A bomb's animation: the frame table for an animation set (0-$1F), or the alternate one.
inline uint32_t bomb_anim_table(uint16_t set) { return wram::rom24(0xC5F4E7u + set * 4u); }
constexpr uint32_t kBombAnimAlt = 0xC5F52B;
inline uint16_t anim_frame(uint32_t table, uint8_t frame) { return wram::rom16(table + frame * 2u); }
// Frames a blast animation step lasts ($FF ends it).
inline uint8_t blast_step_length(uint8_t step) { return wram::rom8(0xC5F415u + step); }
constexpr uint8_t kBlastEnd = 0xFF;
// Flame graphics: per segment type a table of graphics codes, indexed by 2 * blast step.
inline uint16_t flame_table(uint16_t segment) { return wram::rom16(0xC5F423u + uint16_t(segment * 2u)); }   // (the index is a word that wraps)
inline uint16_t flame_gfx(uint16_t table, uint16_t step_offset) {
    return wram::rom16(0xC50000u + table + step_offset);   // ([dp],y: the add carries into the bank)
}
// Stage 5: cells whose flame plays a note ($FFFF ends the list).
inline uint16_t stage5_note_cell(uint16_t i) { return wram::rom16(0xC5E55Cu + i * 2u); }
}  // namespace rom
}

namespace bombs {
namespace {

using wram::u16;
using wram::u8;
namespace addr = wram::addr;

constexpr uint32_t kGameMode = 0xB9;              // GameModeFlags, see tiles.hpp game_mode::
constexpr uint32_t kCurrentStage = 0x1A;          // world << 4 | stage - 1
constexpr uint32_t kBattleUpkeep = 0x7E5D60;      // negative: battle-style bomb list upkeep
constexpr uint32_t kBurnCounter = 0x7E5C12;       // (the dissolve effect counts with it)
constexpr uint16_t kWrappedAboveMap = 0x2000;     // a cell offset at or above this left the map's top
constexpr uint16_t kNoteStage = 5;                // the stage whose special cells play notes

bool in_battle() { return u16(kGameMode) & game_mode::Battle; }

// The four sides, in the order a blast resolves them.
struct SideInfo {
    Side side;
    uint16_t opposite_list;   // the bomb's flame list pointing back at this one
    uint16_t push_dir;        // the numbering PushBlockStart uses: 0 right, 1 left, 2 down, 3 up
    uint16_t step;            // cell offset of one step
};
constexpr SideInfo kSideInfo[] = {   // in Side order
    {Side::Up, off::Down, 3, 0xFF80},
    {Side::Down, off::Up, 2, 0x0080},
    {Side::Left, off::Right, 1, 0xFFFE},
    {Side::Right, off::Left, 0, 0x0002},
};
const SideInfo &info_of(Side s) { return kSideInfo[int(s)]; }

uint16_t list_offset(Side s) {
    switch (s) {
        case Side::Up: return off::Up;
        case Side::Down: return off::Down;
        case Side::Left: return off::Left;
        default: return off::Right;
    }
}

// The cell a bomb stands on, drawn into BlastMap together with what its flames reach.
constexpr uint16_t kReached = 0xFFFF;

// Stage 5 plays a note while a flame crosses a special floor cell.
constexpr uint32_t kNoteCellNow = 0x7E5CEC;
constexpr uint32_t kNoteListedReady = 0x7E5CE2;   // negative: its sound has not played yet
constexpr uint32_t kNoteOtherReady = 0x7E5CDE;
constexpr uint32_t kNoteListedAttr = 0x7E5CF0;
constexpr uint32_t kNoteOtherAttr = 0x7E5CEE;

}  // namespace

FlameEntry Bomb::flame(Side s) const { return FlameEntry(base() + list_offset(s)); }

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
    uint16_t p = u16(addr::BombList + i * 2);
    if (p == 0xFFFF) return std::nullopt;
    return Bomb(p);
}

// ---------------------------------------------------------------------------------------------
// The bomb list

uint16_t list_position(Bomb b) {
    uint16_t i = 0;
    while (u16(addr::BombList + i) != b.ptr() && u16(addr::BombList + i) != 0xFFFF) i += 2;
    return i;
}

void rebuild_list() {
    int n = 0;
    for (int i = 0; i < kSlots; i++)
        if (Bomb::slot(i).live()) u16(addr::BombList + 2 * n++) = Bomb::slot(i).ptr();
    u16(addr::BombList + 2 * n) = 0xFFFF;
}

namespace {

// C0:DF30  Battle-style upkeep: a bomb on a belt cell that is not about to go off slides away.
void bombs_on_belts() {
    rebuild_list();
    for (int i = 0; auto b = listed(i); i++) {
        if (!b->ticking()) continue;
        bool about_to_go_off = !b->held() && b->fuse() == 1;
        if (about_to_go_off) continue;
        uint16_t floor = wram::cell_item(b->cell()) & tile::TypeMask;
        if (floor >= cell_item::BeltFirst && floor < cell_item::BeltEnd) thrown::Thrown::slide_from(*b, uint16_t(2 * i));
    }
}

}  // namespace

bool update_all() {
    if (u16(addr::NmiFrames) & 1) return false;     // every other frame
    if (u16(kBattleUpkeep) & 0x8000) bombs_on_belts();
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
    return held() || (!(state() & state::TicksInPause) && (u16(kGameMode) & game_mode::BombsWait));
}

void Bomb::update() const {
    if (state() & state::Frozen) return;
    bool flame_on_cell = wram::tile(cell()) == tile::Flame ||
                         (!in_battle() && wram::cell_item(cell()) == cell_item::Fire);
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
    wram::u16(base() + off::Timer) = 0;             // timer and frame
    u16(kBurnCounter) = 0;
    for (Side s : {Side::Up, Side::Down, Side::Right, Side::Left}) resolve_side(s);
}

// The bomb ticks: keeps its tile, steps through its animation, keeps its blast mark.
void Bomb::animate() const {
    if (state() & state::NoTile) return;
    wram::tile(cell()) = tile::BombTicking;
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
    wram::tile_gfx(gfx()) = uint16_t(attr() << 8) | gfx_code;
    mark_blast(true);
}

// ---------------------------------------------------------------------------------------------
// What a flame meets

void Bomb::resolve_side(Side side) const {
    FlameEntry e = flame(side);
    for (int i = 0; i < flame_length(); i++, e = e.next()) {
        if (side == Side::Up && e.cell() >= kWrappedAboveMap) { e.cut(); return; }
        if (e.is_end()) return;
        if (!flame_reaches(side, e)) { e.cut(); return; }
    }
}

// Does the flame get past this cell? (C0:EADE and the same code for the other three sides.)
bool Bomb::flame_reaches(Side side, FlameEntry e) const {
    const SideInfo &s = info_of(side);
    uint16_t cell = e.cell();
    uint16_t type = wram::tile(cell) & tile::TypeMask;
    u16(addr::BlastCellType) = type;
    if (!in_battle()) {
        if (auto m = Magnet::hit_by_blast(cell, type)) { m->turn_by_blast(); return false; }
        if (type == tile_type::PushBlock) { items::push_block(cell, s.push_dir, s.step); return false; }
        if (type == tile_type::Barrel) {
            barrel_explodes(cell, e.gfx(), u16(base() + off::Attr));
            return false;
        }
    }
    if (type == tile_type::FlamePasses || type == tile_type::ExitOpen) return true;
    if (type == tile_type::Bomb) { items::flame_meets_bomb(e.gfx(), s.opposite_list); return false; }
    if (type == tile_type::BombFrame || type == tile_type::Item || type == tile_type::Trap) {
        items::flame_meets_item(type, cell, e.gfx(), *this);
        // A piercing flame burns the item and goes on. (The asm compares BlastCellType with 5
        // here; nothing between the store above and this test ever writes it, and the types
        // that get here are 2, 4 and $B, so the flame always goes on.)
        if (state() & state::Pierce) return true;
    }
    uint16_t t = wram::tile(cell);
    if (t & tile::Solid) return false;
    t &= tile::TypeMask;
    return t != tile_type::Stairs && t != tile_type::Item && t != tile_type::Trap;
}

// C1:26AA  A barrel burns: five small bombs go off at once, one on the barrel and four around it.
void barrel_explodes(uint16_t cell, uint16_t gfx, uint16_t attr) {
    struct Offsets { uint16_t cell, gfx; };
    constexpr Offsets kBlasts[] = {{0, 0}, {4, 4}, {0xFFFC, 0xFFFC}, {0x0100, 0x0080}, {0xFF00, 0xFF80}};
    constexpr uint16_t kSmallBombState = state::Live | state::NoTile | state::Pierce;
    constexpr uint16_t kSmallBombOwnerRange = 0x0103;   // owner 3, range 1
    wram::tile(cell) = 0;
    for (const Offsets &o : kBlasts) {
        auto b = Bomb::allocate();
        if (!b) return;
        uint16_t at = cell + o.cell;
        if (wram::tile(at) & tile::Occupied) continue;
        b->state() = kSmallBombState;
        b->gfx() = gfx + o.gfx;
        wram::u16(b->base() + off::Fuse) = 1;
        wram::u16(b->base() + off::Owner) = kSmallBombOwnerRange;
        b->cell() = at;
        wram::u16(b->base() + off::Attr) = attr;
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
    return uint16_t(attr() << 8) | rom::flame_gfx(frames, uint8_t(frame() << 1));
}

// Stage 5: a flame on a special floor cell plays a note (C0:E8F8, E919).
void Bomb::note_stage5(FlameEntry e) const {
    if (u16(kCurrentStage) != kNoteStage) return;
    uint16_t cell = e.cell();
    u16(kNoteCellNow) = cell;
    if (wram::cell_item(cell) != cell_item::Special) return;
    bool listed = false;
    for (int i = 0; rom::stage5_note_cell(i) != 0xFFFF; i++)
        if (rom::stage5_note_cell(i) == cell) { listed = true; break; }
    uint32_t ready = listed ? kNoteListedReady : kNoteOtherReady;
    if (u16(ready) & 0x8000) {
        u16(ready) = 0;
        sound::play(sound::Effect::Stage5Note);
    }
    u16(listed ? kNoteListedAttr : kNoteOtherAttr) = uint16_t(attr() << 8);
}

void Bomb::draw_side(Side s) const {
    FlameEntry e = flame(s);
    for (int i = 0; i < drawn_length(); i++, e = e.next()) {
        // (the list ends on $FFFF; the upward one also on a position that wrapped above the map)
        if (s == Side::Up ? e.gfx() >= kWrappedAboveMap : e.is_end()) return;
        uint16_t code = flame_code(e.segment());
        note_stage5(e);
        if (!in_battle()) items::flame_over_ember(e.cell());
        wram::tile(e.cell()) = tile::Flame;
        wram::tile_gfx(e.gfx()) = code;
    }
}

// C0:E0F0  Each flame frame lasts the time the table says ($FF ends the blast).
void Bomb::blast_tick() const {
    uint8_t t = timer();
    if (t) {
        t--;
        if (t) { timer() = t; return; }
    }
    wram::tile(cell()) = tile::Flame;               // the centre
    wram::tile_gfx(gfx()) = flame_code(0);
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
    wram::tile_gfx(gfx()) = wram::tile_gfx_saved(gfx());
    wram::tile(cell()) = wram::cell_item(cell());
    for (Side s : {Side::Up, Side::Down, Side::Left, Side::Right}) restore_side(s);
    mark_blast(false);
}

void Bomb::restore_side(Side s) const {
    FlameEntry e = flame(s);
    for (int i = 0; i < flame_length() && !e.is_end(); i++, e = e.next()) {
        wram::tile_gfx(e.gfx()) = wram::tile_gfx_saved(e.gfx());
        wram::tile(e.cell()) = wram::cell_item(e.cell());
        items::flame_left_cell(e.cell());
    }
}

// C0:E174  BlastMap shows which cells a bomb's blast will reach (lit) or stops showing it.
// Lighting stops at a wall, an item or another bomb; clearing walks the same cells.
void Bomb::mark_blast(bool lit) const {
    wram::blast_map(cell()) = lit ? kReached : 0;
    for (Side s : {Side::Up, Side::Down, Side::Left, Side::Right}) {
        FlameEntry e = flame(s);
        for (int i = 0; i < drawn_length(); i++, e = e.next()) {
            if (s == Side::Up && e.cell() >= kWrappedAboveMap) break;
            if (e.is_end()) break;
            if (lit) {
                uint16_t t = wram::tile(e.cell());
                if ((t & tile::Solid) || t == tile::Item || t == tile::BombTicking) break;
            }
            wram::blast_map(e.cell()) = lit ? kReached : 0;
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
    FlameEntry e = flame(s), last = e;
    for (int i = 0; i < flame_length(); i++, e = e.next()) {
        e.gfx() = gfx_pos += d.gfx;
        e.cell() = at += d.cell;
        e.segment() = d.segment;
        last = e;
        if (stopped) continue;                  // (later entries are still written)
        if (s == Side::Up && at >= kWrappedAboveMap) continue;
        const uint16_t t = wram::tile(at);
        stopped = (t & tile::Solid) || t == tile::Item || t == tile::BombTicking;
        if (stopped) continue;
        if (wram::cell_item(at) == cell_item::Special) u16(addr::BlastHitSpecial) = 0xFFFF;
        wram::blast_map(at) = kReached;
    }
    last.segment() = d.end;
    u16(addr::BlastStopped) = stopped ? 0xFFFF : 0;
}

uint16_t light_cell(Bomb b) {
    wram::blast_map(b.cell()) = kReached;
    return wram::tile(b.cell());
}

void light_special_cells() {
    if (!u16(addr::BlastHitSpecial)) return;
    for (int n = 0; rom::stage5_note_cell(n) != 0xFFFF; n++) wram::blast_map(rom::stage5_note_cell(n)) = kReached;
}

}  // namespace bombs

// ---------------------------------------------------------------------------------------------
// Hook-table adapters: the asm entry points.

extern "C" void Bombs_BombsUpdate(void) {
    if (bombs::update_all()) { dead_scratch_poison(DEAD_BOMBS); dead_scratch_poison(DEAD_THROWN); }
    SetM8(0);
    Ret_RTL();
}

// The bomb is in [$7C].
static bombs::Bomb current_bomb() { return bombs::Bomb(wram::u16(0x7C)); }
extern "C" void Bombs_ExtendUp(void) { current_bomb().extend(bombs::Side::Up); Ret_RTL(); }
extern "C" void Bombs_ExtendDown(void) { current_bomb().extend(bombs::Side::Down); Ret_RTL(); }
extern "C" void Bombs_ExtendLeft(void) { current_bomb().extend(bombs::Side::Left); Ret_RTL(); }
extern "C" void Bombs_ExtendRight(void) { current_bomb().extend(bombs::Side::Right); Ret_RTL(); }
extern "C" void Bombs_CellLit(void) { bombs::light_cell(current_bomb()); Ret_RTL(); }           // C0:3185
extern "C" void Bombs_LightSpecial(void) { bombs::light_special_cells(); Ret_RTL(); }          // C1:07CB

// C0:E303
extern "C" void Bombs_ClearBlastMarks(void) {
    bombs::Bomb(wram::u16(0x82)).clear_blast_map();
    dead_scratch_poison(DEAD_BLAST_CLEAR);
    SetM8(0);
    Ret_RTL();
}
