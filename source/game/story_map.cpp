// The map of the five worlds: see story_map.hpp.
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "flow.hpp"
#include "story_map.hpp"

#include <initializer_list>

#include "scene.hpp"
#include "screens.hpp"
#include "scene_random.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "state.hpp"
#include "data.hpp"

namespace story_map {
namespace {

using scene::Task;

// The steps that others go on to.
void run_castle(Task t), load_blast_tiles(Task t), start_blast(Task t), run_blast(Task t), run_way(Task t);
void watch_first(Task t), watch_story(Task t), leave_first(Task t), leave_story(Task t), run_fire(Task t);

constexpr sound::Music kOpeningSongs = sound::Music::Title, kStorySongs = sound::Music::Menus;
constexpr int kOpeningTune = 1, kStoryTune = 0;
constexpr scene::Graphics kGraphics = {data::Name::SceneBanksStory, data::Name::ScenePalettesStory, data::Name::SceneBlocksStory};
constexpr uint16_t kFirstFrames = 0x0100, kFrames = 0x0180, kFadeFrames = 0x40;

// ---- the castles ----

struct Castle {
    uint16_t x, y;
    data::Ref script;
    Task::State lights;        // its blinking ones, or none
};
constexpr Castle kCastles[] = {
    {0x80, 0xA0, data::Name::StoryMapCastleScript1, castle1_lights},
    {0xB4, 0x70, data::Name::StoryMapCastleScript2, castle2_lights},
    {0x80, 0x40, data::Name::StoryMapCastleScript3, nullptr},
    {0x50, 0x70, data::Name::StoryMapCastleScript4, nullptr},
    {0x80, 0x70, data::Name::StoryMapCastleScript5, castle5_lights},
};
constexpr uint8_t kInFront = 0x30;                    // its look

// How long a castle is there: one that stands, longer than anybody watches.
constexpr uint16_t kBurnsAfter = 0x80, kStandsFor = 0xFFFF;
constexpr uint16_t kFireAt = 0x60, kBlinksFrom = 0x20;

// Where the blasts of a fire go (a record of the data: the range and the middle in x, then in y).
constexpr data::Ref kCastleArea = data::Name::StoryMapCastleArea;
constexpr uint16_t kFireLasts = 0x60;
constexpr uint16_t kBlastEvery = 4, kCrackleEvery = 16;
constexpr uint8_t kBlastPriority = 0x40, kBlastFlags = 0x3E;
constexpr data::Ref kBlastScript = data::Name::StoryMapBlastScript;

void make_castle(Task t, const Castle &c, uint16_t frames) {
    t->wait = frames;
    if (c.lights) t.start(c.lights);
    t.place(c.x, c.y);
    t->look = kInFront;
    t.show(c.script);
    t.go_on(run_castle);
}
template <unsigned n> void castle_burns(Task t) { make_castle(t, kCastles[n - 1], kBurnsAfter); }
template <unsigned n> void castle_stands(Task t) { make_castle(t, kCastles[n - 1], kStandsFor); }

void run_castle(Task t) {
    if (t->wait == 0) return;
    const uint16_t left = --t->wait;
    if (left == kFireAt) t.start(load_blast_tiles);
    if (left >= kBlinksFrom || (left & 1)) t.draw();
}

// ---- the fire ----

// The blasts' tiles go to tile memory in two blocks, a frame each, and then it burns.
constexpr boss_shared::TileBlock kBlastTiles[] = {{data::Name::BossBlastTilesUpper, 0x7000}, {data::Name::BossBlastTilesLower, 0x7200}};

void load_blast_tiles(Task t) {
    flow::then(flow::Step::StoryFireSecondBlock, t.number());
    BossEngine::upload_tiles(kBlastTiles[0]);
}

void run_fire(Task t) {
    if (t.waited()) return t.end();
    const uint16_t left = t->wait;
    if (left % kBlastEvery) return;
    if (left % kCrackleEvery == 0) sound::play(sound::Effect::BlastCrackle);
    const auto blast = t.start(start_blast, kBlastPriority);
    if (!blast) return;
    const auto somewhere = [](unsigned axis) {
        const data::Pair range = data::pairs(kCastleArea)[axis];          // how wide, and how far it starts before the middle
        return uint16_t(scene_random::below(range.x) - range.y);
    };
    const uint16_t x = uint16_t(t->x + somewhere(0));
    blast->place(x, uint16_t(t->y + somewhere(1)));
}

void start_blast(Task t) {
    t->look = kBlastFlags;
    t.show(kBlastScript);
    t.go_on(run_blast);
}

void run_blast(Task t) {
    if (t.draw()) t.end();
}

// ---- the way to the next castle ----

struct Way {
    uint16_t frames;           // until it appears
    uint16_t x, y;
    data::Ref script, colours;
};
constexpr Way kWays[] = {
    {0x60, 0x80, 0xC8, data::Name::StoryMapWayScript1, data::Name::StoryMapWayColours1},
    {0xC0, 0xB4, 0x98, data::Name::StoryMapWayScript2, data::Name::StoryMapWayColours2},
    {0xC0, 0x80, 0x32, data::Name::StoryMapWayScript3, data::Name::StoryMapWayColours3},
    {0xC0, 0x50, 0x98, data::Name::StoryMapWayScript4, data::Name::StoryMapWayColours4},
    {0xC0, 0x80, 0x98, data::Name::StoryMapWayScript5, data::Name::StoryMapWayColours5},
};
constexpr uint16_t kWayBlinks = 0x40;
constexpr int kWayColours = 128;

template <unsigned n> void show_way_to(Task t) {
    const Way &w = kWays[n - 1];
    t->wait = w.frames;
    t.place(w.x, w.y);
    t->look = kInFront;
    t.show(w.script);
    scene::copy_colours(w.colours, kWayColours);
    t.go_on(run_way);
}

void run_way(Task t) {
    if (t->wait) {
        --t->wait;
        return;
    }
    uint16_t &frames_shown = t.own<uint16_t>();
    if (frames_shown < kWayBlinks && (++frames_shown & 1)) return;
    t.draw();
}

}  // namespace

// ---- the castles' lights ----

namespace {
void light(uint32_t colours, int first) { scene::copy_colours(colours, first); }
}  // namespace

void castle1_lights(Task) {
    constexpr data::Ref kLights[] = {data::Name::StoryMapCastleLights1, data::Name::StoryMapCastleLights2, data::Name::StoryMapCastleLights3, data::Name::StoryMapCastleLights4};
    const uint16_t frame = scene::frame_count();
    if (frame % 16 == 0) light(kLights[frame / 16 % 4], 144);
}

void castle2_lights(Task) {
    constexpr data::Ref kLights[] = {data::Name::StoryMapCastleLights5, data::Name::StoryMapCastleLights6};
    const uint16_t frame = scene::frame_count();
    if (frame % 16 == 0) light(kLights[frame / 16 % 2], 160);
}

void castle5_lights(Task) {
    constexpr int kRow = 208;
    switch (scene::frame_count() % 64) {
    case 0x02: return light(data::at(data::Name::StoryMapLightA), kRow);
    case 0x16: return light(data::at(data::Name::StoryMapLightB), kRow);
    case 0x2B: return light(data::at(data::Name::StoryMapLightC), kRow);
    }
}

namespace {

// ---- the screen ----

void show_map(Task t) {
    scene_screen::turn_off();
    scene::load_graphics(kGraphics);
    t.start(scene::fade_in);
}

void open_first(Task t) {
    scene_screen::turn_off();
    scene::play_music(kOpeningSongs, kOpeningTune);
    show_map(t);
    for (const Task::State c : {show_way_to<1>, castle_stands<1>, castle_stands<2>, castle_stands<4>, castle_stands<5>,
                               castle_stands<3>})
        t.start(c);
    t->wait = kFirstFrames;
    t.go_on(watch_first);
}

void open_story(Task t, std::initializer_list<Task::State> tasks) {
    for (const Task::State c : tasks) t.start(c);
    scene_screen::turn_off();
    scene::play_music(kStorySongs, kStoryTune);
    show_map(t);
    t->wait = kFrames;
    t.go_on(watch_story);
}
void open_after_world1(Task t) {
    open_story(t, {show_way_to<2>, castle_burns<1>, castle_stands<2>, castle_stands<4>, castle_stands<5>,
                   castle_stands<3>});
}
void open_after_world2(Task t) {
    open_story(t, {show_way_to<3>, castle_burns<2>, castle_stands<4>, castle_stands<5>, castle_stands<3>});
}
void open_after_world3(Task t) {
    open_story(t, {show_way_to<4>, castle_stands<4>, castle_stands<5>, castle_burns<3>});
}
void open_after_world4(Task t) { open_story(t, {show_way_to<5>, castle_burns<4>, castle_stands<5>}); }

// Until the time is up or a button is pressed.
void watch(Task t, Task::State then) {
    scroll_sky();
    if (scene::fading()) return;
    if (!scene::confirmed() && !t.waited()) return;
    t->wait = kFadeFrames;
    sound::fade_out_music();
    t.start(scene::fade_out);
    t.go_on(then);
}
void watch_first(Task t) { watch(t, leave_first); }
void watch_story(Task t) { watch(t, leave_story); }

void leave_first(Task t) {
    scroll_sky();
    if (!t.waited()) return;
    g_state->password.index = 0;
    t.leave_for(scene::Next::NewGame);
}

void leave_story(Task t) {
    scroll_sky();
    if (t.waited()) t.leave_for(scene::Next::Stage);
}

}  // namespace

void last_castle_burns(Task t) { castle_burns<5>(t); }

void upload_second_blast_tiles(uint16_t task) {
    flow::then(flow::Step::StoryFireStart, task);
    BossEngine::upload_tiles(kBlastTiles[1]);
}

void start_fire(uint16_t task) {
    const Task t(task);
    t->wait = kFireLasts;
    t.go_on(run_fire);
}

void scroll_sky() {
    if (scene::frame_count() & 1) ++g_state->scene.scroll1_y;
}

}  // namespace story_map

void screens::story_map(Task t) { ::story_map::open_first(t); }
void screens::story_after_world1(Task t) { ::story_map::open_after_world1(t); }
void screens::story_after_world2(Task t) { ::story_map::open_after_world2(t); }
void screens::story_after_world3(Task t) { ::story_map::open_after_world3(t); }
void screens::story_after_world4(Task t) { ::story_map::open_after_world4(t); }
