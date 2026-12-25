// A frame of a battle: see battle_frame.hpp.
#include "battle_frame.hpp"

#include "computer_player.hpp"
#include "dead_scratch.h"
#include "object_kinds.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "sprites.hpp"
#include "wram.hpp"

namespace battle_frame {
namespace {

namespace addr = wram::addr;

constexpr uint32_t kObjects = 0x7E2620;           // the live objects, kListEnd-ended
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint32_t kListTag = 0x1C, kListIndex = 0x20;   // of the object at work; what it starts takes the tag over
constexpr uint32_t kUnread = 0x7E5E5A;            // counts every second frame; nothing reads it
constexpr uint16_t kGroup = 0xFF00;               // Kind: 0 = a player
constexpr uint16_t kHidden = 0x0002;              // Flags

bool screen_is_up() {
    constexpr uint32_t kScreen = 0x30;
    constexpr uint8_t kBrightness = 0x0F;
    return (wram::u8(kScreen) & kBrightness) == kBrightness;
}

void act(const Object &o) {
    const player::Player p(o.ptr());
    if (!(o.u16(Object::Kind) & kGroup)) {
        player::ComputerPlayer(p).think();
        o.track_direction();
        p.suffer();
    }
    p.feel_arena_floor();
    p.jump();
    p.go_on_in_arena();
    p.update(player::Arena::Battle);
    object_kinds::update_by_kind(o);
    p.bomb_buttons();
}

}  // namespace

void update_objects() {
    object_list::rebuild_for_battle();
    object_list::note_all_headings();
    sprites::clear();
    sprites::share_out_player_slots();
    uint16_t i = 0;
    for (;; i++) {
        wram::u16(kListTag) = uint16_t(2 * i);
        wram::u16(kListIndex) = i;
        const uint16_t entry = wram::u16(kObjects + 2 * i);
        if (entry == kListEnd) break;
        const Object o(entry);
        if (o.u16(Object::Flags) & kHidden) continue;
        o.update_cell();
        if (screen_is_up()) act(o);
        o.choose_animation();
        o.wrap();
        o.animate();
        sprites::draw_player(o);
    }
    if (wram::u16(addr::NmiFrames) & 1) ++wram::u16(kUnread);
}

}  // namespace battle_frame

extern "C" void BattleFrame_UpdateObjects(void) {   // C0:1E1D
    battle_frame::update_objects();
    dead_scratch_poison(DEAD_BATTLE_FRAME);
    SetM8(0);
    Ret_RTL();
}

// C0:C54B with the player in [$6A]
extern "C" void ComputerPlayer_Think(void) {
    player::ComputerPlayer(player::Player(wram::u16(0x6A))).think();
    dead_scratch_poison(DEAD_COMPUTER_PLAYER);
    SetM8(0);
    Ret_RTL();
}
