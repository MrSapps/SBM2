#include "menu_tables.hpp"

#include <utility>

#include "data.hpp"
#include "stage_tables.hpp"

namespace menu_tables {
namespace {

using data::Name;

Tables g_tables;

template <size_t N>
void read(std::array<uint16_t, N> &out, Name table) {
    data::Reader from(data::at(table));
    for (uint16_t &value : out) value = from.word();
}

// Tiles are numbers of the words of `pieces`.
class Tiles {
public:
    Tiles(uint32_t at, Name pieces) : from_(at), pieces_(pieces) {}
    Tiles(Name table, Name pieces) : Tiles(data::at(table), pieces) {}
    void read(TileWord &out) { out = data::words(pieces_)[from_.byte()]; }
    template <class T, size_t N> void read(std::array<T, N> &out) {
        for (T &one : out) read(one);
    }
    void skip(uint32_t tiles) { from_.skip(tiles); }

private:
    data::Reader from_;
    Name pieces_;
};

// Its highest value, then the tiles of each.
void option(Option &out, Name table) {
    out.values.resize(data::byte(table) + 1u);
    Tiles tiles(data::at(table) + 1, Name::MenuTiles);
    for (auto &value : out.values) tiles.read(value);
}

void options(Tables &t) {
    read(t.menu_pointer_places, Name::MenuPointerCell);
    read(t.list_pointer_places, Name::ListPointerCell);
    Tiles(Name::MenuPointerTile, Name::MenuTiles).read(t.pointer);
    Tiles(Name::MenuCountTile, Name::MenuTiles).read(t.count);
    read(t.count_arrow_places, Name::MenuCountArrowCell);
    Tiles(Name::MenuCountArrowTile, Name::MenuTiles).read(t.count_arrows);
    read(t.option_places, Name::MenuOptionCell);
    read(t.second_option_places, Name::MenuOptionCellShifted);
    option(t.played_by, Name::MenuPlayerChoices);
    option(t.computer_level, Name::MenuComputerLevels);
    option(t.battles_to_win, Name::MenuBattlesToWin);
    option(t.time_limit, Name::MenuTimeLimits);
    option(t.golden_bomber, Name::MenuGoldenBomber);
}

void continue_screen(Tables &t) {
    constexpr uint32_t kChoiceRow = 8;
    read(t.choice_places, Name::MenuChoiceCell);
    Tiles choices(Name::MenuChoiceTile, Name::SceneTiles);
    for (auto &choice : t.choices) {
        choices.read(choice);
        choices.skip(kChoiceRow - kPictures);
    }
    Tiles(Name::MenuCountdownTile, Name::SceneTiles).read(t.countdown);
    read(t.continue_digit_places, Name::ContinueRowCells);
    Tiles(Name::ContinueRowTiles, Name::SceneTiles).read(t.continue_digits);
}

void password_screen(Tables &t) {
    data::Reader digits(data::at(Name::Passwords)), stages(data::at(Name::PasswordStages));
    for (Password &password : t.passwords) {
        for (uint8_t &digit : password.digits) digit = digits.byte();
        password.stage = stages.word();
    }
    read(t.password_digit_places, Name::PasswordDigitCells);
    read(t.password_cursor_places, Name::PasswordCursorCells);
    Tiles(Name::PasswordDigitTiles, Name::SceneTiles).read(t.password_digits);
    Tiles(Name::PasswordCursorTiles, Name::SceneTiles).read(t.password_cursor);
}

void arenas(Tables &t) {
    read(t.demo_arenas, Name::SceneStartDemoArenas);
    for (uint32_t n = 0; n < t.menu_arenas.size(); n++) t.menu_arenas[n] = data::byte(Name::SceneStartArenas, n);
    const data::PackedPlaces maps = data::packed_places(Name::ArenaPreviewMaps), colours = data::packed_places(Name::ArenaPreviewPalettes);
    const data::Pairs places = data::pairs(Name::ArenaPreviewScrollTargets);
    for (uint32_t n = 0; n < t.previews.size(); n++)
        t.previews[n] = {maps[n], {colours[2 * n], colours[2 * n + 1]}, places[n].x, places[n].y};
}

void other_screens(Tables &t) {
    constexpr uint32_t kPrintRow = 16;
    Tiles print(Name::TitleCreditTiles, Name::TitleCreditMap);
    for (auto &row : t.title_print) {
        print.read(row);
        print.skip(kPrintRow - uint32_t(row.size()));
    }
    const data::Words x = data::words(Name::ResultsWinnerX), y = data::words(Name::ResultsWinnerY), frames = data::words(Name::ResultsWinnerFrames);
    for (uint32_t n = 0; n < t.winners.size(); n++) t.winners[n] = {x[n], y[n], frames[n]};
    const data::PackedPlaces scripts = data::packed_places(Name::LotteryPrizeScripts);
    const data::Pairs places = data::pairs(Name::LotteryPrizePlaces), blasts = data::pairs(Name::StoryMapCastleArea);
    for (uint32_t n = 0; n < t.prizes.size(); n++) t.prizes[n] = {scripts[n], places[n].x, places[n].y};
    for (uint32_t axis = 0; axis < t.castle_blasts.size(); axis++) t.castle_blasts[axis] = {blasts[axis].x, blasts[axis].y};
    data::Reader cast(data::at(Name::EndingCast));
    for (CastMember &member : t.cast) {
        member.script = cast.place();
        const data::Pairs speeds = data::pairs(cast.place());
        for (uint32_t n = 0; n < member.speeds.size(); n++) member.speeds[n] = {speeds[n].x, speeds[n].y};
    }
}

// What is wrong with them, or nothing.
const char *mistake(const Tables &t) {
    constexpr size_t kMostValues = 16;
    for (const Option *option : {&t.played_by, &t.computer_level, &t.battles_to_win, &t.time_limit, &t.golden_bomber})
        if (option->values.size() > kMostValues) return "a row of the battle menu has too many values";
    for (const Password &password : t.passwords) {
        for (const uint8_t digit : password.digits)
            if (digit > 9) return "a password has something else than digits";
        if (!data::holds(stage_tables::stage(password.stage).scenery.field_map)) return "a password leads to a stage that is not there";
    }
    for (const uint16_t arena : t.demo_arenas)
        if (arena >= stage_tables::kArenas) return "the demo plays in an arena that is not there";
    for (const uint8_t arena : t.menu_arenas)
        if (arena >= stage_tables::kArenas) return "the battle menu has an arena that is not there";
    return nullptr;
}

}  // namespace

const Tables &all() { return g_tables; }

bool read(std::string &why) {
    Tables t{};
    options(t);
    continue_screen(t);
    password_screen(t);
    arenas(t);
    other_screens(t);
    if (const char *const what = mistake(t)) {
        why = what;
        return false;
    }
    g_tables = std::move(t);
    return true;
}

}  // namespace menu_tables
