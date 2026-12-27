#include "old_layout.hpp"

#include <cstring>
#include <utility>

#include "game/boss_dropper.hpp"
#include "game/boss_final.hpp"

// Where the original kept what is in GameState now.
void write_old_layout(const GameState &s, uint8_t *memory) {
    const auto word = [memory](uint32_t at, uint16_t v) { memory[at] = uint8_t(v), memory[at + 1] = uint8_t(v >> 8); };
    std::memcpy(memory + 0x12000, s.bombs.records, BombsState::kMost * sizeof(BombRecord));   // (the scenes use the last ones' place)
    word(0x00016, s.frame.logic_done);
    word(0x00018, s.frame.loading);
    word(0x0001A, s.stage.number);
    word(0x00024, s.sounds.head * 4);
    memory[0x00030] = s.frame.brightness;
    word(0x00032, s.frame.shown);
    word(0x00034, s.frame.shown_high);
    word(0x00036, s.frame.count);
    word(0x0003E, s.sounds.tail * 4);
    word(0x00046, s.objects.last_cell_tested);
    word(0x00052, s.objects.last_step);
    word(0x000B7, s.objects.rebuilt);
    word(0x000B9, s.mode.flags);
    word(0x000BE, s.mode.frames_to_close);
    word(0x000C0, s.frame.scene_shown);
    word(0x000D6, s.random.seed);
    word(0x01C68, s.password.secret_found);
    word(0x01C6A, s.password.index);
    word(0x01C6C, s.mode.lives);
    word(0x01C6E, s.mode.jumping_battle);
    word(0x01C70, s.boss.beaten);
    word(0x01C72, s.boss.player_safe);
    memory[0x01C74] = s.boss.saved_hearts;
    word(0x01C76, s.boss.forced_pad);
    word(0x01C78, s.boss.touches_player);
    word(0x01CAD, s.menu.mode_played);
    word(0x05BFC, s.enemies.last_heading);
    word(0x05C0E, s.player.hazard_cell);
    word(0x05C12, s.bombs.random_step);
    word(0x05C2A, s.player.before.x_fraction);
    word(0x05C2C, s.player.before.x);
    word(0x05C2E, s.player.before.y_fraction);
    word(0x05C30, s.player.before.y);
    word(0x05C3A, s.battle.next_player);
    word(0x05C3E, s.battle.winner);
    word(0x05C40, s.stage.set_up_again);
    word(0x05C56, s.clock.runs);
    word(0x05C5E, s.battle.meetings);
    word(0x05C60, s.colours.blink);
    word(0x05C62, s.colours.exit_blink_wait);
    word(0x05C6C, s.demo.frames);
    word(0x05C6E, s.demo.stage);
    word(0x05C7E, s.bombs.tile_under);
    word(0x05C8C, s.battle.contacts);
    word(0x05C8E, s.battle.two_crowds);
    word(0x05CBA, s.arena.belt_version);
    word(0x05CBE, s.arena.belts);
    word(0x05CC2, s.arena.colour_version);
    word(0x05CCC, s.arena.cells);
    word(0x05D02, s.arena.bounces_off);
    word(0x05D04, s.arena.tunnels_busy);
    word(0x05D0A, s.blocks.frames_to_next);
    word(0x05D0C, s.blocks.place);
    word(0x05D0E, s.blocks.state);
    word(0x05D10, s.blocks.fall_wait);
    word(0x05D14, s.blocks.picture);
    word(0x05D12, s.blocks.next_place);
    word(0x05D16, s.blocks.cell);
    word(0x05D18, s.blocks.gfx);
    word(0x05D1E, s.scroll.drift);
    word(0x05D20, s.scroll.drift_fraction);
    word(0x05D22, s.scroll.step_y);
    word(0x05D24, s.scroll.step_y_fraction);
    word(0x05D26, s.scroll.step_x);
    word(0x05D28, s.scroll.step_x_fraction);
    word(0x05D2A, s.scroll.moved);
    word(0x05D2C, s.window.left);
    word(0x05D2E, s.window.top);
    word(0x05D30, s.window.width);
    word(0x05D32, s.window.height);
    word(0x05D34, s.window.right);
    word(0x05D36, s.window.bottom);
    word(0x05D38, s.scroll.seen_x);
    word(0x05D3A, s.scroll.seen_y);
    word(0x05D3C, s.stage.y_mask);
    word(0x05D3E, s.stage.x_mask);
    word(0x05D42, s.stage.shown);
    word(0x05D54, s.stage.machine_frames);
    word(0x05D56, s.stage.machine_version);
    word(0x05D58, s.stage.machine_set_up);
    word(0x05D5A, s.player.hazard);
    word(0x05D5C, s.stage.furnace);
    word(0x05D5E, s.stage.furnace_time);
    word(0x05D60, s.stage.belts_run);
    word(0x05D64, s.stage.tiles_end);
    word(0x05D66, s.stage.upload_to);
    word(0x05D68, s.stage.upload_from);
    word(0x05D6A, s.stage.next_palette);
    word(0x05D6C, s.stage.ember_first);
    word(0x05D6E, s.enemies.rider_frames);
    word(0x05D70, s.exit.blocked);
    word(0x05D72, s.exit.gate_cell);
    word(0x05D74, s.enemies.lane_end);
    word(0x05D76, s.enemies.track_code);
    word(0x05D7A, s.stage.push_block_palette);
    word(0x05D7C, s.stage.push_block_first);
    word(0x05D7E, s.blocks.rush);
    word(0x05D80, s.player.pad_mask);
    word(0x05D82, s.enemies.dispatch_guard);
    word(0x05D8A, s.stage.magnet_target);
    word(0x05D94, s.exit.panels);
    word(0x05D96, s.enemies.sight_range);
    word(0x05D98, s.enemies.sight_flags);
    word(0x05D9A, s.enemies.pull_claim);
    word(0x05D9C, s.enemies.pull_owner);
    word(0x05D9E, s.hunt.cleared);
    word(0x05DAA, s.hunt.way);
    word(0x05DAC, s.hunt.state);
    word(0x05DB0, s.hunt.towards_player);
    word(0x05DB2, s.hunt.towards_player_x);
    word(0x05DB4, s.hunt.towards_player_y);
    word(0x05DC8, s.hunt.corridor_way);
    word(0x05DCA, s.hunt.corridor_flags);
    word(0x05DCC, s.player.continues);
    word(0x05DD8, s.exit.open_count);
    word(0x05DDA, s.exit.sounded);
    word(0x05DDC, s.blocks.sweep_offset);
    word(0x05DE8, s.scroll.frozen);
    word(0x05DEE, s.player.score_hundreds);
    word(0x05E04, s.clock.minute_digit);
    word(0x05E06, s.clock.ten_digit);
    word(0x05E08, s.clock.second_digit);
    word(0x05E10, s.clock.minutes);
    word(0x05E12, s.clock.seconds);
    word(0x05E14, s.clock.frames);
    word(0x05E20, s.stage.over);
    word(0x05E22, s.enemies.linger_count);
    word(0x05E24, s.enemies.linger_cell);
    word(0x05E26, s.enemies.linger_mark);
    word(0x05E28, s.arena.lights_calls);
    word(0x05E2A, s.arena.lights_bright);
    word(0x05E2C, s.colours.light);
    word(0x05E30, s.stage.switches_done);
    word(0x05E32, s.stage.fade_wait);
    word(0x05E34, s.clock.warning);
    word(0x05E36, s.pause.latch);
    word(0x05E38, s.player.held);
    word(0x05E3A, s.pause.locked);
    word(0x05E3C, s.blocks.floor_state);
    word(0x05E3E, s.stage.wait);
    word(0x05E40, s.stage.progress);
    word(0x05E46, s.player.blast_on_special);
    word(0x05E48, s.stage.intro_runs);
    word(0x05E4A, s.stage.walk_in);
    word(0x05E4C, s.stage.walk_in_quarter);
    word(0x05E5A, s.stage.unread);
    word(0x05E5C, s.stage.leaving_frames);
    word(0x05EF9, s.scroll.layer1_y);
    word(0x05EFB, s.scroll.stage_y);
    word(0x05EFD, s.scroll.layer3_y);
    word(0x05EFF, s.scroll.layer1_x);
    word(0x05F01, s.scroll.stage_x);
    word(0x05F03, s.scroll.layer3_x);
    word(0x05F0B, s.scroll.x_fraction);
    memory[0x14003] = s.scene.fade_level;
    memory[0x14004] = s.scene.fades;
    word(0x14006, s.scene.frame);
    word(0x14008, s.scene.random_place);
    word(0x1400A, s.scene.random_behind);
    word(0x1400C, s.scene.centre_x);
    word(0x1400E, s.scene.centre_y);
    word(0x14012, s.scene.matrix_a);
    word(0x14014, s.scene.matrix_b);
    word(0x14016, s.scene.matrix_c);
    word(0x14018, s.scene.matrix_d);
    word(0x1401A, s.scene.scale);
    word(0x1401C, s.scene.angle);
    word(0x1401E, s.scene.last);
    word(0x14020, s.scene.first);
    word(0x14022, s.scene.scroll1_x);
    word(0x14024, s.scene.scroll1_y);
    word(0x14026, s.scene.scroll2_x);
    word(0x14028, s.scene.scroll2_y);
    word(0x1402A, s.scene.all_have_trophies);
    word(0x1402C, s.scene.pressed_on_any_pad);
    word(0x1402E, s.scene.pressed);
    word(0x01CB3, s.title.demo_runs);
    word(0x01CB5, s.menu.extra_arenas);
    word(0x01CC7, s.menu.match);
    word(0x01CCB, s.menu.rule_row);
    word(0x01CCD, s.menu.arena);
    word(0x01CCF, s.title.frames_counted);
    word(0x01CD1, s.title.presses_right);
    word(0x01CD3, s.title.demo_on);
    word(0x01FFE, s.title.idle);
    const auto words = [&word](uint32_t at, const auto &list) { for (uint16_t v : list) word(at, v), at += 2; };

    const BattleOptions &battle = s.battle.options, &menu = s.menu.options;
    words(0x05C44, battle.characters);
    words(0x05C4C, battle.played_by);
    word(0x05C54, battle.time_limit);
    word(0x05C58, battle.level_of_computers);
    word(0x05C5A, battle.battles_to_win);
    word(0x05C5C, battle.golden_bomber);
    word(0x05C3C, battle.champion);
    word(0x05C42, battle.prize);
    words(0x01CBF, menu.characters);
    words(0x14050, menu.played_by);
    word(0x01CA5, menu.level_of_computers);
    word(0x01CA7, menu.battles_to_win);
    word(0x01CA9, menu.time_limit);
    word(0x01CAB, menu.golden_bomber);
    word(0x01CAF, menu.champion);
    word(0x01CB1, menu.prize);
    words(0x01CB7, s.menu.picks);
    word(0x01CC9, s.menu.player_row);
    words(0x05E66, s.battle.wins);
    for (int i = 0; i < 2; i++) words(0x05C90 + 8 * i, s.battle.crowds[i]);
    // (six words are kept: the second crowd has two)
    words(0x05C9C, s.battle.crowds_kept[0]);
    word(0x05CA4, s.battle.crowds_kept[1][0]);
    word(0x05CA6, s.battle.crowds_kept[1][1]);

    for (int i = 0; i < 4; i++) word(0x05CF2 + 2 * i, s.arena.doors[i].step), word(0x05CFA + 2 * i, s.arena.doors[i].frames_left);
    for (int i = 0; i < 2; i++) word(0x05CDE + 4 * i, s.arena.fires[i].step), word(0x05CE0 + 4 * i, s.arena.fires[i].frames_left);
    words(0x05CEE, s.arena.fire_colours);
    word(0x05CC4, s.arena.belt_lever.step);
    word(0x05CC8, s.arena.belt_lever.frames_left);
    word(0x05CC6, s.arena.speed_lever.step);
    word(0x05CCA, s.arena.speed_lever.frames_left);
    words(0x05D06, s.arena.travellers);
    word(0x05CC0, s.arena.colour_frames);
    word(0x05CB8, s.arena.belt_frames);

    for (int i = 0; i < kMostPads; i++) {
        word(0x14030 + 6 * i, s.scene.pads[i].before);
        word(0x14032 + 6 * i, s.scene.pads[i].pressed);
        word(0x14034 + 6 * i, s.scene.pads[i].held);
        word(0x000C3 + 2 * i, s.pads.buttons[i]);
        memory[0x000CD + i] = s.pads.plugged[i];
    }
    word(0x1404E, s.scene.repeat_wait);

    words(0x00400, s.random.numbers);
    word(0x000F6, s.boss.bombs_dropped);
    word(0x01C7A, s.boss.frames);
    words(0x05C64, s.colours.sick_wait);

    // The bosses, as far as the bot looks at them.
    for (int i = 0; i < kMostBossRecords; i++) {
        const BossRecord &r = s.boss.records[i];
        const uint32_t at = 0x01000 + 0x40 * i;
        uint32_t state = r.state ? 0xCCFFFF : 0;
        for (auto [what, code] : {std::pair{Boss::state<&FinalBoss::fly>, 0xCCD139}, {Boss::state<&FinalBoss::hurt>, 0xCCD2E7},
                                  {Boss::state<&DroppedBomb::fall>, 0xCCB189}, {Boss::state<&DropMarker::blink>, 0xCCB2F1}})
            if (r.state == what) state = code;
        word(at, uint16_t(state));
        memory[at + 2] = uint8_t(state >> 16);
        word(at + 0x11, r.x);
        word(at + 0x14, r.y);
        word(at + 0x20, r.hit_points);
        word(at + 0x26, r.hurt_timer);
    }

    words(0x02620, s.objects.list);
    words(0x026A0, s.objects.cells);
    words(0x02720, s.objects.targets);
    words(0x02960, s.bombs.list);
    std::memcpy(memory + 0x8000, s.objects.records, sizeof s.objects.records);
    std::memcpy(memory + 0x5ECE, &s.player.kept_kit, sizeof s.player.kept_kit);
    std::memcpy(memory + 0xF000, s.objects.extra, sizeof s.objects.extra);

    // The play field, as far as the bot looks at it.
    const FieldState &f = s.field;
    words(0x1C000, f.maps.tiles);
    word(0x05AAC, f.light_switch[0].state);
    word(0x05AAE, f.light_switch[0].cell);
    for (int i = 0; i <= FieldState::kMostPanels; i++) {
        word(0x05B56 + 8 * i, f.gold_panels[i].state);
        word(0x05B58 + 8 * i, f.gold_panels[i].cell);
        if (f.gold_panels[i].is_end()) break;
    }
    for (int i = 0; i < 4; i++) {
        word(0x05828 + 0x40 * i, f.magnets[i].state);
        word(0x0582A + 0x40 * i, f.magnets[i].cell);
        word(0x05830 + 0x40 * i, f.magnets[i].facing);
    }
    words(0x03C48, f.hidden);
    for (int i = 0; i < 0x400; i++) {
        word(0x10300 + 2 * i, f.grow_places[i].cell);
        if (!f.grow_places[i].cell) break;
    }
    word(0x10B00, f.growing.picture);
    word(0x10B02, f.growing.cell);
}
