// The colours of the players' characters in the palette buffer, for the scenes that show the players.
#pragma once

namespace character_colours {

// Whose colours go to the four places.
enum class Of {
    Picks,         // the characters the players are on in the menu
    Characters,    // those they play
    Teams,         // the two teams', each twice
};

// Two colours a place, in the menus' text palette.
void set_names(Of whose);
// ... and as they are at first.
void reset_names();
// A palette a place for the background.
void set_backgrounds();
// A palette a place for the sprites.
void set_small_sprites(Of whose);
// Two palettes a place for the sprites.
void set_large_sprites(Of whose);

}  // namespace character_colours
