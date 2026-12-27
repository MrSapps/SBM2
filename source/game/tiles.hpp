// Names for the numbers of the TileMap / CellItems maps and a few other game constants
// (docs/mechanics.md, docs/worldview.md). Each value is written once, here.
#pragma once
#include <cstdint>

namespace tile {

// TileMap codes. Bit 7 = solid (a blast stops on it); bit 6 = something stands on it that a
// blast stops on (bombs, items); `code & TypeMask` is the "type" most of the game switches on.
constexpr uint16_t Empty = 0x00;           // bare floor
constexpr uint16_t Flame = 0x01;           // a flame is on the cell
constexpr uint16_t BombTicking = 0x43;     // a lit bomb (0x40-0x43 are its animation frames)
constexpr uint16_t Item = 0x44;            // a pick-up on the floor
constexpr uint16_t GoldPanel = 0x73;       // gold panels while stepped on
constexpr uint16_t GoldPanelUp = 0x74;
constexpr uint16_t SoftBlock = 0xC2;       // a soft block (a blast breaks it)
constexpr uint16_t Ember = 0xCF;           // a flame over it spawns an ember object
constexpr uint16_t Hole = 0xD3;            // a pushed block fills it

constexpr uint16_t Solid = 0x80;
constexpr uint16_t Occupied = 0x40;
constexpr uint16_t TypeMask = 0x3F;

}  // namespace tile

// `tile & TypeMask`: what a blast checks while it runs along its cells.
namespace tile_type {
constexpr uint16_t BombFrame = 0x02;       // 0x42
constexpr uint16_t Bomb = 0x03;            // 0x43: the flame sets the bomb off
constexpr uint16_t Item = 0x04;            // 0x44: the blast burns it
constexpr uint16_t ExitOpen = 0x09;        // the open exit: flames pass
constexpr uint16_t Trap = 0x0B;            // turns into an item when burnt
constexpr uint16_t FlamePasses = 0x0F;     // flames pass over it
constexpr uint16_t NoBombs = 0x11;         // no bomb can be placed on it
constexpr uint16_t Stairs = 0x26;          // a blast stops here
constexpr uint16_t Barrel = 0x16;          // 0xD6
constexpr uint16_t PushBlock = 0x22;       // 0xE2
// The four magnet tiles 0xD2, 0xD5, 0xE0, 0xE1
constexpr uint16_t MagnetA = 0x12;
constexpr uint16_t MagnetB = 0x15;
constexpr uint16_t MagnetC = 0x20;
constexpr uint16_t MagnetD = 0x21;
}  // namespace tile_type

// CellItems codes (the floor under a cell).
namespace cell_item {
constexpr uint16_t Fire = 0x01;            // set the bomb on it off (outside battle)
constexpr uint16_t Special = 0x0E;         // special cell: a blast over it lights the cell list
constexpr uint16_t BeltFirst = 0x17;       // conveyor belts: 0x17-0x1E
constexpr uint16_t BeltRight = 0x17, BeltLeft = 0x18, BeltUp = 0x19, BeltDown = 0x1A;   // then the corners
constexpr uint16_t BeltEnd = 0x1F;
}  // namespace cell_item

// The items' pictures (TileGfxMap codes of a cell an item lies on).
namespace item_picture {
constexpr uint16_t ExtraBomb = 0x1600, LongerFlame = 0x1602, PierceBomb = 0x1604, FullFlame = 0x1606, BombPass = 0x1608;
constexpr uint16_t Skull = 0x160A, RemoteBomb = 0x160E, BlockPass = 0x1620, Speed = 0x1622, Kick = 0x1624;
constexpr uint16_t Glove = 0x1626, JellyBomb = 0x1628, PowerBomb = 0x162A;
constexpr uint16_t Heart = 0x1640, BonusA = 0x1644, BonusB = 0x1646, BonusC = 0x1648, BonusD = 0x164A;
constexpr uint16_t BigBonus = 0x164C, BonusE = 0x164E;   // (points)
}  // namespace item_picture

// GameModeFlags (0xB9).
namespace game_mode {
constexpr uint16_t Battle = 0x8000;
constexpr uint16_t TeamBattle = 0x2000;    // (a battle of two teams)
constexpr uint16_t Demo = 0x1000;
constexpr uint16_t MapHeld = 0x0800;       // the map does not scroll
constexpr uint16_t Plays = 0x0001;
constexpr uint16_t BombsWait = 0x4000;     // bombs without TicksInPause stop ticking
}  // namespace game_mode
