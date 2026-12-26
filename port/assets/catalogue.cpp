#include "catalogue.hpp"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <set>

#include "code_ranges.hpp"
#include "samples.hpp"
#include "sound_parts.hpp"
#include "tables.hpp"
#include "tiles.hpp"

namespace assets {
namespace {

constexpr uint32_t kTilesInBlock = 256, kColoursInRow = 16;
constexpr int kWorlds = 5, kLevels = 8, kArenas = 12;

std::string numbered(const std::string &name, int n) {
    char b[16];
    std::snprintf(b, sizeof b, "_%02d", n);
    return name + b;
}

class Rom {
public:
    explicit Rom(const Bytes &data) : data_(data) {}
    uint8_t u8(uint32_t a) const { return data_[a & (kRomSize - 1)]; }
    uint16_t u16(uint32_t a) const { return uint16_t(u8(a) | u8(a + 1) << 8); }
    uint32_t u24(uint32_t a) const { return u16(a) | uint32_t(u8(a + 2)) << 16; }
    static bool holds(uint32_t a) { return a >= kRomBase && a < kRomBase + kRomSize; }
    const Bytes &data() const { return data_; }

private:
    const Bytes &data_;
};

// The colours a picture is shown in: 256 of them, and the row each tile takes.
struct Look {
    std::vector<uint32_t> palette = std::vector<uint32_t>(256, 0);
    std::vector<uint8_t> rows;
};

uint32_t to_rgb(uint16_t c) {
    const auto wide = [](int v) { return uint32_t(v << 3 | v >> 2); };
    return wide(c & 31) << 16 | wide(c >> 5 & 31) << 8 | wide(c >> 10 & 31);
}

// Which palette row each tile of a picture layer takes, by the words of its maps.
class Votes {
public:
    void add(uint16_t word) { ++count_[word & 0x3FF][word >> 10 & 7]; }
    // Tiles nobody shows take the row most others do.
    std::vector<uint8_t> rows(unsigned first_tile) const {
        std::vector<uint8_t> out(kTilesInBlock);
        std::vector<int> all(8);
        for (const auto &tile : count_) for (const auto &row : tile.second) all[row.first] += row.second;
        const int usual = int(std::max_element(all.begin(), all.end()) - all.begin());
        for (unsigned t = 0; t < kTilesInBlock; t++) {
            out[t] = uint8_t(usual);
            const auto tile = count_.find(uint16_t(first_tile + t));
            if (tile == count_.end()) continue;
            int most = 0;
            for (const auto &row : tile->second) if (row.second > most) { most = row.second; out[t] = uint8_t(row.first); }
        }
        return out;
    }

private:
    std::map<uint16_t, std::map<int, int>> count_;
};

class Catalogue {
public:
    explicit Catalogue(const Bytes &data) : rom_(data), tables_(data) {}

    std::vector<Asset> make() {
        previews();
        stages();
        stage_objects();
        characters();
        scenes();
        bosses();
        layers();
        small_pictures();
        world_tiles();
        more_colours();
        add({Kind::Text, 0xCC81E4, 807, "credits.txt", {}, {}, {}});
        sounds();
        fit_together();
        fill_gaps();
        return finish();
    }

private:
    // ---- the parts of the game ----

    // The stage's number has its world, from 1, and its level, from 0.
    std::string stage_name(int stage) const { return std::to_string(stage >> 4) + "-" + std::to_string((stage & 15) + 1); }

    void stages() {
        for (int world = 1; world <= kWorlds; world++)
            for (int level = 0; level < kLevels; level++) stage(false, world << 4 | level, "stages/" + stage_name(world << 4 | level));
        // Maps no stage has.
        for (const uint32_t record : {0xC38FA6u, 0xC42105u, 0xC44A82u, 0xC4724Bu}) map(record, "unused/map_" + address_text(record), nullptr);
        for (int arena = 0; arena < kArenas; arena++) stage(true, arena, numbered("battle/arena", arena + 1));
    }

