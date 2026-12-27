// The exit $80.
#include "enemy_exit.hpp"
#include "enemy_fields.hpp"
#include "object_list.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "shared_constants.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace enemy {
namespace {

constexpr uint16_t kExitOpen = 0x8000;          // move flags: it has opened
constexpr uint8_t kItemCodeMask = 0x7F;         // a cell item's code (bit 7: a mark)
constexpr uint8_t kExitTile = 0x01;             // the player's / the exit's tile code that matters here
constexpr uint16_t kAbove = 0xFFF8;             // 8 px up
constexpr uint16_t kPadUp = 0x0800;
constexpr uint16_t kSounded = 0x8000;
constexpr uint16_t kOpenFrames = 0x40;
constexpr uint16_t kWorldMaskHigh = 0x00F0, kWorld1 = 0x10, kWorld3 = 0x30;
constexpr uint16_t kStageInWorld = 0x000F, kBossStage = 6;    // stages x-7 and x-8
constexpr uint16_t kGateObject = 0x8400;        // the gate's picture
constexpr uint16_t kGateNextAnim = 2;
constexpr uint8_t kGateFlash = 0xC0;
constexpr uint16_t kHiddenEnemy = 0xA000;       // Flags: asleep (bit 15) and hidden (bit 13)
constexpr uint16_t kWakeKeep = 0x1FFF;
constexpr uint8_t kReleaseFlash = 0x80;
constexpr uint16_t kListEndMark = 0x8000;       // exit_keeps_kind: the end
// The kinds a burning exit never lets out ($8000-ended list, C5:D554; `position` in bytes).
uint16_t exit_keeps_kind(uint16_t position) { return wram::rom16(data::at(data::Name::EnemyExitKeepsKind) + position); }

// $B2.
constexpr uint16_t kFirstEnemyPosition = 5;  // the list position a shot's scan starts at
constexpr uint16_t kHiddenObject = 0x2000;      // Flags
constexpr uint16_t kSpendsShot = 0x0F00;        // Kind: bits 8-11
constexpr uint16_t kIsGadget = 0x0040;          // Kind: bit 6 set = a gadget that never hurts
constexpr uint16_t kMountHidden = 0x4000;       // +$BE bit 14: a Teleporter that is away
constexpr uint16_t kTypeIndexMask = 0x003F;
constexpr uint16_t kShotHitsBelow = 0x1A, kShotHitsFrom = 0x24, kShotHitsEnd = 0x29;

}  // namespace

void Exit::update() const {
    drift();
    flash();
    update_tile();
    if (!(g_state->exit.blocked & 0x8000)) {
        if (r_->move & kExitOpen) finish_opening();
        else if (g_state->exit.panels & 0x8000) open();
        else hold_player();
        return;
    }
    hold_player();
    release_hidden();
}

void Exit::finish_opening() const {
    if (r_->timer != kAnimationOver) return;
    uint16_t cell = r_->cell;
    uint16_t code = uint16_t(cells::under(cell) & kItemCodeMask);
    cells::tile(cell) = code;
    cells::under(cell) = code;
}

void Exit::hold_player() const {
    Object p = first_player();
    if (p->tile != kExitTile) return;
    if (!(p->pad & kPadUp)) return;
    if (stage::Map::cell_at(p->x, uint16_t(p->y + kAbove)) != r_->cell) return;
    p->y = stage::Map::centre(p->cell).y;
}

void Exit::open() const {
    if (!(g_state->exit.sounded & kSounded)) {
        g_state->exit.sounded = uint16_t(g_state->exit.sounded | kSounded);
        sound::play(sound::Effect::ExitUnlocked);
    }
    uint16_t world = g_state->stage.number & kWorldMaskHigh;
    if (world != kWorld1 && world != kWorld3) {
        uint16_t count = uint16_t(g_state->exit.open_count + 1);
        g_state->exit.open_count = count;
        if (count < kOpenFrames) return;
        sound::play(sound::Effect::ExitOpened);
    }
    r_->move = uint16_t(r_->move | kExitOpen);
    Object gate(kGateObject);
    gate->timer = 0;
    gate->animation_flags = 0;
    gate->animation_number = uint16_t(gate->animation_number + kGateNextAnim);
}

void Exit::release_hidden() const {
    g_state->exit.open_count = 0;
    g_state->exit.sounded = 0;
    if ((g_state->stage.number & kStageInWorld) >= kBossStage) return;
    if (r_->tile != kExitTile) return;
    Object gate(kGateObject);
    gate->flags = uint16_t(gate->flags | kFlashing);
    gate->flash_time = kGateFlash;
    for (const Object &o : object_list::all()) {
        const Enemy e(o.ptr());
        uint16_t flags = e->flags;
        if ((flags & kHiddenEnemy) != kHiddenEnemy) continue;
        uint16_t i = 0, kept;
        while (!((kept = exit_keeps_kind(i)) & kListEndMark) && kept != e->kind) i += 2;
        if (!(kept & kListEndMark)) continue;               // a kind the exit keeps
        e->flags = uint16_t((flags & kWakeKeep) | kFlashing);
        e->flash_time = kReleaseFlash;
        e->clear_own_fields();
        e->speed = e->home_speed;
        e->speed_fraction = e->home_speed_fraction;
        e->hit_points = e->home_hit_points;
        uint16_t home = e->home_cell;
        e->cell = home;
        e->target = home;
        stage::CellCentre at = stage::Map::centre(home);
        e->x = at.x;
        e->y = at.y;
        return;
    }
}

void Shot::update() const {
    common_tick();
    uint16_t tile_here = cells::tile(r_->cell);
    if ((tile_here & 0x0080) || tile_here == 0x43) {      // a wall or a bomb tile stops it
        r_->state = 0;
        return;
    }
    for (const Object &o : object_list::from(kFirstEnemyPosition)) {
        if (o.ptr() == ptr()) continue;
        const Enemy e(o.ptr());
        if (e->cell != r_->cell) continue;
        if (e->flags & kHiddenObject) continue;
        uint16_t kind = e->kind;
        if (kind & kSpendsShot) {
            r_->state = 0;
            return;
        }
        if (kind & kIsGadget) continue;
        bool away = (kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) &&
                    (e->mount_state & kMountHidden);
        if (!away) r_->state = 0;
        if (e.has(Move::Hurt)) return;
        uint16_t type = kind & kTypeIndexMask;
        if (type < kShotHitsBelow || (type >= kShotHitsFrom && type < kShotHitsEnd)) {
            e.struck();
            return;
        }
    }
}

}  // namespace enemy
