// The control pads: what each player holds, and what a player object gets of it.
#pragma once
#include "input.hpp"

namespace core {

class Pads {
public:
    // What the game reads from now on.
    static void hold(const Input &input);
    // Reads the pads and hands them to the players.
    static void update();

private:
    static void read();
    static void apply_script();
    static void give_to_player(int n);
};

}  // namespace core
