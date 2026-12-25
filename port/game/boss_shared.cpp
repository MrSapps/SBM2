// What several bosses share: see boss_shared.hpp.
#include "boss_shared.hpp"

#include "bombs.hpp"
#include "player.hpp"
#include "tiles.hpp"

namespace boss_shared {
namespace {
// Where the tile upload (C:E3E1) finds its block.
constexpr uint32_t kUploadFrom = 0x6D, kUploadBank = 0x6F, kUploadVideo = 0x73;
}  // namespace

void request(const TileBlock &block) {
    wram::u16(kUploadFrom) = uint16_t(block.from);
    wram::u8(kUploadBank) = uint8_t(block.from >> 16);
    wram::u16(kUploadVideo) = block.video;
}

void add_score(uint16_t hundreds) { wram::u16(wram::addr::ScoreHundreds) += hundreds; }   // C:96AF

void copy_colours(uint32_t to, uint32_t from) {
    for (uint16_t i = 0; i < kPaletteWords; ++i) wram::u16(to + 2 * i) = wram::rom16(from + 2 * i);
}
void expand_scene_map(uint32_t map, uint32_t words, uint32_t buffer) {
    for (uint16_t row = 0; row < kSceneRows; ++row)
        for (uint16_t column = 0; column < kSceneColumns; ++column) {
            uint8_t index = wram::rom8(map);
            map = (map & 0xFF0000) | uint16_t(map + 1);   // (the pointer's bank stays)
            wram::u16(buffer + row * kSceneRowStride + 2 * column) = wram::rom16(words + 2 * index);
        }
}

bombs::Bomb put_down_bomb(player::Player owner, uint16_t cell, uint16_t gfx) {
    std::optional<bombs::Bomb> slot = bombs::Bomb::allocate();
    bombs::Bomb bomb = slot ? *slot : bombs::Bomb(kBombMemoryTop);
    if (slot) {
        owner.u8(player::off::LastBombKind) = kLandedBombKind;
        bomb.state() = uint16_t((bomb.state() & 0xFF00) | bombs::state::Live | kLandedBombKind);
        bomb.gfx() = gfx;
        bomb.fuse() = 1;
        bomb.owner() = uint8_t(owner.number());
        bomb.attr() = 4;
        uint16_t serial = uint16_t(owner.u16(player::off::Serial) + 1);
        owner.u16(player::off::Serial) = serial;
        wram::u8(bomb.base() + 5) = uint8_t(serial);
        bomb.timer() = 1;
        bomb.frame() = 0;
        bomb.cell() = cell;
        wram::tile(cell) = tile::BombTicking;
        bomb.range() = kLandedBombRange;
    }
    return bomb;
}
void set_off_put_down_bomb(player::Player owner, bombs::Bomb bomb) {
    ++owner.u8(player::off::Placed);
    bombs::light_cell(bomb);
    for (bombs::Side s : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right}) bomb.extend(s);
}

}  // namespace boss_shared
