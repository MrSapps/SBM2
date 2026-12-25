// Magnets (world 1; docs/mechanics.md section 8): four slots, one per magnet tile kind. A magnet
// looks up to four cells along its facing; a ticking bomb it sees is pulled to it, an object on
// the line that can be caught is caught. A blast that reaches a magnet turns it a quarter.
// Replaces C1:44F6 (update), 4579 (pull), 458F (find a bomb), 45D3 (take it), 4637 (carrier),
// 4683 (catch an object), 46E9 (turn when blasted), 476A with 47E6 / 480F (set-up).
#pragma once
#include <cstdint>
#include <optional>

#include "bombs.hpp"
#include "objects.hpp"

class Magnet {
public:
    static constexpr int kSlots = 4;

    // C1:476A  World 1 begins: finds the magnets of the stage.
    static void find_all();
    // The active magnet in slot i (a slot is empty when its state is negative).
    static std::optional<Magnet> slot(int i);
    // The magnet a flame turns, if the tile of `type` on `cell` is a magnet: `if (auto m =
    // Magnet::hit_by_blast(cell, type)) m->turn_by_blast();`
    static std::optional<Magnet> hit_by_blast(uint16_t cell, uint16_t type);

    uint16_t cell() const { return wram::u16(base() + off_cell); }
    // C1:AC2E  The magnet on `cell` takes hold of a bomb, unless it holds one already (or there is
    // none on the cell: false).
    static bool claim(uint16_t cell);
    // 0, 2, 4, 6: the direction it looks in (clockwise quarter turns)
    uint16_t facing() const { return wram::u16(base() + off_facing); }

    // C1:46E9  A blast reached the magnet: it turns a quarter, its tile and graphics follow, and
    // the slot's state is cleared (it is free to pull again).
    void turn_by_blast() const;
    // C1:44F6  One frame: scan along the facing.
    void update() const;

private:
    explicit Magnet(uint32_t base) : base_(base) {}
    uint32_t base() const { return base_; }
    bool holds_bomb() const { return wram::u16(base() + off_state) & 1; }

    void pull_bomb_at(uint16_t target) const;
    static std::optional<Object> spawn_carrier(uint16_t target);
    static void catch_object(const Object &o);

    static constexpr uint16_t off_state = 0x00, off_cell = 0x02, off_gfx = 0x04, off_tile = 0x06,
                              off_facing = 0x08, off_scan = 0x0A;
    uint32_t base_;
};

// Hook adapter (game.c): C1:46E9 for asm callers: X = cell of the flame (in [$4C]), carry set when a magnet took it.
extern "C" void Magnet_BlastRotate(void);
