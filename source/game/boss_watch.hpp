// For whoever wants to know where a boss can hurt and be hurt (the bot does): the game tells what it tests.
#pragma once
#include <cstdint>

namespace boss_tables { struct Box; }

namespace boss_watch {

class Watcher {
public:
    // The boss record tests whether the player touches it, in this box.
    virtual void tests_contact(uint16_t place, const boss_tables::Box &box) = 0;
    // It looks for flames and bombs; then each point it looks at, from its own position, and whether it is hurt already.
    virtual void looks_for_flames(uint16_t place) = 0;
    virtual void looks_at(int16_t dx, int16_t dy, bool hurt) = 0;

protected:
    ~Watcher() = default;
};

// None unless somebody sets one.
extern Watcher *watcher;

}  // namespace boss_watch
