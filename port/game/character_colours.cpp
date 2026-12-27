// The colours of the players' characters: see character_colours.hpp.
#include "character_colours.hpp"

#include "scene.hpp"
#include "shared_constants.hpp"
#include "state.hpp"
#include "data.hpp"

namespace character_colours {
namespace {


// Lists in the data, 3 bytes an entry: a character's colours.
struct Set {
    data::Ref list;
    int first, step;           // the number of the first player's first colour, and from there to the next one's
    int count;
};
constexpr Set kNames = {data::Name::CharacterColoursNames, 19, 3, 2};
constexpr Set kSmallSprites = {data::Name::CharacterColoursSmallSprites, 128, 16, 16};
constexpr Set kBackgrounds = {data::Name::CharacterColoursBackgrounds, 16, 16, 16};
constexpr Set kLargeSprites = {data::Name::CharacterColoursLargeSprites, 128, 32, 32};

uint16_t character(Of whose, unsigned place) {
    switch (whose) {
    case Of::Picks: return g_state->menu.picks[place];
    case Of::Characters: return g_state->menu.options.characters[place];
    case Of::Teams: break;
    }
    return g_state->menu.options.characters[place / 2];
}

void set(const Set &s, Of whose) {
    for (unsigned place = 0; place < kPlayers; place++) {
        const uint32_t colours = data::place(s.list + 3u * (character(whose, place) & 0x0F));
        scene::copy_colours(colours, s.first + int(place) * s.step, s.count);
    }
}

}  // namespace

void set_names(Of whose) { set(kNames, whose); }
void set_backgrounds() { set(kBackgrounds, Of::Characters); }
void set_small_sprites(Of whose) { set(kSmallSprites, whose); }
void set_large_sprites(Of whose) { set(kLargeSprites, whose); }

void reset_names() {
    constexpr data::Ref kFirstNames = data::Name::CharacterColoursFirstNames;
    scene::copy_colours(kFirstNames, kNames.first, 6);
}

}  // namespace character_colours
