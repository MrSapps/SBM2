// Calls from a module into game code that is not converted yet (docs/restructure-plan.md, rule 4).
// The old register contract lives only here. Each bridge names the module that removes it; the
// list only shrinks.
#pragma once
#include <cstdint>

#include "wram.hpp"

namespace bridge {

// TODO(objects): C1:28CD  A flame over an ember tile (tile::Ember) spawns an ember object. It
// reads the flame entry's cell through the pointer in [$70] (24 bits).
inline void flame_over_ember(uint32_t entry) {
    wram::u16(0x70) = uint16_t(entry);
    wram::u8(0x72) = uint8_t(entry >> 16);
    g_cpu->a = wram::u16(0xB9);
    CallLong(0xC128CD);
}

// TODO(objects): C0:EE71  The effect object of a dissolving block on `cell` (reads the cell and
// the graphics index in $7E5C0E / $7E5C10); it keeps [$6A] (the bomb) while it works and takes
// the bomb's position in BombList (x 2, left in [$1C] by the update loop) as the object's type.
inline void dissolve_effect(uint16_t cell, uint16_t bomb) {
    wram::u16(0x7E5C0E) = cell;
    wram::u16(0x6A) = bomb;
    wram::u8(0x6C) = 0x7F;
    uint16_t index = 0;
    while (wram::u16(wram::addr::BombList + index) != bomb && wram::u16(wram::addr::BombList + index) != 0xFFFF)
        index += 2;
    wram::u16(0x1C) = index;
    CallLong(0xC0EE71);
}

// The routines below take the object they work on in [$6A] (bank $7E in [$6C]).
inline void set_current_object(uint16_t p) {
    wram::u16(0x6A) = p;
    wram::u8(0x6C) = 0x7E;
}

// TODO(objects): C0:A380  Add the speeds to the position (ObjMove).
inline void object_move(uint16_t p) { set_current_object(p); CallLong(0xC0A380); }

// TODO(objects): C1:5643  The drift of an object standing on a moving platform (ObjDrift).
inline void object_drift(uint16_t p) { set_current_object(p); CallLong(0xC15643); }

// TODO(objects): C0:A570  The flashing of an object that has just been hit (ObjFlashTick).
inline void object_flash_tick(uint16_t p) { set_current_object(p); CallLong(0xC0A570); }

// TODO(objects): C1:5383  The update of an object that is not an enemy.
inline void update_other_object(uint16_t p, uint16_t index) {
    set_current_object(p);
    g_cpu->x = index;
    g_cpu->y = 0x7E;
    CallLong(0xC15383);
}

// TODO(objects): C1:531D  Exit_Blocked from the enemies still alive.
inline void update_exit_blocked() { CallLong(0xC1531D); }

// TODO(objects): C1:4E82 (the animation step), C0:A146 (the screen wrap) and C1:53D4 (the +$0C
// timer) for the object in [$6A].
inline void animate_object(uint16_t p) {
    set_current_object(p);
    CallLong(0xC14E82);
    CallLong(0xC0A146);
    CallLong(0xC153D4);
}

// TODO(enemies, per-type steps): the routine of an enemy type, entered as the dispatch of C1:61E8
// entered it: A = the last byte of the table entry, X = the table offset + 2, Y = the offset, and
// the flags of the offset arithmetic (C0:1DCB: a type with no offset keeps carry set).
inline void run_enemy_ai(uint16_t p, uint32_t routine, uint16_t table_offset, uint8_t bank) {
    set_current_object(p);
    g_cpu->a = bank;
    g_cpu->x = uint16_t(table_offset + 2);
    g_cpu->y = table_offset;
    SetNZ8(bank);
    SetFlag(FC, table_offset == 0);
    if (table_offset != 0) SetFlag(FV, 0);
    if (table_offset != 0) wram::u16(0x40) = uint16_t(table_offset / 3);   // what C0:1DCB leaves
    SetM8(0);
    CallLong(routine);
}

// TODO(bombs): C0:E303  A bomb that is picked up stops showing its blast (the bomb in [$82]).
inline void clear_bomb_blast(uint16_t bomb) {
    wram::u16(0x82) = bomb;
    wram::u8(0x84) = 0x7F;
    CallLong(0xC0E303);
}
// TODO(enemies, with the player module): C1:29E0 + C1:2A3F  A rider that is touched by an enemy
// is thrown off.
inline void dismount_player(uint16_t p) {
    set_current_object(p);
    CallLong(0xC129E0);
    CallLong(0xC12A3F);
}

}  // namespace bridge
