// The map of the five worlds: see story_map.hpp.
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "flow.hpp"
#include "scene_steps.hpp"
#include "story_map.hpp"

#include <initializer_list>

#include "scene.hpp"
#include "scene_random.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"

namespace story_map {
namespace {

using scene::Task;

// The codes of the tasks.
namespace code {
constexpr uint16_t kWatchFirst = 0x2E49, kLeaveFirst = 0x2E9F, kWatch = 0x372E, kLeave = 0x3780;
constexpr uint16_t kCastle = 0x30EE, kWay = 0x3330;
constexpr uint16_t kFireStart = 0x3365, kFire = 0x33B0, kBlastStart = 0x343D, kBlast = 0x3468;
constexpr uint16_t kNewGame = 0x02B0, kNextStage = 0x26E9;   // the scenes after the map
}  // namespace code

constexpr uint32_t kOpeningSongs = 0xC3A25B, kStorySongs = 0xC3A267;
constexpr uint8_t kOpeningTune = 2, kStoryTune = 1;
constexpr scene::Graphics kGraphics = {0xCC70FD, 0xCC7069, 0xCC7024};
constexpr uint16_t kFirstFrames = 0x0100, kFrames = 0x0180, kFadeFrames = 0x40;
constexpr uint32_t kSkyScroll = 0x7F4024;

// ---- the castles ----

struct Castle {
    uint16_t burns, stands;    // the codes that make it
    uint16_t x, y;
    uint32_t script;
    uint16_t lights;           // the code of its blinking lights, or 0
};
constexpr Castle kCastles[] = {
    {0x2EDB, 0x2EE6, 0x80, 0xA0, 0xC7FEEE, 0x3473},
    {0x2F4C, 0x2F57, 0xB4, 0x70, 0xC7FEF3, 0x34DB},
    {0x2FBD, 0x2FC8, 0x80, 0x40, 0xC7FEF8, 0},
    {0x301D, 0x3028, 0x50, 0x70, 0xC7FF05, 0},
    {0x307D, 0x3088, 0x80, 0x70, 0xC7FF12, 0x3515},
};
constexpr uint8_t kInFront = 0x30;                    // Task::Flags

// A castle's fields. One that stands has more frames than anybody watches.
constexpr uint16_t kFramesLeft = 0x30, kFireArea = 0x20;
constexpr uint16_t kBurnsAfter = 0x80, kStandsFor = 0xFFFF;
constexpr uint16_t kFireAt = 0x60, kBlinksFrom = 0x20;

// The fire's: where its blasts go (a ROM record: the range and the middle in x, then in y).
constexpr uint32_t kCastleArea = 0xCC335D;
constexpr uint16_t kArea = 0x30, kFireFrames = 0x3A, kFireLasts = 0x60;
constexpr uint16_t kBlastEvery = 4, kCrackleEvery = 16;
constexpr uint8_t kBlastPriority = 0x40, kBlastFlags = 0x3E;
constexpr uint32_t kBlastScript = 0xCADB66;

void make_castle(Task t, const Castle &c, uint16_t frames) {
    t.u16(kFramesLeft) = frames;
    t.set_pointer(kFireArea, kCastleArea);
    if (c.lights) t.start(c.lights);
    t.place(c.x, c.y);
    t.u8(Task::Flags) = kInFront;
    t.show(c.script);
    t.go_on_at(code::kCastle);
}
template <unsigned n> void castle_burns(Task t) { make_castle(t, kCastles[n - 1], kBurnsAfter); }
template <unsigned n> void castle_stands(Task t) { make_castle(t, kCastles[n - 1], kStandsFor); }

void run_castle(Task t) {
    if (t.u16(kFramesLeft) == 0) return;
    const uint16_t left = --t.u16(kFramesLeft);
    if (left == kFireAt)
        if (const auto fire = t.start(code::kFireStart, scene_task::TaskList::kDefaultPriority))
            fire->set_pointer(kArea, wram::u16(0x7F0000 + t.record() + kFireArea) | uint32_t(t.u8(kFireArea + 2)) << 16);
    if (left >= kBlinksFrom || (left & 1)) t.draw();
}

// ---- the fire ----

// The blasts' tiles go to the video memory in two blocks, a frame each, and then it burns.
constexpr boss_shared::TileBlock kBlastTiles[] = {{0xCAD2F3, 0x7000}, {0xCAD6F5, 0x7200}};

void load_blast_tiles(Task t) {
    flow::then(flow::Step::StoryFireSecondBlock, t.record());
    BossEngine::upload_tiles(kBlastTiles[0]);
}

void run_fire(Task t) {
    if (t.waited(kFireFrames)) return t.end();
    const uint16_t left = t.u16(kFireFrames);
    if (left % kBlastEvery) return;
    if (left % kCrackleEvery == 0) sound::play(sound::Effect::BlastCrackle);
    const auto blast = t.start(code::kBlastStart, kBlastPriority);
    if (!blast) return;
    const uint32_t area = t.u16(kArea) | uint32_t(t.u8(kArea + 2)) << 16;
    const auto somewhere = [area](unsigned axis) {
        return uint16_t(scene_random::below(wram::rom16(area + 4 * axis)) - wram::rom16(area + 4 * axis + 2));
    };
    const uint16_t x = uint16_t(t.u16(Task::X) + somewhere(0));
    blast->place(x, uint16_t(t.u16(Task::Y) + somewhere(1)));
}

void start_blast(Task t) {
    t.u8(Task::Flags) = kBlastFlags;
    t.show(kBlastScript);
    t.go_on_at(code::kBlast);
}

void run_blast(Task t) {
    if (t.draw()) t.end();
}

// ---- the way to the next castle ----

struct Way {
    uint16_t code, frames;     // until it appears
    uint16_t x, y;
    uint32_t script, colours;
};
constexpr Way kWays[] = {
    {0x313C, 0x60, 0x80, 0xC8, 0xC7FF17, 0xCBE5E2},
    {0x31A0, 0xC0, 0xB4, 0x98, 0xC7FF28, 0xCBE6C2},
    {0x3204, 0xC0, 0x80, 0x32, 0xC7FF31, 0xCBE502},
    {0x3268, 0xC0, 0x50, 0x98, 0xC7FF5A, 0xCBE4E2},
    {0x32CC, 0xC0, 0x80, 0x98, 0xC7FF5F, 0xCBE6A2},
};
constexpr uint16_t kUntilWay = 0x30, kWayFrames = 0x32, kWayBlinks = 0x40;
constexpr uint16_t kWayColours = 0x100;                // rows of the palette buffer

template <unsigned n> void show_way_to(Task t) {
    const Way &w = kWays[n - 1];
    t.u16(kUntilWay) = w.frames;
    t.u16(kWayFrames) = 0;
    t.place(w.x, w.y);
    t.u8(Task::Flags) = kInFront;
    t.show(w.script);
    scene::copy_colours(w.colours, kWayColours);
    t.go_on_at(code::kWay);
}

void run_way(Task t) {
    if (t.u16(kUntilWay)) {
        --t.u16(kUntilWay);
        return;
    }
    if (t.u16(kWayFrames) < kWayBlinks && (++t.u16(kWayFrames) & 1)) return;
    t.draw();
}

// ---- the castles' lights ----

void light(uint32_t colours, uint16_t row) { scene::copy_colours(colours, row); }

void castle1_lights(Task) {
    constexpr uint32_t kLights[] = {0xCBE602, 0xCBE522, 0xCBE542, 0xCBE562};
    const uint16_t frame = scene::frame_count();
    if (frame % 16 == 0) light(kLights[frame / 16 % 4], 0x120);
}

void castle2_lights(Task) {
    constexpr uint32_t kLights[] = {0xCBE622, 0xCBE5C2};
    const uint16_t frame = scene::frame_count();
    if (frame % 16 == 0) light(kLights[frame / 16 % 2], 0x140);
}

void castle5_lights(Task) {
    constexpr uint16_t kRow = 0x1A0;
    switch (scene::frame_count() % 64) {
    case 0x02: return light(0xCBE682, kRow);
    case 0x16: return light(0xCBE582, kRow);
    case 0x2B: return light(0xCBE5A2, kRow);
    }
}

// ---- the screen ----

void show_map(Task t) {
    scene_screen::turn_off();
    scene::load_graphics(kGraphics);
    t.start(scene::kFadeIn);
}

void open_first(Task t) {
    scene_screen::turn_off();
    scene::play_music(kOpeningSongs, kOpeningTune);
    show_map(t);
    for (uint16_t c : {kWays[0].code, kCastles[0].stands, kCastles[1].stands, kCastles[3].stands, kCastles[4].stands,
                       kCastles[2].stands})
        t.start(c);
    t.u16(Task::Wait) = kFirstFrames;
    t.go_on_at(code::kWatchFirst);
}

void open_story(Task t, std::initializer_list<uint16_t> tasks) {
    for (uint16_t c : tasks) t.start(c);
    scene_screen::turn_off();
    scene::play_music(kStorySongs, kStoryTune);
    show_map(t);
    t.u16(Task::Wait) = kFrames;
    t.go_on_at(code::kWatch);
}
void open_after_world1(Task t) {
    open_story(t, {kWays[1].code, kCastles[0].burns, kCastles[1].stands, kCastles[3].stands, kCastles[4].stands,
                   kCastles[2].stands});
}
void open_after_world2(Task t) {
    open_story(t, {kWays[2].code, kCastles[1].burns, kCastles[3].stands, kCastles[4].stands, kCastles[2].stands});
}
void open_after_world3(Task t) {
    open_story(t, {kWays[3].code, kCastles[3].stands, kCastles[4].stands, kCastles[2].burns});
}
void open_after_world4(Task t) { open_story(t, {kWays[4].code, kCastles[3].burns, kCastles[4].stands}); }

// Until the time is up or a button is pressed.
void watch(Task t, uint16_t then) {
    scroll_sky();
    if (scene::fading()) return;
    if (!scene::confirmed() && !t.waited()) return;
    t.u16(Task::Wait) = kFadeFrames;
    sound::send_volume();
    t.start(scene::kFadeOut);
    t.go_on_at(then);
}
void watch_first(Task t) { watch(t, code::kLeaveFirst); }
void watch_story(Task t) { watch(t, code::kLeave); }

void leave_first(Task t) {
    scroll_sky();
    if (!t.waited()) return;
    wram::u16(wram::addr::PasswordIndex) = 0;
    t.leave_for(code::kNewGame);
}

void leave_story(Task t) {
    scroll_sky();
    if (t.waited()) t.leave_for(code::kNextStage);
}

}  // namespace

void upload_second_blast_tiles(uint16_t record) {
    flow::then(flow::Step::StoryFireStart, record);
    BossEngine::upload_tiles(kBlastTiles[1]);
}

void start_fire(uint16_t record) {
    const Task t(record);
    t.u16(kFireFrames) = kFireLasts;
    t.go_on_at(code::kFire);
}

void scroll_sky() {
    if (scene::frame_count() & 1) ++wram::u16(kSkyScroll);
}

}  // namespace story_map

