// The colours of the players' characters in the palette buffer, for the scenes that show the players.
//
// Replaces CC:28FC - 2D22.
#pragma once

namespace character_colours {

// Whose colours go to the four places.
enum class Of {
    Picks,         // the characters the players are on in the menu
    Characters,    // those they play
    Teams,         // the two teams', each twice
};

// CC:29C5, 292B  Two colours a place, in the menus' text palette.
void set_names(Of whose);
// CC:28FC  ... and as they are at first.
void reset_names();
// CC:2BA8  A palette a place for the background.
void set_backgrounds();
// CC:2AB3, 2ADA  A palette a place for the sprites.
void set_small_sprites(Of whose);
// CC:2C6A, 2C91  Two palettes a place for the sprites.
void set_large_sprites(Of whose);

}  // namespace character_colours
