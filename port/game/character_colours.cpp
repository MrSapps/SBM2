// The colours of the players' characters: see character_colours.hpp.
#include "character_colours.hpp"

#include "battle_settings.hpp"
#include "scene.hpp"

namespace character_colours {
namespace {

namespace settings = battle_settings;

// Lists in the ROM, 3 bytes an entry: a character's colours.
struct Set {
    uint32_t list;
    uint16_t first, step;      // where a place's go in the palette buffer
    uint16_t bytes;
};
constexpr Set kNames = {0xCC2A83, 0x26, 6, 4};
constexpr Set kSmallSprites = {0xCC2B78, 0x100, 0x20, 0x20};
constexpr Set kBackgrounds = {0xCC2C3A, 0x20, 0x20, 0x20};
constexpr Set kLargeSprites = {0xCC2D2F, 0x100, 0x40, 0x40};

uint16_t character(Of whose, unsigned place) {
    switch (whose) {
    case Of::Picks: return settings::of_player(settings::menu::kPicks, place);
    case Of::Characters: return settings::of_player(settings::menu::kCharacters, place);
    case Of::Teams: break;
    }
    return settings::of_player(settings::menu::kCharacters, place / 2);
}

void set(const Set &s, Of whose) {
    for (unsigned place = 0; place < settings::kPlayers; place++) {
        const uint32_t colours = wram::rom24(s.list + 3u * (character(whose, place) & 0x0F));
        scene::copy_colours(colours, uint16_t(s.first + place * s.step), s.bytes);
    }
}

}  // namespace

void set_names(Of whose) { set(kNames, whose); }
void set_backgrounds() { set(kBackgrounds, Of::Characters); }
void set_small_sprites(Of whose) { set(kSmallSprites, whose); }
void set_large_sprites(Of whose) { set(kLargeSprites, whose); }

void reset_names() {
    constexpr uint32_t kFirstNames = 0xC47BC5;
    scene::copy_colours(kFirstNames, kNames.first, 12);
}

}  // namespace character_colours
