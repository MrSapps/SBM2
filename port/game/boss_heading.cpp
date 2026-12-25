// Where the player is, seen from a boss's record, in sixteenths of the circle: 0 is up, 4 right, 8 down.
#include "bosses.hpp"

#include "objects.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace {
constexpr uint8_t kLeft = 12, kRight = 4, kDown = 8, kCircle = 16;

// The direction between straight up (0) and right (4) of a point `across` to the side and `along` ahead.
uint8_t quarter(int across, int along) {
    const int steeper = along - across;
    if (steeper >= 0x18) return 1;
    return steeper >= -0x10 ? 2 : 3;
}
}  // namespace

// C:DF53
uint8_t Boss::direction_to_player() const {
    constexpr int kSameRow = 2, kSameColumn = 8;
    const uint32_t p1 = wram::addr::Player1;
    const int right = int16_t(wram::u16(p1 + Object::X) - x()), down = int16_t(wram::u16(p1 + Object::Y) - y());
    if (down >= -kSameRow + 1 && down <= kSameRow) return right <= 0 ? kLeft : kRight;
    const bool below = down > 0;
    const int along = below ? down : -down;
    uint8_t way = 0;                                   // from up, clockwise
    if (right > kSameColumn) way = quarter(right, along);
    else if (right <= -kSameColumn) way = uint8_t(kCircle - quarter(-right, along));
    return below ? (kCircle + kDown - way) % kCircle : way;
}

// C:DED6  One step the shorter way; half a circle away, it turns back.
void Boss::turn_towards(uint8_t direction) const {
    constexpr uint8_t kMask = kCircle - 1;
    auto heading = u8(0x2F);
    if (heading == direction) return;
    const bool clockwise = ((direction - heading) & kMask) < kCircle / 2;
    heading = uint8_t(heading + (clockwise ? 1 : -1)) & kMask;
}