namespace {
using namespace story_map;
constexpr scene::Step kSteps[] = {
    {0x2D5F, open_first},
    {code::kWatchFirst, watch_first},
    {code::kLeaveFirst, leave_first},
    {0x2EDB, castle_burns<1>},
    {0x2EE6, castle_stands<1>},
    {0x2F4C, castle_burns<2>},
    {0x2F57, castle_stands<2>},
    {0x2FBD, castle_burns<3>},
    {0x2FC8, castle_stands<3>},
    {0x301D, castle_burns<4>},
    {0x3028, castle_stands<4>},
    {0x307D, castle_burns<5>},
    {0x3088, castle_stands<5>},
    {code::kCastle, run_castle},
    {0x313C, show_way_to<1>},
    {0x31A0, show_way_to<2>},
    {0x3204, show_way_to<3>},
    {0x3268, show_way_to<4>},
    {0x32CC, show_way_to<5>},
    {code::kWay, run_way},
    {code::kFireStart, load_blast_tiles},
    {code::kFire, run_fire},
    {code::kBlastStart, start_blast},
    {code::kBlast, run_blast},
    {0x3473, castle1_lights},
    {0x34DB, castle2_lights},
    {0x3515, castle5_lights},
    {0x356E, open_after_world1},
    {0x35D8, open_after_world2},
    {0x362F, open_after_world3},
    {0x3675, open_after_world4},
    {code::kWatch, watch_story},
    {code::kLeave, leave_story},
};
}  // namespace
const scene::Steps scene::steps::kStoryMap(kSteps);