    // The tables of stage_setup.cpp and palette.cpp.
    void stage(bool battle, int number, const std::string &name) {
        const uint32_t n = uint32_t(number);
        const uint32_t objects = rom_.u24((battle ? 0xC5F643u : 0xC5F66Du) + 3 * n);
        const uint32_t tiles = rom_.u24((battle ? 0xC5F793u : 0xC5F86Bu) + 3 * n);
        const uint32_t header = rom_.u24((battle ? 0xC5F9E5u : 0xC5DF41u) + 3 * n);

        Look look = field_look(battle, number, name);
        Votes votes;
        map(rom_.u24(header), name + "_field", &votes);
        map(rom_.u24(header + 3), name + "_layer3", nullptr);
        for (unsigned block = 0; block < 5; block++) {
            look.rows = votes.rows(block * kTilesInBlock);
            packed_tiles(rom_.u24(tiles + 3 * block), 2, kTilesInBlock, "gfx/" + numbered(name + "_tiles", int(block)), look);
        }
        Look sprites;
        load_row(sprites, 0, battle ? word_pointer(0xC1D812, number) : 0xC1DF5C);
        for (uint32_t list = objects; Rom::holds(list) && rom_.u8(list + 2) != 0xFF; list += 3)
            object_tiles(rom_.u24(list), "gfx/" + name + "_sprites", sprites);
    }

    uint32_t word_pointer(uint32_t table, int n) const { return 0xC10000u | rom_.u16(table + 2 * uint32_t(n)); }

    Look field_look(bool battle, int number, const std::string &name) {
        Look look;
        load_row(look, 0, 0xC1DCBE);
        load_row(look, 5, 0xC1E05C);
        if (battle) {
            colours(word_pointer(0xC1D7FA, number), 2, "colours/" + name);
            colours(word_pointer(0xC1D812, number), 4, "colours/" + name + "_sprites");
            for (uint32_t r = 0; r < 2; r++) load_row(look, 6 + r, word_pointer(0xC1D7FA, number) + 32 * r);
        } else {
            const uint32_t from = word_pointer(word_pointer(0xC1D82A, number >> 4), number & 15);
            colours(from, 6, "colours/" + name);
            for (uint32_t r = 0; r < 6; r++) load_row(look, 2 + r, from + 32 * r);
        }
        return look;
    }

    // stage_setup.cpp's MapRecord: runs of pieces, the pieces' tiles and types.
    void map(uint32_t record, const std::string &name, Votes *votes) {
        if (!Rom::holds(record)) return;
        const auto part = [&](uint32_t n) { return (record & 0xFF0000) | rom_.u16(record + 2 * n); };
        add({Kind::Bytes, record, 6, "", {}, {}, {}});      // (where the three are)
        const uint32_t runs = part(0), cells = uint32_t(rom_.u8(runs)) * rom_.u8(runs + 1);
        uint32_t at = runs, last = 0;
        std::set<uint32_t> pieces;
        for (uint32_t cell = 0; cell < cells;) {
            at += 2;
            const uint16_t word = rom_.u16(at);
            cell += (word >> 10) + 1u;
            pieces.insert(word & 0x3FF);
            last = std::max<uint32_t>(last, word & 0x3FF);
        }
        add({Kind::MapRuns, runs, at + 2 - runs, "maps/" + name + ".csv", {}, {}, {}});
        add({Kind::Grid16, part(1), 2 * (last + 1), "maps/" + name + "_pieces.csv", {16}, {}, {}});
        add({Kind::Grid8, part(2), last + 1, "maps/" + name + "_types.csv", {16}, {}, {}});
        if (votes) for (uint32_t piece : pieces) votes->add(rom_.u16(part(1) + 2 * piece));
    }

    // stage_objects.cpp: a kind's record names its tile set and its colours.
    void stage_objects() {
        constexpr uint32_t kTileSets = 0xC2DA51, kProperties = 0xC2DAC6, kColours = 0xC1F27C;
        constexpr int kSets = int(kProperties - kTileSets) / 3, kKinds = 48, kPalettes = 48;
        std::map<int, int> colours_of;
        for (int kind = 1; kind < kKinds; kind++) {
            const uint32_t record = rom_.u24(kProperties + 3 * uint32_t(kind));
            if (Rom::holds(record)) colours_of.emplace(rom_.u8(record), rom_.u8(record + 2));
        }
        for (int set = 1; set < kSets; set++) {
            const uint32_t block = rom_.u24(kTileSets + 3 * uint32_t(set));
            Look look;
            const auto known = colours_of.find(set);
            load_row(look, 0, kColours + 32u * uint32_t(known == colours_of.end() || known->second >= kPalettes ? 1 : known->second));
            object_tiles(block, numbered("gfx/objects/set", set), look);
        }
        for (int id = 0; id < kPalettes; id++) colours(kColours + 32u * uint32_t(id), 1, numbered("colours/objects/set", id));
        Look look;
        load_row(look, 0, kColours + 32);
        object_tiles(0xC5A002, "gfx/stage_intro_sprites", look);
    }

