// For whoever wants to know where a boss can hurt and be hurt (the bot does): the game tells what it tests.
#pragma once
#include <cstdint>

namespace boss_watch {

class Watcher {
public:
    // The boss record tests whether the player touches it: its box (4 words from its place, + $1000).
    virtual void tests_contact(uint16_t record, uint32_t box) = 0;
    // The record looks for flames and bombs; then each point it looks at.
    virtual void looks_for_flames(uint16_t record) = 0;
    virtual void looks_at(uint16_t x, uint16_t y) = 0;

protected:
    ~Watcher() = default;
};

// None unless somebody sets one.
extern Watcher *watcher;

}  // namespace boss_watch
