// The menus and the other screens as the asset files describe them (docs/assets.md): read once, before the game starts.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace menu_tables {

// A tile of the picture and its attributes, as the tile memory has them; and a place in there.
using TileWord = uint16_t;
using TilePlace = uint16_t;

constexpr int kRows = 4, kPlayers = 4, kDigits = 4;
constexpr int kPictures = 5;            // four that take turns, and the one at rest

// What a row of options can be set to: the three tiles that show each value, from 0 on.
struct Option {
    std::vector<std::array<TileWord, 3>> values;
};

struct Password {
    std::array<uint8_t, kDigits> digits;
    uint16_t stage;                     // where the game starts then: GameState's number
};

// How the winner comes into the results screen.
struct WinnerFlight {
    uint16_t x, y, frames;
};

struct Prize {
    uint32_t script;
    uint16_t x, y;                      // on the lottery's wheel, in pixels
};

// An arena in the battle menu.
struct Preview {
    uint32_t map;
    std::array<uint32_t, 2> colours;    // two rows of the palette
    uint16_t x, y;                      // where the menu scrolls to
};

// Something that flies past in the ending.
struct CastMember {
    uint32_t script;
    struct Speed { uint16_t x, y; };
    std::array<Speed, 16> speeds;       // one is picked by chance
};

struct Tables {
    // The pointer beside the rows of a menu and of a list, by picture.
    std::array<TilePlace, kRows> menu_pointer_places, list_pointer_places;
    std::array<std::array<TileWord, 2>, kPictures> pointer;

    // A count, by its value, and the two arrows beside it, which go through four pictures.
    std::array<TileWord, 16> count;
    std::array<TilePlace, 2> count_arrow_places;
    std::array<std::array<TileWord, 2>, 4> count_arrows;

    // The rows of options on the first and on the second screen.
    std::array<TilePlace, kRows> option_places, second_option_places;
    Option played_by, computer_level, battles_to_win, time_limit, golden_bomber;

    // The continue screen: its two choices, by picture; the seconds left; the password.
    std::array<TilePlace, 2> choice_places;
    std::array<std::array<TileWord, kPictures>, 2> choices;
    std::array<std::array<TileWord, 2>, 14> countdown;
    std::array<TilePlace, kDigits> continue_digit_places;
    std::array<TileWord, 10> continue_digits;

    // The password screen.
    std::array<Password, 11> passwords;
    std::array<TilePlace, kDigits> password_digit_places, password_cursor_places;
    std::array<TileWord, 10> password_digits;
    std::array<TileWord, kPictures> password_cursor;

    std::array<uint16_t, 3> demo_arenas;
    std::array<uint8_t, 16> menu_arenas;                // by the place in the battle menu
    std::array<Preview, 16> previews;
    std::array<std::array<TileWord, 8>, 5> title_print; // the small print of the title screen
    std::array<WinnerFlight, kPlayers> winners;
    std::array<Prize, 8> prizes;
    struct Range { uint16_t width, before; };           // it starts so far before the middle
    std::array<Range, 2> castle_blasts;                 // the blasts of a castle on the story map: across, down
    std::array<CastMember, 16> cast;
};

// Takes them from the loaded data. False if something in there makes no sense: `why` says what.
bool read(std::string &why);
const Tables &all();

}  // namespace menu_tables