    // The players' pictures, and the colours of palette.cpp and character_colours.cpp.
    void characters() {
        Look look;
        constexpr int kChosen = 16, kNormalGame = 16;     // those of the battle menu, then the normal game's
        load_row(look, 0, word_pointer(0xC1D7B0, kNormalGame));
        tiles(0xC50000, 1024, 4, "gfx/players", look);
        for (int c = 0; c <= kNormalGame; c++) {
            const std::string name = c == kNormalGame ? "normal_game" : numbered("character", c);
            colours(word_pointer(0xC1D7B0, c), 1, "colours/players/" + name);
            if (c < kChosen) colours(word_pointer(0xC1D7DA, c), 1, "colours/players/" + name + "_sick");
            colours(word_pointer(0xC1D78E, c), 1, "colours/players/" + name + "_panel");
        }
        for (const auto &c : {std::pair<uint32_t, const char *>{0xC1DD3C, "golden_panel"}, {0xC1DCFC, "golden"}, {0xC1DD1C, "golden_sick"}})
            colours(c.first, 1, std::string("colours/players/") + c.second);
        colours(0xC1DCBE, 1, "colours/text");
        colours(0xC1E05C, 1, "colours/status_bar");
        colours(0xC1DF5C, 2, "colours/world_sprites");
        for (int world = 1; world <= kWorlds; world++) colours(0xC1DF9C + 32u * uint32_t(world), 1, numbered("colours/world_sprites", world));
        colours(0xC1D8C6, 7, "colours/lights_out");
        colours(0xC1D9A6, 7, "colours/lights_on");
    }

    // The screens' lists: six tile blocks, sixteen palette rows, and the pictures made of 16 by 16 tiles.
    void scenes() {
        // Several of them have these.
        add({Kind::Grid8, 0xCB0000, 256, "maps/scenes/blank.csv", {16}, {}, {}});
        add({Kind::Grid16, 0xC7C89A, 2, "maps/scenes/menu_pieces.csv", {16}, {}, {}});
        struct Scene { const char *name; uint32_t banks, palettes, pictures; };
        for (const Scene &s : {Scene{"title", 0xCC6DAB, 0xCC6D7B, 0xCC6DBD}, {"battle_menu", 0xCC6EEA, 0xCC6EBA, 0xCC6DD2},
                               {"continue", 0xCC6F6E, 0xCC6F3E, 0xCC4667}, {"story_map", 0xCC70FD, 0xCC7069, 0xCC7024},
                               {"photo", 0xCC7223, 0xCC71F3, 0xCC71E3}, {"epilogue", 0xCC6F2C, 0xCC6EFC, 0xCC48DF},
                               {"tie", 0xCC6F2C, 0xCC6EFC, 0xCC48F4}, {"intro", 0xCC70FD, 0xCC7039, 0xCC710F},
                               {"intro_second", 0xCC715F, 0xCC712F, 0xCC711F}, {"password", 0xCC6FC0, 0xCC6F90, 0xCC6F80},
                               {"results", 0xCC6EEA, 0xCC6EBA, 0xCC4CD8}, {"results_team", 0xCC6EEA, 0xCC6EBA, 0xCC4CF7},
                               {"champion", 0xCC7012, 0xCC6FE2, 0xCC6FD2}, {"credits", 0xCC70AB, 0xCC70BD, 0xCC70ED},
                               {"wheel", 0xCC7099, 0xCC7171, 0}, {"intro_banner", 0xCC71D1, 0xCC71A1, 0}, {"lottery", 0xCC60F3, 0xCC617A, 0}})
            scene(s.name, s.banks, s.palettes, s.pictures);
        struct Turning { const char *name; uint32_t tiles, map, palettes; };
        for (const Turning &t : {Turning{"banner", 0xC7D906, 0xCD6E7E, 0xCC71A1}, {"lottery_wheel", 0xC4CB55, 0xC4EFC3, 0xCC617A},
                                 {"ending_wheel", 0, 0xCD731E, 0}}) {
            const std::string name = std::string("scenes/") + t.name;
            if (t.tiles) {
                Look look;
                load_row(look, 0, rom_.u24(t.palettes));
                add({Kind::Nibbles, t.tiles, 0x2000, "gfx/" + name + "_plane.png", {}, look.palette, {}});
            }
            add({Kind::Grid8, t.map, 0x400, "maps/" + name + ".csv", {32}, {}, {}});
        }
    }

