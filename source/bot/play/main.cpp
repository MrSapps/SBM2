// The bot plays the game: see kUsage.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "agent.hpp"
#include "boss_view.hpp"
#include "capture.hpp"
#include "game/game.hpp"
#include "game/state.hpp"
#include "app/game_data.hpp"
#include "app/recording.hpp"
#include "referee.hpp"
#include "run_ahead.hpp"
#include "scenario.hpp"

namespace {

const char kUsage[] =
    "bot ASSETS --after RECORDING [--take N] [options]\n"
    "bot ASSETS --scenario FILE [options]\n"
    "Plays on from where a recorded game (or its first N frames) ends. The bot does not know the menus.\n"
    "Or plays a scenario (test/README.md): one stage, or more, from a moment in it. It has to get through without a death.\n"
    "  --frames N        at most that many frames (3600)\n"
    "  --until XX        until the stage with this number (hex) begins\n"
    "  --stop-early      until the next stage or a death\n"
    "  --tail N          then go on that long without touching the pad (the ending)\n"
    "  --goal GOAL       powerups+exit (source/bot/goap.hpp)\n"
    "  --seed N          wait 0 to 63 frames at each stage start, chosen by N: another playthrough\n"
    "  --record FILE     record the game, from its start\n"
    "  --expect FILE     stop at the first pad that is not that of this recording, with status 1\n"
    "  --views N         do not play: print what the bot would see, every N frames of the recording\n"
    "  --verbose         say what the oracle answers\n"
    "Status 0: done; 1: a death with --stop-early or in a scenario, or a pad that was not expected; 2: bad use.\n";

struct Options {
  const char *data = nullptr, *after = nullptr, *scenario = nullptr, *record = nullptr, *expect = nullptr, *goal = "powerups+exit";
  long take = -1;
  int frames = 3600, until = -1, tail = 0, seed = 0, views = 0;
  bool stopEarly = false, verbose = false;
};

bool parse(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
    if (a == "--stop-early") { o.stopEarly = true; continue; }
    if (a == "--verbose") { o.verbose = true; continue; }
    if (a[0] != '-') {
      if (o.data) return false;
      o.data = argv[i];
      continue;
    }
    if (!value) return false;
    if (a == "--after") o.after = value;
    else if (a == "--scenario") o.scenario = value;
    else if (a == "--take") o.take = std::atol(value);
    else if (a == "--frames") o.frames = std::atoi(value);
    else if (a == "--until") o.until = int(std::strtol(value, nullptr, 16));
    else if (a == "--tail") o.tail = std::atoi(value);
    else if (a == "--goal") o.goal = value;
    else if (a == "--seed") o.seed = std::atoi(value);
    else if (a == "--record") o.record = value;
    else if (a == "--views") o.views = std::atoi(value);
    else if (a == "--expect") o.expect = value;
    else return false;
    i++;
  }
  return o.data && !o.after != !o.scenario;
}

using recording::Pads;

// (the enemies' choices depend on how long the stage has run)
int seedWait(int seed, int stage) {
  if (seed <= 0) return 0;
  uint32_t h = uint32_t(uint64_t(seed) * 2654435761u + uint64_t(stage) * 40503u);
  h = uint32_t(uint64_t(h ^ (h >> 15)) * 2246822519u);
  return int((h >> 13) % 64);
}

class Player {
 public:
  Player(const Options& o, GameState& state)
      : o_(o), state_(state), ahead_(state, picture_), bosses_(state), referee_(state, [this](const std::string& s) { say(s); }), agent_(goal(o.goal)) {
    agent_.verbose = o.verbose;
  }

  // What the bot would see, every so many frames of a recorded game.
  int views(const Pads& pads) {
    game::use(state_, picture_);
    game::start();
    boss_watch::watcher = &bosses_;
    for (const uint16_t pad : pads) {
      game::run_logic();
      bosses_.nextFrame();
      if (frame_++ % o_.views == 0) std::printf("%s%s\n", sbm2::encodeWorld(sbm2::captureWorld(state_, frame_)).c_str(), bosses_.lines().c_str());
      game::end_frame(pad);
    }
    return 0;
  }

  // The recorded game, then the bot's. The program's status.
  int play(Pads pads, const Pads& expected) {
    game::use(state_, picture_);
    game::start();
    for (const uint16_t pad : pads) {
      game::run_logic();
      game::end_frame(pad);
    }
    boss_watch::watcher = &bosses_;
    game::run_logic();
    return playOn(std::move(pads), expected);
  }

