// A frame of a battle: see battle_frame.hpp.
#include "battle_frame.hpp"

#include "computer_player.hpp"
#include "object_kinds.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "sprites.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"

namespace battle_frame {
namespace {

constexpr uint16_t kGroup = 0xFF00;               // Kind: 0 = a player
constexpr uint16_t kHidden = 0x0002;              // Flags

bool screen_is_up() {
    constexpr uint8_t kBrightness = 0x0F;
    return (g_state->frame.brightness & kBrightness) == kBrightness;
}

void act(const Object &o) {
    const player::Player p(o.ptr());
    if (!(o->kind & kGroup)) {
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
    for (const Object &o : object_list::all()) {
        if (o->flags & kHidden) continue;
        o.update_cell();
        if (screen_is_up()) act(o);
        o.choose_animation();
        o.wrap();
        o.animate();
        sprites::draw_player(o);
    }
    if (g_state->frame.shown & 1) ++g_state->stage.unread;
}

}  // namespace battle_frame

// C0:C54B with the player in [$6A]