    void scene(const std::string &name, uint32_t banks, uint32_t palettes, uint32_t pictures) {
        Look look;
        for (uint32_t row = 0; row < 16; row++) {
            const uint32_t from = rom_.u24(palettes + 3 * row);
            load_row(look, row, from);
            colours(from, 1, numbered("colours/scenes/" + name, int(row)));
        }
        Votes votes;
        if (pictures) {
            const uint32_t words = rom_.u24(pictures);
            int n = 0;
            for (uint32_t at = pictures + 3; const uint32_t from = rom_.u24(at); at += 5, n++) {
                if (!Rom::holds(from)) break;
                uint32_t last = 0;
                for (uint32_t i = 0; i < 256; i++) {
                    votes.add(rom_.u16(words + 2u * rom_.u8(from + i)));
                    last = std::max<uint32_t>(last, rom_.u8(from + i));
                }
                add({Kind::Grid8, from, 256, "maps/scenes/" + numbered(name, n) + ".csv", {16}, {}, {}});
                add({Kind::Grid16, words, 2 * (last + 1), "maps/scenes/" + name + "_pieces.csv", {16}, {}, {}});
            }
        }
        for (unsigned bank = 0; bank < 6; bank++) {
            // Four of the background, then two of sprites: their rows are the last eight.
            look.rows = bank < 4 ? votes.rows(bank * kTilesInBlock) : std::vector<uint8_t>(kTilesInBlock, 8);
            packed_tiles(rom_.u24(banks + 3 * bank), 2, kTilesInBlock, "gfx/scenes/" + numbered(name, int(bank)), look);
        }
    }

    // The arenas' small pictures in the battle menu are maps of words.
    void previews() {
        for (int arena = 0; arena < kArenas; arena++)
            packed_grid(rom_.u24(0xCC64F3 + 3u * uint32_t(arena)), "maps/battle/" + numbered("preview", arena + 1));
        packed_grid(0xC4AAB3, "maps/scenes/champion");
        // The list of palettes: two addresses an arena.
        for (int n = 0; n < 2 * kArenas; n++) {
            const uint32_t list = 0xCC6493 + 3u * uint32_t(n), from = rom_.u24(list);
            if (Rom::holds(from)) colours(from, 1, numbered("colours/battle/preview", n));
        }
    }

    // The battle menu's small pictures: a list of {words, map, place}.
    void small_pictures() {
        constexpr uint32_t kList = 0xCC6E37, kEntry = 8, kCells = 256;
        for (uint32_t n = 0, at = kList; Rom::holds(rom_.u24(at)); at += kEntry, n++) {
            const uint32_t words = rom_.u24(at), map = rom_.u24(at + 3);
            uint32_t last = 0;
            for (uint32_t i = 0; i < kCells; i++) last = std::max<uint32_t>(last, rom_.u8(map + i));
            const std::string name = numbered("maps/battle/menu", int(n));
            add({Kind::Grid8, map, kCells, name + ".csv", {16}, {}, {}});
            add({Kind::Grid16, words, 2 * (last + 1), name + "_pieces.csv", {8}, {}, {}});
        }
    }

    // Tiles by world, behind those every stage has.
    void world_tiles() {
        for (int world = 1; world <= kWorlds; world++) {
            Look look;
            load_row(look, 0, word_pointer(word_pointer(0xC1D82A, world), 0));
            const std::string name = "gfx/stages/world_" + std::to_string(world);
            tiles(rom_.u24(0xC5D9A2u + 4 * uint32_t(world)), 8, 4, name + "_upper", look);
            tiles(rom_.u24(0xC5D9B9u + 4 * uint32_t(world)), 8, 4, name + "_lower", look);
        }
        Look look;
        load_row(look, 0, 0xC1DF5C);
        tiles(0xC70000, 12, 4, "gfx/stages/common", look);
    }

