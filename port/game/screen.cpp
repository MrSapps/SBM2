// The screen: see screen.hpp.
#include "screen.hpp"

#include <initializer_list>

#include "flow.hpp"
#include "match.hpp"
#include "palette.hpp"
#include "picture.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace core {
namespace {

namespace addr = wram::addr;

using video::Mix;
using video::kAllSprites;

constexpr uint8_t kFullBrightness = 0x0F, kDarkBrightness = 0x08;

constexpr uint32_t kFadeWait = 0x7E5E32;
constexpr uint16_t kFadeStepFrames = 3;

constexpr uint16_t kModeHoldsMap = 0x0800;             // GameModeFlags (core.cpp)

// Scroll positions: layer 1's own, layer 3's; layer 2 is the stage's map (StageOriginX / Y).
constexpr uint32_t kLayer1YPos = 0x7E5EF9, kLayer1XPos = 0x7E5EFF;
constexpr uint32_t kLayer3YPos = 0x7E5EFD, kLayer3XPos = 0x7E5F03;

// Worlds as CurrentStage counts them, and the machines that change their looks.
constexpr uint16_t kWorldMask = 0xF0, kWorld2 = 0x20, kWorld4 = 0x40, kWorld5 = 0x50;
constexpr uint32_t kFurnaceTime = 0x7E5D5E;
constexpr uint16_t kFurnaceFlashEnd = 0x40, kFurnaceRestart = 0x250;

constexpr uint8_t kAllLayers = video::kLayer1 | video::kLayer2 | video::kLayer3;
constexpr Mix kUsualMix = {kAllLayers | kAllSprites, video::kLayer3 | kAllSprites, video::kLayer2, Mix::Average};
constexpr Mix kWorld4Mix = {video::kLayer2 | video::kLayer3 | kAllSprites, video::kLayer1, video::kBackdrop, Mix::Add};
constexpr Mix kFirstBackground = {kAllLayers | kAllSprites, video::kLayer1 | video::kLayer3 | kAllSprites, video::kLayer2, Mix::Average};
constexpr Mix kSecondBackground = {kAllLayers | kAllSprites, video::kLayer2 | video::kLayer3 | kAllSprites, video::kLayer1, Mix::Average};
constexpr int16_t kAsItIs = 0x100;                    // (the plane) not zoomed
constexpr uint16_t kSecondBackgroundX = 0x0100;        // it is the map's other half

void mix_layers(const Mix &mix) { picture().mix = mix; }

void place_layer1(uint16_t x) {
    wram::u16(kLayer1YPos) = 0;
    wram::u16(kLayer1XPos) = x;
}

void show_background(bool second) {
    place_layer1(second ? kSecondBackgroundX : 0);
    mix_layers(second ? kSecondBackground : kFirstBackground);
}

bool has_two_backgrounds(uint16_t level) { return level < 6; }

// C0:0072  World 2: the furnace's fire.
void show_world2(uint16_t level) {
    if (!has_two_backgrounds(level)) return place_layer1(0);
    const uint16_t time = wram::u16(kFurnaceTime);
    const bool burning = wram::u16(addr::World2MachineState) & 1;
    show_background(burning && (time < kFurnaceFlashEnd || time >= kFurnaceRestart));
}

// C0:0104  World 5: the stage with the light on or off (then the screen is darker too).
void show_world5(uint16_t level) {
    if (!has_two_backgrounds(level)) return place_layer1(0);
    const bool light = wram::u16(addr::SwitchState) & 1;
    Palette::set_light(light);
    show_background(!light);
    const uint8_t limit = light ? kFullBrightness : kDarkBrightness;
    if (wram::u8(wram::addr::Brightness) > limit) wram::u8(wram::addr::Brightness) = limit;
}

}  // namespace

// What the field and the scenes have in common, and where their maps and tiles are.
void Screen::set_up(bool scene) {
    video::Picture &p = picture();
    p.shows_plane = false;
    p.sprite_tiles = 0x6000;
    p.layers[0].map = scene ? 0x4000 : 0x5800;
    p.layers[1].map = scene ? 0x5000 : 0x4000;
    p.layers[2].map = 0x5C00;
    p.layers[2].tiles = 0x5000;
    p.layers[0].big_map = scene;
    p.layers[1].big_map = true;
    p.layers[0].big_tiles = p.layers[1].big_tiles = true;
}

void Screen::reset() {
    video::Picture &p = picture();
    set_up(false);
    p.off = true;
    p.small_sprite = 8;
    p.large_sprite = 16;
    p.layer2_blocks = 1;
    p.framed = false;
    p.mix = kFirstBackground;
    p.plane = {};
    for (video::Layer &layer : p.layers) layer.x = 0, layer.y = 1;
}

void Screen::set_up_field() {
    set_up(false);
    picture().mix.front = kAllLayers | kAllSprites;
    picture().mix.behind = 0;
}

void Screen::set_up_scene() {
    video::Picture &p = picture();
    reset();
    set_up(true);
    p.plane.across_x = p.plane.down_y = kAsItIs;
    p.plane.repeats = false;
    p.mix = {video::kLayer1 | video::kLayer2 | kAllSprites, kAllSprites, video::kLayer1, Mix::Subtract};
}

void Screen::show_world() {
    const uint16_t stage = wram::u16(addr::CurrentStage), level = stage & 0x0F;
    if (wram::u16(addr::GameModeFlags) & game_mode::Battle) return mix_layers(kUsualMix);
    switch (stage & kWorldMask) {
    case kWorld2: return show_world2(level);
    case kWorld5: return show_world5(level);
    case kWorld4: return mix_layers(level == 7 ? kUsualMix : kWorld4Mix);
    default: return mix_layers(kUsualMix);
    }
}

void Screen::place_layers() {
    if (wram::u16(addr::GameModeFlags) & kModeHoldsMap) return;
    video::Layer *const layers = picture().layers;
    layers[0].x = wram::u16(kLayer1XPos);
    layers[0].y = int16_t(wram::u16(kLayer1YPos) + 1);
    layers[1].x = wram::u16(addr::StageOriginX);
    layers[1].y = wram::u16(addr::StageOriginY);
    layers[2].x = wram::u16(kLayer3XPos);
    layers[2].y = int16_t(wram::u16(kLayer3YPos) + 1);
}

void Screen::show(uint8_t level) {
    picture().off = level & kOff;
    picture().brightness = level & kFullBrightness;
}

void Screen::frame() { picture().framed = true; }
void Screen::unframe() { picture().framed = false; }

bool Screen::is_lit() { return (wram::u8(wram::addr::Brightness) & 0x0F) == kFullBrightness; }

void Screen::fade_up_step() {
    if (is_lit()) return;
    if (++wram::u16(kFadeWait) < kFadeStepFrames) return;
    ++wram::u8(wram::addr::Brightness);
}

// The dark comes in steps: a frame, the battle's winner, 15 frames each a step darker, a frame with the screen off.
void Screen::fade_out() { flow::next_frame(flow::Step::FadeOutFindWinner); }

void Screen::fade_out_find_winner() {
    match::find_winner();
    wram::u16(wram::addr::Brightness) = kFullBrightness;
    flow::next_frame(flow::Step::FadeOutDarker);
}

void Screen::fade_out_darker() {
    if (--wram::u8(wram::addr::Brightness)) return flow::next_frame(flow::Step::FadeOutDarker);
    wram::u8(wram::addr::Brightness) = kOff;
    flow::next_frame(flow::Step::FadeOutDone);
}

}  // namespace core
