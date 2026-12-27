// The graphics a scene loads: see scene_graphics.hpp.
#include "scene_graphics.hpp"

#include <iterator>

#include "tile_memory.hpp"
#include "flow.hpp"
#include "scene_screen.hpp"
#include "stage.hpp"
#include "palette.hpp"
#include "state.hpp"
#include "data.hpp"

namespace scene_graphics {
namespace {

using core::TileMemory;

constexpr uint16_t kBankStep = 0x1000;
constexpr uint16_t kLowBanksEnd = 0x4000, kHighBanksStart = 0x6000, kHighBanksEnd = 0x8000;


constexpr uint16_t kNibbleSourceBytes = 0x2000;
constexpr unsigned kRows = 32, kRowBytes = 32;
constexpr uint16_t kRowStep = 0x80;

// A list of places in the data, read one after the other.
class Pointers {
public:
    explicit Pointers(uint32_t list) : at_(list) {}
    uint32_t next() {
        const uint32_t place = data::place(at_);
        at_ += 3;
        return place;
    }

private:
    uint32_t at_;
};

}  // namespace

void Loader::load_palettes(uint32_t list) {
    Pointers pointers(list);
    for (unsigned row = 0; row < kPalettes; row++) core::Palette::set_row(int(row), pointers.next());
}

void Loader::unpack_runs(uint32_t source) { stage::Setup::unpack_runs(source); }

void Loader::upload_block(int block, uint16_t to) {
    scene_screen::apply_fade();
    flow::next_frame(flow::Step::SceneBlockUpload, to, uint32_t(block));
}

void Loader::send_block(int block, uint16_t to) {
    constexpr int kBlockWords = 0x400;
    TileMemory::copy(to, g_state->graphics.scene_tiles + block * kBlockWords, kBlockWords);
}

void Loader::load_banks(uint32_t list) {
    Pointers pointers(list);
    const auto &tiles = g_state->graphics.scene_tiles;
    const auto unpack = [&](uint16_t to) {
        unpack_runs(pointers.next());
        TileMemory::copy(to, tiles, std::size(tiles));
    };
    for (uint16_t to = 0; to != kLowBanksEnd; to += kBankStep) unpack(to);
    for (uint16_t to = kHighBanksStart; to != kHighBanksEnd; to += kBankStep) unpack(to);
}

void Loader::clear_scroll() {
    auto &scene = g_state->scene;
    scene.scroll1_x = scene.scroll1_y = scene.scroll2_x = scene.scroll2_y = 0;
}

void Loader::unpack_nibbles(uint32_t source) {
    TileMemory::seek(0);
    for (uint16_t i = 0; i != kNibbleSourceBytes; i++) {
        const uint8_t v = data::byte(source + i);
        TileMemory::put(0, v >> 4);
        TileMemory::put(0, v & 0x0F);
    }
}

void Loader::copy_rows(uint32_t source) {
    uint16_t word = 0;
    for (unsigned row = 0; row < kRows; row++) {
        TileMemory::seek(word);
        for (unsigned i = 0; i < kRowBytes; i++) TileMemory::put_low(data::byte(source + row * kRowBytes + i));
        word = uint16_t(word + kRowStep);
    }
}

}  // namespace scene_graphics
