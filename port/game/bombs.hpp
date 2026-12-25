// Bombs and blasts (docs/restructure-plan.md, first module).
//
// A bomb is a 256-byte object in WRAM ($7F2000 + $100 * n, 40 slots). Its blast is drawn from
// four flame lists (one per side) inside the same object; the cells a blast reaches are marked
// in BlastMap.
//
// Replaces the asm routines C0:DEE7/DEEE (list rebuild), DF30 (bombs on belts), E0AA (update
// all), E0F0 (exploding bomb), E14F (clean up), E174 (paint), E46C (owner), E679-E7E2 (flame
// graphics), E8F8 (stage 5 notes), E980 (one bomb), EA83 (explode), EAA7-ED42 (what a flame
// hits), C1:26AA (barrel), C0:323F-3423 (extending a blast).
#pragma once
#include <cstdint>
#include <optional>

#include "wram.hpp"

namespace bombs {

constexpr int kSlots = 40;

// Bomb object layout: byte offsets.
namespace off {
constexpr uint16_t State = 0x00;   // see state::
constexpr uint16_t Gfx = 0x02;     // index into TileGfxMap
constexpr uint16_t Fuse = 0x04;    // ticks until it goes off
constexpr uint16_t Serial = 0x05;  // counts the owner's bombs up (a byte, it wraps)
constexpr uint16_t Owner = 0x06;   // player number
constexpr uint16_t Range = 0x07;   // flame length - 1
constexpr uint16_t Timer = 0x08;   // animation / flame countdown
constexpr uint16_t Frame = 0x09;   // animation / flame frame
constexpr uint16_t Cell = 0x0A;    // TileMap cell offset
constexpr uint16_t Attr = 0x0C;    // sprite attribute (high byte of the graphics code)
constexpr uint16_t Up = 0x10;      // flame lists: 6-byte entries {gfx index, cell, segment}
constexpr uint16_t Down = 0x4C;
constexpr uint16_t Left = 0x88;
constexpr uint16_t Right = 0xC4;
}  // namespace off

namespace state {
constexpr uint16_t Live = 0x8000;
constexpr uint16_t Exploding = 0x4000;
constexpr uint16_t Frozen = 0x1000;       // (carried by a magnet)
constexpr uint16_t AltAnim = 0x0800;      // a bomb of the special thrower: other animation, other owner
constexpr uint16_t TicksAlways = 0x0080;  // the fuse runs even when Held
constexpr uint16_t TicksInPause = 0x0040; // ... and while the stage has bombs wait
constexpr uint16_t NoTile = 0x0020;       // leaves its cell's tile alone (small barrel bombs)
constexpr uint16_t AnimSet = 0x001F;      // which frame table the bomb animates with
constexpr uint16_t Pierce = 0x0004;       // the flame does not stop at items
constexpr uint16_t Held = 0x0001;         // the fuse does not run (unless TicksAlways)
}  // namespace state

// The four sides of a blast.
enum class Side { Up, Down, Left, Right };

// Carry and overflow as the asm routines leave them, for the hook adapters of routines that asm
// callers still use.
struct AsmFlags { bool c = false, v = false; };

// One cell of a flame list: {graphics index, TileMap cell, segment type}.
class FlameEntry {
public:
    explicit FlameEntry(uint32_t a) : a_(a) {}
    wram::Ref<uint16_t> gfx() const { return wram::u16(a_); }
    wram::Ref<uint16_t> cell() const { return wram::u16(a_ + 2); }
    wram::Ref<uint16_t> segment() const { return wram::u16(a_ + 4); }
    uint32_t address() const { return a_; }
    static constexpr uint16_t kEnd = 0xFFFF;   // gfx value that ends a list
    void cut() const { gfx() = kEnd; }          // the flame stops before this cell
    bool is_end() const { return gfx() == kEnd; }
    // (the asm steps a 16-bit pointer inside the bank)
    FlameEntry next() const { return FlameEntry((a_ & ~0xFFFFu) | uint16_t(a_ + 6)); }

private:
    uint32_t a_;
};

// One bomb slot: a view over WRAM (the bomb's 16-bit address in bank $7F).
class Bomb {
public:
    explicit Bomb(uint16_t p = 0) : p_(p) {}
    static Bomb slot(int i) { return Bomb(uint16_t(0x2000 + i * 0x100)); }
    // The first free slot, if any.
    static std::optional<Bomb> allocate();