    // Those that change while a screen is shown, and the players' in the menus.
    void more_colours() {
        struct Set { uint32_t at, rows; const char *name; };
        for (const Set &c : {Set{0xC1DA9E, 6, "mini_boss"}, {0xC1DB5E, 1, "bosses/final_dark"}, {0xC1DB7E, 4, "battle/moving"}, {0xC1DBFE, 4, "battle/moving_lit"},
                             {0xC1DC7E, 2, "battle/moving_dark"}, {0xC1DD5C, 4, "stages/furnace_glow"}, {0xC1DDDC, 2, "stages/belt_lights"},
                             {0xC1DE1C, 2, "stages/water_glitter"}, {0xC1DE5C, 4, "stages/lights_off"}, {0xC1DEDC, 4, "stages/lights_on"},
                             {0xC1DF9C, 1, "world_sprites_00"}, {0xC1E07C, 1, "unused"}, {0xC1E4DC, 4, "players/teams"}, {0xC1E85C, 8, "battle/unused_1"},
                             {0xC1EA5C, 8, "battle/unused_2"}, {0xC1EC5C, 8, "battle/unused_3"}, {0xC1EDDC, 1, "battle/unused_4"},
                             {0xC1D886, 2, "stage_intro"}, {0xC4EF83, 1, "scenes/lottery_wheel"}, {0xC7888C, 3, "bosses/sun_hurt"}, {0xC79806, 3, "bosses/dropper_hurt"},
                             {0xC7C43A, 3, "bosses/bouncer_hurt"}, {0xCAE314, 1, "bosses/robot_shield"}, {0xCAE354, 3, "bosses/robot_hurt"}, {0xCAE434, 1, "bosses/final_beam"},
                             {0xCAE4D4, 1, "bosses/final_other"}, {0xC8F826, 6, "bosses/final_hurt"}, {0xC9FA82, 1, "bosses/sun_other"}, {0xC9FAC2, 3, "bosses/sun_glow"},
                             {0xC9FB42, 3, "bosses/sun_flare"}, {0xC9FC62, 1, "bosses/robot_walk"}, {0xCBE522, 6, "scenes/story_lights"}, {0xCCCCBE, 1, "scenes/ending_shimmer"},
                             {0xCD5A64, 1, "scenes/title_other"}, {0xCD5AA4, 3, "scenes/title_flash"}})
            colours(c.at, c.rows, std::string("colours/") + c.name);
        constexpr uint32_t kShown = 16, kPanels = 0xC3960B, kLarge = 0xC3980B, kSmall = 0xC479BF;
        for (uint32_t c = 0; c < kShown; c++) {
            const std::string name = "colours/menus/character" + numbered("", int(c));
            colours(kPanels + 32 * c, 1, name + "_panel");
            colours(kLarge + 64 * c, 2, name + "_large");
            colours(kSmall + 32 * c, 1, name + "_small");
        }
    }

    // The blocks of 32 tiles and the colours the boss_*.cpp files list.
    void bosses() {
        struct Boss { const char *name; std::vector<uint32_t> blocks, colours; };
        const std::vector<Boss> all = {
            {"sun", {0xCA8910, 0xCA865E, 0xCA8A56, 0xCA8B80, 0xCA8F2E, 0xC39C0B, 0xC39F2D}, {0xC9FB22, 0xC9FAA2, 0xC9FBA2, 0xC1F61C, 0xC7886C}},
            {"dropper", {0xCA911C, 0xCA94AE, 0xCA9840, 0xC4F4C3}, {0xC9FBC2, 0xC1F63C, 0xCAE494, 0xC797E6}},
            {"bouncer", {0xCA99DA, 0xCA9C54, 0xCAA056, 0xC770A4}, {0xC9FBE2, 0xC9FC02, 0xC9FC22, 0xC1F65C, 0xC7C41A}},
            {"robot", {0xCAA298, 0xCAA69A, 0xCAAA9C, 0xCAAE9E, 0xCAB1F8, 0xCAB51A, 0xCAB7CC, 0xC4F8C5, 0xC4FC57}, {0xC9FC42, 0xCAE334, 0xCAE3B4, 0xC1F67C}},
            {"final", {0xCABA2A, 0xCABDF4, 0xCABFAA, 0xCAC1EC, 0xCADB83, 0xCADF85}, {0xCAE3D4, 0xCAE3F4, 0xCAE414, 0xCAE4B4, 0xC8F7A6, 0xC8F7C6, 0xC8F7E6, 0xC8F806}},
            {"shared", {0xCAD2F3, 0xCAD6F5}, {0xCAE454, 0xCAE474}},
        };
        constexpr uint32_t kBlock = 32;
        for (const Boss &boss : all) {
            Look look;
            load_row(look, 0, boss.colours[0]);
            int n = 0;
            for (uint32_t block : boss.blocks) packed_tiles(block, 2, kBlock, numbered(std::string("gfx/bosses/") + boss.name, n++), look);
            n = 0;
            for (uint32_t c : boss.colours) colours(c, 1, numbered(std::string("colours/bosses/") + boss.name, n++));
        }
    }