  // A scenario, then the bot. Its status: 0 if it got to where it had to.
  int play(const sbm2::Scenario& scenario) {
    game::use(state_, picture_);
    game::start();
    game::run_logic();
    scenario.enter(state_);
    boss_watch::watcher = &bosses_;
    game::run_logic();
    while (!referee_.plays()) skip(0);
    for (size_t frame = 0; frame < scenario.pads.size(); frame++) {
      if (scenario.isLate(frame)) ++state_.frame.shown;
      skip(scenario.pads[frame]);
    }
    const int status = playOn({}, {});
    return status ? status : referee_.stage() == o_.until ? 0 : 1;
  }

 private:
  void next(uint16_t pad) {
    game::end_frame(pad);
    game::run_logic();
  }

  // A frame before the bot's.
  void skip(uint16_t pad) {
    bosses_.nextFrame();
    agent_.watch(state_);
    next(pad);
  }

  // The bot plays, from the pad of this frame on; `pads` are those of the game so far.
  int playOn(Pads pads, const Pads& expected) {
    int status = -1;
    while (status < 0) {
      const uint16_t pad = choose(status);
      if (status >= 0) break;
      pads.push_back(pad);
      if (!expected.empty()) status = compare(pads, expected);
      std::fflush(stdout);
      if (status < 0) next(pad);
    }
    if (o_.record) recording::save(o_.record, pads);
    say("END deaths " + std::to_string(referee_.deaths()) + ", " + std::to_string(ahead_.runs()) + " runs ahead of " +
        std::to_string(ahead_.frames()) + " frames");
    return status;
  }

  static sbm2::Goal goal(const char* text) {
    sbm2::Goal g;
    if (!sbm2::Goal::parse(text, g)) {
      std::fprintf(stderr, "bad goal %s\n", text);
      std::exit(2);
    }
    return g;
  }

  void say(const std::string& text) { std::printf("%6d %s\n", frame_, text.c_str()); }

  // The last pad against the expected one. -1: as expected so far.
  int compare(const Pads& pads, const Pads& expected) {
    const size_t at = pads.size() - 1;
    if (at < expected.size() && pads[at] != expected[at]) {
      char b[96];
      std::snprintf(b, sizeof b, "DIFFERENT pad %zu is %04X, not %04X", at, pads[at], expected[at]);
      say(b);
      return 1;
    }
    if (pads.size() < expected.size()) return -1;
    say("SAME all " + std::to_string(pads.size()) + " pads are as expected");
    return 0;
  }

  // The pad of this frame; the status, if the game ends here.
  uint16_t choose(int& status) {
    if (frame_ >= o_.frames) return status = 0;
    const int before = referee_.stage();
    if (handsOffUntil_ < 0 && referee_.newStage()) {
      char b[64];
      std::snprintf(b, sizeof b, "STAGE %02X hearts %02X", referee_.stage(), referee_.hearts());
      say(b);
      if (referee_.stage() == o_.until || (before >= 0 && o_.stopEarly && o_.until < 0)) {
        if (o_.tail <= 0) return status = 0;
        handsOffUntil_ = frame_ + o_.tail;
      } else if (const int wait = seedWait(o_.seed, referee_.stage())) {
        waitUntil_ = frame_ + wait;
      }
    }
    if (handsOffUntil_ >= 0) {
      if (++frame_ >= handsOffUntil_) status = 0;
      return 0;
    }
    if (referee_.died(frame_) && o_.stopEarly) {
      status = 1;
      return 0;
    }
    bosses_.nextFrame();
    uint16_t pad = 0;
    if (frame_ >= waitUntil_) {
      pad = agent_.frame(state_, frame_, ahead_, bosses_.lines().c_str());
      std::fputs(agent_.takeLog().c_str(), stdout);
    }
    frame_++;
    return pad;
  }

  const Options& o_;
  GameState& state_;
  video::Picture picture_;
  sbm2::RunAhead ahead_;
  sbm2::BossView bosses_;
  sbm2::Referee referee_;
  sbm2::Agent agent_;
  int frame_ = 0, waitUntil_ = 0, handsOffUntil_ = -1;
};

}  // namespace

int main(int argc, char** argv) {
  Options o;
  if (!parse(argc, argv, o)) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  static GameState state;
  if (o.scenario) {
    sbm2::Scenario scenario;
    std::string why;
    if (!game_data::load(o.data)) return 2;
    if (!scenario.load(o.scenario, why)) return std::fprintf(stderr, "%s\n", why.c_str()), 2;
    o.frames = scenario.frames;
    o.until = scenario.until;
    o.stopEarly = true;
    return Player(o, state).play(scenario);
  }
  Pads pads, expected;
  if (!game_data::load(o.data) || !recording::load(o.after, pads) || (o.expect && !recording::load(o.expect, expected))) return 2;
  if (o.take >= 0 && size_t(o.take) < pads.size()) pads.resize(size_t(o.take));
  if (o.views > 0) return Player(o, state).views(pads);
  return Player(o, state).play(std::move(pads), expected);
}
