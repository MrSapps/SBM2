// What the picture is made from (video/picture.hpp has the picture itself): the colours, the sprites, and tiles that
// are on their way to its memory.
#pragma once
#include <cstdint>

#include "video/picture.hpp"

// Sixteen colours that change into others, step by step.
struct ColourFade {
    uint16_t to[16] = {};
    uint8_t speed = 0;
    uint8_t left = 0;                      // how far off a channel can still be
    bool running = false;
};

// A tile of the stage, 16 x 16 pixels, that goes through some pictures.
struct AnimatedTile {
    static constexpr uint8_t kEnd = 0xFF;  // as the flags: the last one was before this one
    uint8_t flags = kEnd;
    uint8_t place = 0;                     // in the tile memory, in tiles
    uint8_t period = 0, wait = 0;          // frames between two pictures, and frames left
    uint8_t now = 0;                       // which of the pictures it shows
    uint8_t pictures[16] = {};             // their numbers, up to a mark from 0xF0 on
};

struct GraphicsState {
    static constexpr int kTileWords = 16;  // 8 x 8 pixels

    uint16_t colours[256] = {};            // 16 rows of 16: palette.hpp says what is where
    uint16_t kept_colours[16] = {};        // a row, for after a scene
    ColourFade fades[16];                  // ... a row each

    video::Sprite sprites[128];
    bool taken[128] = {};                  // by an object, in this frame
    int next_sprite = 0;                   // of a scene or a boss

    // The tiles of a stage, or of what moves about on it, while they are put together.
    uint16_t tiles[1024 * kTileWords] = {};
    uint16_t players_tiles[32 * kTileWords] = {};
    bool players_tiles_changed = false;
    uint16_t scene_tiles[256 * kTileWords] = {};     // ... of a scene, or a map
    uint16_t boss_tiles[32 * kTileWords] = {};
    uint16_t boss_map[15 * 32] = {};

    AnimatedTile animated[33];
    uint16_t animated_pictures[128 * kTileWords] = {};
    // The next one to be sent: its place, and where in `animated_pictures` it begins.
    struct {
        bool ready = false;
        uint16_t place = 0, from = 0;
    } animated_next;
};