    void layers() {
        Look look;
        for (uint32_t c = 0; c < 256; c++) look.palette[c] = c % 4 * 0x555555;
        tiles(0xC90000, 256, 2, "gfx/status_bar_tiles", look);
        add({Kind::Grid16, 0xC33C99, 0xC0, "maps/status_bar.csv", {32}, {}, {}});
        add({Kind::Grid16, 0xC33D59, 0xC0, "maps/status_bar_battle.csv", {32}, {}, {}});
        add({Kind::Grid16, 0xC33E19, 0xC0, "maps/status_bar_team.csv", {32}, {}, {}});
    }

    // Lists of parts for the sound chip.
    void sounds() {
        constexpr uint32_t kLists = 0xC3A24F, kListsEnd = 0xC3A303;
        for (uint32_t at = kLists; at < kListsEnd; at += 3) {
            const uint32_t part = rom_.u24(at);
            if (!Rom::holds(part) || !parts_.insert(part).second) continue;
            const uint32_t size = sound_part_size(rom_.data(), part - kRomBase);
            if (!size) continue;
            const std::vector<Asset> files = sound_part_files(rom_.data(), part, size);
            for (const Asset &a : files) {
                if (&a == &files.front()) add(a);
                else overlays_.push_back(a);
            }
            if (rom_.u16(part + 2) == kSampleDirectory) sample_bank(part);
        }
    }

    void sample_bank(uint32_t part) {
        const uint32_t entries = part + 4, count = rom_.u16(part) / 4u;
        uint32_t data = part, to = 0;
        while (const uint32_t size = rom_.u16(data)) {
            to = rom_.u16(data + 2);
            if (to > kSampleDirectory + 0x100u) break;
            data += 4 + size;
        }
        const uint32_t end = data + 4 + rom_.u16(data);
        std::set<uint32_t> seen;
        for (uint32_t n = 0; n < count; n++) {
            const uint32_t start = rom_.u16(entries + 4 * n), loop = rom_.u16(entries + 4 * n + 2);
            const uint32_t at = data + 4 + start - to;
            if (start == 0xFFFF || start < to || at >= end || !seen.insert(start).second) continue;
            const size_t size = brr_size(rom_.data(), at - kRomBase);
            if (!size) continue;
            overlays_.push_back({Kind::Sample, at, uint32_t(size), "sound/" + sound_part_name(rom_.data(), part) + "/" + numbered("sample", int(n)) + ".wav",
                                 {(loop - start) / uint32_t(kBrrBlock)}, {}, {}});
        }
    }

    // ---- the kinds ----

    void add(Asset a) {
        if (!a.size || !Rom::holds(a.at) || !Rom::holds(a.at + a.size - 1)) return;
        const auto known = found_.find(a.at);
        if (known == found_.end()) found_.emplace(a.at, std::move(a));
        else if (known->second.kind == a.kind && known->second.size < a.size) { known->second.size = a.size; known->second.args = a.args; }
    }

    void load_row(Look &look, uint32_t row, uint32_t from) const {
        if (Rom::holds(from)) for (uint32_t c = 0; c < kColoursInRow; c++) look.palette[row * kColoursInRow + c] = to_rgb(rom_.u16(from + 2 * c));
    }

