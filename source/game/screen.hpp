// How the screen is set up (video/picture.hpp): its layers, how they mix, the frame around it, where the layers are, the
// brightness and the fades.
#pragma once
#include <cstdint>

namespace core {

class Screen {
public:
    static constexpr uint8_t kOff = 0x80;              // (a brightness) black

    // As the game starts with it, dark.
    static void reset();
    // For a stage or battle, and for the scenes between them.
    static void set_up_field();
    static void set_up_scene();

    // 0 to 15, or kOff.
    static void show(uint8_t level);

    // Every play frame: the layers of the world. Worlds 2 and 5 have two backgrounds and show the second while the
    // furnace burns / the light is off.
    static void show_world();
    // Every play frame: where the layers are, unless the game mode holds the map.
    static void place_layers();
    // The frame a stage or battle is played in, and none.
    static void frame();
    static void unframe();

    // The screen goes dark over the next frames, and the battle's winner is found.
    static void fade_out();
    static void fade_out_find_winner();
    static void fade_out_darker();
    // A play frame of the fade-up: every third frame a step brighter.
    static void fade_up_step();
    // At full brightness.
    static bool is_lit();

private:
    static void set_up(bool scene);
};

}  // namespace core
