// Bombs and blasts. A bomb knows the cells its blast will reach (Flame); the field keeps which cells
// any blast reaches (cells::blast).
#pragma once
#include <cstdint>
#include <optional>

#include "wram.hpp"

namespace bombs {

constexpr int kSlots = BombsState::kMost;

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

// One bomb.
class Bomb {
public:
    explicit Bomb(uint16_t id = 0) : r_(&g_state->bombs.record(id)), id_(id) {}
    static Bomb slot(int i) { return Bomb(uint16_t(BombsState::kFirst + i * BombsState::kStep)); }
    // The first free slot, if any.
    static std::optional<Bomb> allocate();

    uint16_t ptr() const { return id_; }
    uint16_t &state() const { return r_->state; }
    uint16_t &gfx() const { return r_->picture; }
    uint8_t &fuse() const { return r_->fuse; }
    uint8_t &serial() const { return r_->serial; }
    uint8_t &owner() const { return r_->owner; }
    uint8_t &range() const { return r_->range; }
    uint8_t &timer() const { return r_->timer; }
    uint8_t &frame() const { return r_->frame; }
    uint16_t &cell() const { return r_->cell; }
    uint16_t &attributes() const { return r_->attributes; }

    bool live() const { return state() & state::Live; }
    // Neither exploding nor frozen by a magnet.
    bool ticking() const { return !(state() & (state::Exploding | state::Frozen)); }
    // The fuse runs this frame (a held bomb waits unless TicksAlways).
    bool held() const { return (state() & state::Held) && !(state() & state::TicksAlways); }

    // The cells a flame reaches: range + 1 of them.
    Flame *flame(Side s) const { return r_->flames[int(s)]; }
    int flame_length() const { return range() < BombRecord::kLongestFlame ? range() + 1 : BombRecord::kLongestFlame; }

    // C0:E980  A live bomb, once per two frames: goes off when a flame is on its cell or the
    // fuse runs out; otherwise it animates and keeps its blast mark current.
    void update() const;
    // C0:E0F0  An exploding bomb: draws the flames, steps the animation, cleans up at the end.
    void blast_tick() const;

    // C0:E2F7  The bomb's blast stops showing in BlastMap (its cell and the cells of its flames).
    void clear_blast_map() const { mark_blast(false); }

    // C0:323F-3423  Work out the blast on one side while the bomb is being placed.
    void extend(Side s) const;

private:
    // C0:EA83  Start exploding: each side's flame list is cut where the flame hits something.
    void explode() const;
    void resolve_side(Side s) const;
    bool flame_reaches(Side s, const Flame &e) const;   // false: the flame stops before this cell
    bool fuse_waits() const;
    void draw_side(Side s) const;
    void animate() const;
    void finish_blast() const;
    void mark_blast(bool lit) const;
    void restore_side(Side s) const;
    uint16_t flame_code(uint16_t segment) const;
    void note_stage5(const Flame &e) const;

    BombRecord *r_;
    uint16_t id_;
};

// The i-th bomb of BombList (the live ones, in slot order), or nullopt at the end of the list.
std::optional<Bomb> listed(int i);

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
// C1:07CB  With BlastHitSpecial set, every cell of the list at C5:E55C is lit in BlastMap.
void light_special_cells();

}  // namespace bombs