    void colours(uint32_t at, uint32_t rows, const std::string &name) {
        if (!Rom::holds(at)) return;
        for (uint32_t c = 0; c < rows * kColoursInRow; c++) if (rom_.u16(at + 2 * c) & 0x8000) return;    // not colours
        add({Kind::Colours, at, 32 * rows, name + ".pal", {}, {}, {}});
    }

    void tiles(uint32_t at, uint32_t count, uint32_t planes, const std::string &name, const Look &look) {
        add({Kind::Tiles, at, count * planes * 8, name + ".png", {planes}, look.palette, look.rows});
    }

    uint32_t packed_size(uint32_t at, uint32_t header, uint32_t rows, uint32_t limit, uint32_t *fit = nullptr) const {
        const uint16_t marker = rom_.u16(at);
        uint32_t end = at + header, row = 0;
        for (; row < rows; row++) {
            const uint32_t next = end + (rom_.u16(end) == marker ? 4 : uint32_t(kRowBytes));
            if (next > limit) break;
            end = next;
        }
        if (fit) *fit = row;
        return end - at;
    }

    void packed(Kind kind, uint32_t at, uint32_t header, uint32_t rows, const std::string &file, const Look &look) {
        if (Rom::holds(at)) add({kind, at, packed_size(at, header, rows, kRomBase + kRomSize), file, {header, rows, rows, rom_.u16(at)}, look.palette, look.rows});
    }
    void packed_tiles(uint32_t at, uint32_t header, uint32_t rows, const std::string &name, const Look &look) {
        packed(Kind::PackedTiles, at, header, rows, name + ".png", look);
    }
    // The header of a block of sprites has its number of tiles, in 32s.
    void object_tiles(uint32_t at, const std::string &name, const Look &look) {
        constexpr uint32_t kMost = 16;
        if (Rom::holds(at) && rom_.u16(at + 2) <= kMost) packed_tiles(at, 4, rom_.u16(at + 2) * 32u, name, look);
    }
    void packed_grid(uint32_t at, const std::string &name) { packed(Kind::PackedGrid, at, 2, kTilesInBlock, name + ".csv", {}); }

    // ---- the whole ----

    // The game reads some blocks past their end, into whatever is next: a thing ends where the next one starts.
    void fit_together() {
        for (auto it = found_.begin(); it != found_.end();) {
            Asset &a = it->second;
            const auto next = std::next(it);
            if (next == found_.end() || a.at + a.size <= next->first) { it = next; continue; }
            const uint32_t limit = next->first;
            switch (a.kind) {
            case Kind::PackedTiles: case Kind::PackedGrid: {
                uint32_t fit;
                a.size = packed_size(a.at, a.args[0], a.args[1], limit, &fit);
                a.args[1] = fit;
                if (!fit) a.size = 0;
                break;
            }
            case Kind::Colours: a.size = (limit - a.at) / 32 * 32; break;
            case Kind::Grid8: case Kind::Raw: a.size = limit - a.at; break;
            case Kind::Grid16: a.size = (limit - a.at) & ~1u; break;
            case Kind::Nibbles: a.size = (limit - a.at) & ~31u; break;
            case Kind::Tiles: a.size = (limit - a.at) / (8 * a.args[0]) * (8 * a.args[0]); break;
            default: a.size = 0; break;
            }
            if (a.size) it = next;
            else it = found_.erase(it);
        }
    }

    // What is neither known nor code: tables, and bytes nobody knows.
    void fill_gaps() {
        std::vector<char> known(kRomSize, 0);
        for (const auto &a : found_) std::fill_n(known.begin() + (a.first - kRomBase), a.second.size, 1);
        for (const CodeRange &c : kCode) std::fill(known.begin() + (c.from - kRomBase), known.begin() + (c.to - kRomBase), 1);
        for (uint32_t at = 0; at < kRomSize; at++) {
            if (known[at]) continue;
            const uint32_t from = at;
            while (at < kRomSize && !known[at]) at++;
            fill_gap(kRomBase + from, kRomBase + at);
        }
    }

