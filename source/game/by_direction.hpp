// The ways a player faces and a thrown thing flies, and what goes with each.
#pragma once
#include <cstdint>

namespace thrown {

enum Direction : uint16_t { Right = 2, Left = 4, Down = 8, Up = 0x10 };

// The way back. (Of no direction, none.)
constexpr uint16_t opposite(uint16_t direction) {
    return direction == Right ? Left : direction == Left ? Right : direction == Down ? Up : direction == Up ? Down : 0;
}

template <class T>
struct ByDirection {
    T none{}, right{}, left{}, down{}, up{};

    const T &operator[](uint16_t direction) const {
        return direction == Right ? right : direction == Left ? left : direction == Down ? down : direction == Up ? up : none;
    }
};

}  // namespace thrown
