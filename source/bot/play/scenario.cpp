#include "scenario.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

#include "game/flow.hpp"
#include "game/game_flow.hpp"

namespace sbm2 {
namespace {

constexpr int kEnding = 0x60;           // counts as a world

constexpr struct { const char* name; PlayerKit::Count count; } kThings[] = {
    {"speeds", &PlayerKit::speeds}, {"bombs", &PlayerKit::bombs}, {"flames", &PlayerKit::flames},
    {"pierce_bombs", &PlayerKit::pierce_bombs}, {"remote_bombs", &PlayerKit::remote_bombs},
    {"power_bombs", &PlayerKit::power_bombs}, {"jelly_bombs", &PlayerKit::jelly_bombs}, {"hearts", &PlayerKit::hearts},
    {"bomb_pass", &PlayerKit::bomb_pass}, {"block_pass", &PlayerKit::block_pass}, {"gloves", &PlayerKit::gloves},
    {"kicks", &PlayerKit::kicks},
};
constexpr struct { const char* name; uint8_t kind; } kBombs[] = {
    {"plain", 0}, {"remote", 1}, {"power", 2}, {"pierce", 4}, {"jelly", 8},
};

// "3-1", or "ending".
bool stageOf(const std::string& text, int& stage) {
  if (text == "ending") return stage = kEnding, true;
  if (text.size() != 3 || text[1] != '-' || text[0] < '1' || text[0] > '5' || text[2] < '1' || text[2] > '8') return false;
  stage = (text[0] - '0') << 4 | (text[2] - '1');
  return true;
}

// "bombs 9, flames 4"
bool carried(std::istringstream& in, PlayerKit& kit) {
  std::string name, count;
  while (in >> name >> count) {
    const auto thing = std::find_if(std::begin(kThings), std::end(kThings), [&](const auto& t) { return name == t.name; });
    const int n = std::atoi(count.c_str());
    if (thing == std::end(kThings) || n < 1 || n > 255) return false;
    kit.*thing->count = uint8_t(n);
  }
  return in.eof();
}

// The bombs it places: of the last kind it has picked up.
bool bombKind(const std::string& name, uint8_t& kind) {
  for (const auto& b : kBombs) if (name == b.name) return kind = b.kind, true;
  return false;
}

}  // namespace

bool Scenario::load(const char* path, std::string& why) {
  *this = {};
  std::ifstream file(path);
  if (!file) return why = std::string("can't read ") + path, false;
  int number = 0;
  for (std::string line; std::getline(file, line);) {
    number++;
    std::istringstream in(line.substr(0, line.find('#')));
    std::string key, word;
    if (!(in >> key)) continue;
    bool good = true;
    if (key == "pads") {
      good = recording::read(file, pads);
    } else if (key == "carries") {
      good = carried(in, kit);
    } else if (key == "lost" || key == "slow") {
      // (tools/scenarios.sh)
    } else {
      in >> word;
      const long n = std::atol(word.c_str());
      if (key == "stage") good = stageOf(word, stage);
      else if (key == "until") good = stageOf(word, until);
      else if (key == "places") good = bombKind(word, kit.bomb_kind);
      else if (key == "lives") lives = uint16_t(n);
      else if (key == "random") random = uint16_t(n);
      else if (key == "within") frames = int(n);
      else if (key == "late") late.push_back(size_t(n));
      else good = false;
    }
    if (!good) return why = std::string(path) + ": line " + std::to_string(number) + " makes no sense", false;
  }
  if (stage >= 0 && until > stage && frames > 0) return true;
  return why = std::string(path) + ": needs a stage, a later one to get to and a number of frames", false;
}

void Scenario::enter(GameState& state) const {
  constexpr uint16_t kHasKit = 0x8000;
  PlayerKit& kept = state.player.kept_kit;
  kept = kit;
  kept.level = kept.speeds;
  kept.bombs_left = kept.bombs;
  kept.range = kept.flames;
  state.player.continues = kHasKit;
  state.mode.flags = 0;
  state.mode.lives = lives;
  state.random.seed = random;
  state.stage.number = uint16_t(stage);
  flow::clear();
  core::GameFlow::start_stage();
}

bool Scenario::isLate(size_t frame) const { return std::find(late.begin(), late.end(), frame) != late.end(); }

}  // namespace sbm2