    void fill_gap(uint32_t from, uint32_t to) {
        constexpr uint32_t kFewBytes = 64, kInRow = 16;
        std::vector<Row> file;
        const auto end_file = [&] {
            if (file.empty()) return;
            const uint32_t at = file.front().at, size = file.back().at + file.back().size - at;
            found_.emplace(at, Asset{Kind::Listing, at, size, "tables/" + table_file(at) + ".csv", {}, {}, {}, std::move(file)});
            file.clear();
        };
        const auto between = [&](uint32_t at, uint32_t end) {
            if (at < end && end - at > kFewBytes) { end_file(); unknown(at, end); return; }
            for (; at < end; at += kInRow) file.push_back({at, std::min(kInRow, end - at)});
        };
        uint32_t at = from;
        const std::vector<Row> rows = tables_.rows(from, to);
        if (rows.empty()) { unknown(from, to); return; }
        for (const Row &row : rows) {
            between(at, row.at);
            for (const NamedFile &f : kTableFiles) if (f.from == row.at) end_file();
            file.push_back(row);
            at = row.at + row.size;
        }
        between(at, to);
        end_file();
    }

    static std::string table_file(uint32_t at) {
        constexpr uint32_t kAnimations = 0xC20000, kAnimationsEnd = 0xC2DA51;
        for (const NamedFile &f : kTableFiles) if (f.from == at) return f.name;
        for (const Table &t : kTables) if (t.at == at && *t.where) return t.where;
        return at >= kAnimations && at < kAnimationsEnd ? "animations" : address_text(at);
    }

    void unknown(uint32_t from, uint32_t to) {
        constexpr uint32_t kFewBytes = 16;
        const uint8_t last = rom_.u8(to - 1);
        uint32_t same = to;
        while (same > from && rom_.u8(same - 1) == last) same--;
        if (to - same >= kFewBytes) {
            found_.emplace(same, Asset{Kind::Fill, same, to - same, "", {last}, {}, {}});
            to = same;
        }
        if (from == to) return;
        Asset a{Kind::Raw, from, to - from, "data/" + address_text(from) + ".bin", {}, {}, {}};
        if (a.size <= kFewBytes) {
            a.kind = Kind::Bytes;
            a.file.clear();
        }
        found_.emplace(from, std::move(a));
    }

    std::vector<Asset> finish() {
        std::vector<Asset> all;
        for (auto &a : found_) all.push_back(std::move(a.second));
        for (Asset &a : all)
            if (a.kind == Kind::Bytes) for (uint32_t i = 0; i < a.size; i++) a.args.push_back(rom_.u8(a.at + i));
        // Names are for files: no two alike. (A tune is the same in every part that has it.)
        std::set<std::string> names;
        for (Asset &a : all) {
            if (a.kind == Kind::Instruments || a.file.empty() || names.insert(a.file).second) continue;
            const size_t dot = a.file.rfind('.');
            a.file = a.file.substr(0, dot) + "_" + address_text(a.at) + a.file.substr(dot);
            names.insert(a.file);
        }
        all.insert(all.end(), overlays_.begin(), overlays_.end());
        return all;
    }

    Rom rom_;
    TableFinder tables_;
    std::map<uint32_t, Asset> found_;
    std::vector<Asset> overlays_;
    std::set<uint32_t> parts_;
};

}  // namespace

namespace {
constexpr size_t kAnyArgs = SIZE_MAX;
struct KindInfo { const char *name; size_t args; };
constexpr KindInfo kKinds[] = {{"raw", 0}, {"tiles", 1}, {"packed_tiles", 4}, {"nibbles", 0}, {"colours", 0}, {"grid8", 1}, {"grid16", 1},
                               {"packed_grid", 4}, {"map_runs", 1}, {"sample", 1}, {"instruments", 1}, {"song", 3}, {"effects", 2},
                               {"text", 0}, {"listing", 0}, {"fill", 1}, {"bytes", kAnyArgs}};
static_assert(std::size(kKinds) == size_t(Kind::Bytes) + 1, "a name for every kind");
}  // namespace

const char *kind_name(Kind kind) { return kKinds[int(kind)].name; }
bool has_kind_args(Kind kind, size_t count) { return kKinds[int(kind)].args == count || kKinds[int(kind)].args == kAnyArgs; }
bool kind_from(const std::string &name, Kind &out) {
    for (size_t k = 0; k < std::size(kKinds); k++)
        if (name == kKinds[k].name) { out = Kind(k); return true; }
    return false;
}

std::vector<Asset> catalogue(const Bytes &rom) { return Catalogue(rom).make(); }

}  // namespace assets