    uint16_t ptr() const { return p_; }
    uint32_t base() const { return 0x7F0000u | p_; }
    wram::Ref<uint16_t> state() const { return wram::u16(base() + off::State); }
    wram::Ref<uint16_t> gfx() const { return wram::u16(base() + off::Gfx); }
    wram::Ref<uint8_t> fuse() const { return wram::u8(base() + off::Fuse); }
    wram::Ref<uint8_t> serial() const { return wram::u8(base() + off::Serial); }
    wram::Ref<uint8_t> owner() const { return wram::u8(base() + off::Owner); }
    wram::Ref<uint8_t> range() const { return wram::u8(base() + off::Range); }
    wram::Ref<uint8_t> timer() const { return wram::u8(base() + off::Timer); }
    wram::Ref<uint8_t> frame() const { return wram::u8(base() + off::Frame); }
    wram::Ref<uint16_t> cell() const { return wram::u16(base() + off::Cell); }
    wram::Ref<uint8_t> attr() const { return wram::u8(base() + off::Attr); }

    bool live() const { return state() & state::Live; }
    // Neither exploding nor frozen by a magnet.
    bool ticking() const { return !(state() & (state::Exploding | state::Frozen)); }
    // The fuse runs this frame (a held bomb waits unless TicksAlways).
    bool held() const { return (state() & state::Held) && !(state() & state::TicksAlways); }

    // The flame list of one side; a blast reaches range + 1 cells.
    FlameEntry flame(Side s) const;
    int flame_length() const { return range() + 1; }
    // The loops over a drawn blast count in a byte that wraps: a range of $FF draws 65536 entries (the count
    // is then decremented as a word).
    int drawn_length() const { uint8_t n = uint8_t(range() + 1); return n ? n : 0x10000; }

    // C0:E980  A live bomb, once per two frames: goes off when a flame is on its cell or the
    // fuse runs out; otherwise it animates and keeps its blast mark current.
    void update() const;
    // C0:E0F0  An exploding bomb: draws the flames, steps the animation, cleans up at the end.
    void blast_tick() const;

    // C0:E2F7  The bomb's blast stops showing in BlastMap (its cell and the cells of its flames).
    void clear_blast_map() const { mark_blast(false); }

    // C0:323F-3423  Work out the blast on one side while the bomb is being placed. Returns the
    // last cell the flame looked at (none if it was stopped before the first). `flags` (only the
    // asm callers look at it) takes the carry and overflow the routine leaves behind.
    std::optional<uint16_t> extend(Side s, AsmFlags *flags = nullptr) const;

private:
    // C0:EA83  Start exploding: each side's flame list is cut where the flame hits something.
    void explode() const;
    void resolve_side(Side s) const;
    bool flame_reaches(Side s, FlameEntry e) const;   // false: the flame stops before this cell
    bool fuse_waits() const;
    void draw_side(Side s) const;
    void animate() const;
    void finish_blast() const;
    void mark_blast(bool lit) const;
    void restore_side(Side s) const;
    uint16_t flame_code(uint16_t segment) const;
    void note_stage5(FlameEntry e) const;

    uint16_t p_;
};

// The i-th bomb of BombList (the live ones, in slot order), or nullopt at the end of the list.
std::optional<Bomb> listed(int i);

// The position (in bytes) of a bomb in BombList.
uint16_t list_position(Bomb b);

// C0:2B25 + 2AB5  Of the remote bombs of player `owner` in BombList, the oldest goes off next. (The list is
// made anew every other frame only: a bomb placed since is not in it yet.)
void detonate_oldest(uint8_t owner);

// C0:DEEE  BombList = the live bombs of the 40 slots, in slot order.
void rebuild_list();
// C0:E0AA  The per-frame update: every other frame, each bomb of BombList; stops after the
// first one that starts exploding. Returns false on the frames it does nothing.
bool update_all();

// C1:26AA  A flame reaches a barrel: it goes off as five small blasts (the cell and the cells
// two to each side and two above and below). `gfx` is the barrel's graphics index, `attr` the
// sprite attribute of the bomb whose flame it was.
void barrel_explodes(uint16_t cell, uint16_t gfx, uint16_t attr);

// C0:3185  The bomb's own BlastMap cell is lit; returns the tile of the cell.
uint16_t light_cell(Bomb b);
// C1:07CB  With BlastHitSpecial set, every cell of the list at C5:E55C is lit in BlastMap;
// returns the number of cells (or -1 when BlastHitSpecial is clear).
int light_special_cells();

}  // namespace bombs

// Hook-table adapters (game.c).
extern "C" void Bombs_BombsUpdate(void);
extern "C" void Bombs_ClearBlastMarks(void);   // C0:E303, the bomb in [$82]
extern "C" void Bombs_ExtendUp(void);
extern "C" void Bombs_ExtendDown(void);
extern "C" void Bombs_ExtendLeft(void);
extern "C" void Bombs_ExtendRight(void);
extern "C" void Bombs_CellLit(void);
extern "C" void Bombs_LightSpecial(void);
