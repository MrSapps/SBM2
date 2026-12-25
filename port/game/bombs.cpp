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

namespace {
// 16-bit arithmetic with the 65816's carry and overflow.
struct Alu {
    AsmFlags f;
    uint16_t adc(uint16_t a, uint16_t b, int carry_in) {
        uint32_t r = uint32_t(a) + b + carry_in;
        f.c = r > 0xFFFF;
        f.v = (~(a ^ b) & (a ^ r) & 0x8000) != 0;
        return uint16_t(r);
    }
    uint16_t sbc(uint16_t a, uint16_t b) { return adc(a, uint16_t(~b), 1); }
    void cmp(uint16_t a, uint16_t b) { f.c = a >= b; }
};
}  // namespace

std::optional<uint16_t> Bomb::extend(Side s, AsmFlags *flags) const {
    // How the asm steps along: up subtracts and down adds (setting carry and overflow), left and
    // right just count (leaving them alone).
    enum class Math { Sub, Add, Count };
    struct Step { int16_t gfx, cell; uint16_t segment, end; bool top_check; Math math; };
    static constexpr Step kSteps[] = {
        {-0x40, -0x80, 5, 1, true, Math::Sub},    // up
        {0x40, 0x80, 5, 2, false, Math::Add},     // down
        {-2, -2, 6, 3, false, Math::Count},       // left
        {2, 2, 6, 4, false, Math::Count},         // right
    };
    const Step &d = kSteps[int(s)];
    bool stopped = false;                       // a wall, item or bomb ended the flame earlier
    std::optional<uint16_t> last_cell;
    uint16_t special = u16(addr::BlastHitSpecial);
    uint16_t gfx_pos = gfx();
    uint16_t at = cell();
    FlameEntry e = flame(s);
    FlameEntry last = e;
    Alu alu;
    if (flags) alu.f = *flags;
    alu.adc(ptr(), list_offset(s), 0);
    for (int i = 0; i < flame_length(); i++, e = e.next()) {
        if (i) alu.adc(uint16_t(ptr() + list_offset(s) + 6 * (i - 1)), 6, 0);
        if (d.math == Math::Sub) {
            gfx_pos = alu.sbc(gfx_pos, uint16_t(-d.gfx));
            at = alu.sbc(at, uint16_t(-d.cell));
        } else if (d.math == Math::Add) {
            gfx_pos = alu.adc(gfx_pos, uint16_t(d.gfx), 0);
            at = alu.adc(at, uint16_t(d.cell), 0);
        } else {
            gfx_pos += d.gfx;
            at += d.cell;
        }
        e.gfx() = gfx_pos;
        e.cell() = at;
        e.segment() = d.segment;
        last = e;
        if (stopped) continue;                  // (later entries are still written)
        last_cell = at;
        if (d.top_check) {
            alu.cmp(at, kWrappedAboveMap);
            if (at >= kWrappedAboveMap) continue;
        }
        uint16_t t = wram::tile(at);
        bool wall = t & tile::Solid;
        if (!wall) { alu.cmp(t, tile::Item); wall = t == tile::Item; }
        if (!wall) { alu.cmp(t, tile::BombTicking); wall = t == tile::BombTicking; }
        if (wall) { stopped = true; continue; }
        alu.cmp(wram::cell_item(at), cell_item::Special);
        if (wram::cell_item(at) == cell_item::Special) special = 0xFFFF;
        wram::blast_map(at) = kReached;
    }
    last.segment() = d.end;
    u16(addr::BlastStopped) = stopped ? 0xFFFF : 0;
    u16(addr::BlastHitSpecial) = special;
    if (flags) *flags = alu.f;
    return last_cell;
}

uint16_t light_cell(Bomb b) {
    wram::blast_map(b.cell()) = kReached;
    return wram::tile(b.cell());
}

int light_special_cells() {
    if (!u16(addr::BlastHitSpecial)) return -1;
    int n = 0;
    for (; rom::stage5_note_cell(n) != 0xFFFF; n++) wram::blast_map(rom::stage5_note_cell(n)) = kReached;
    return n;
}

}  // namespace bombs

// ---------------------------------------------------------------------------------------------
// Hook-table adapters: the asm entry points.

extern "C" void Bombs_BombsUpdate(void) {
    if (bombs::update_all()) { dead_scratch_poison(DEAD_BOMBS); dead_scratch_poison(DEAD_THROWN); }
    SetM8(0);
    Ret_RTL();
}

// BlastExtend*: [$7C] = the bomb. A = the end segment, Y = 4; X is the last cell looked at (left
// alone when the blast was already stopped).
static void extend_hook(bombs::Side side, uint16_t end_segment) {
    Cpu *c = g_cpu;
    bombs::AsmFlags flags{GetFlag(FC) != 0, GetFlag(FV) != 0};
    auto last = bombs::Bomb(wram::u16(0x7C)).extend(side, &flags);
    c->a = end_segment;
    c->y = 4;
    if (last) c->x = *last;
    SetNZ16(end_segment);
    SetFlag(FC, flags.c);
    SetFlag(FV, flags.v);
    dead_scratch_poison(DEAD_EXTEND);
    Ret_RTL();
}
extern "C" void Bombs_ExtendUp(void) { extend_hook(bombs::Side::Up, 1); }
extern "C" void Bombs_ExtendDown(void) { extend_hook(bombs::Side::Down, 2); }
extern "C" void Bombs_ExtendLeft(void) { extend_hook(bombs::Side::Left, 3); }
extern "C" void Bombs_ExtendRight(void) { extend_hook(bombs::Side::Right, 4); }

// C0:3185 (also called from the CC bank): A = the tile, X = cell, Y = $0A, flags of tile - $0E.
extern "C" void Bombs_CellLit(void) {
    Cpu *c = g_cpu;
    bombs::Bomb b(wram::u16(0x7C));
    uint16_t cell = b.cell();
    uint16_t t = bombs::light_cell(b);
    c->x = cell; c->y = bombs::off::Cell; c->a = t;
    SetNZ16(uint16_t(t - 0x0E));
    SetFlag(FC, t >= 0x0E);
    Ret_RTL();
}

// C1:07CB
extern "C" void Bombs_LightSpecial(void) {
    Cpu *c = g_cpu;
    int n = bombs::light_special_cells();
    if (n < 0) { c->a = 0; SetNZ16(0); }
    else { c->a = 0xFFFF; c->x = uint16_t(2 * n); SetNZ16(0); SetFlag(FC, 1); }
    Ret_RTL();
}

// C0:E303: the kick is the last caller; it goes on with registers of its own.
extern "C" void Bombs_ClearBlastMarks(void) {
    bombs::Bomb(wram::u16(0x82)).clear_blast_map();
    dead_scratch_poison(DEAD_BLAST_CLEAR);
    SetM8(0);
    Ret_RTL();
}
