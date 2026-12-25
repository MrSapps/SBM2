/* Dead scratch ranges (port/dead_scratch.h). Included by game.c. */
#include "dead_scratch.h"
#include <stdlib.h>
#include <string.h>

/* Candidates come from SBM2_SCRATCHLOG over the battle scripts and replays; a range stays only
 * while the SBM2_POISON runs of all six replays still match the interpreter. The owner module's
 * adapter poisons its ranges as it returns. */
const DeadRange g_dead_scratch[] = {
    /* bombs (bombs.cpp: update_all, the blast code, the barrel) */
    { 0x1C, 0x1F, DEAD_BOMBS,  "bomb list index and slot counter of C0:E0AA / DEEE; every caller sets its own loop counters" },
    { 0x48, 0x4B, DEAD_BOMBS,  "opposite flame list and the item's graphics cell while a blast is resolved (C0:EAA7-ED42)" },
    { 0x4C, 0x4F, DEAD_BOMBS,  "the flame entry's cell and the entries-left counter of the blast loops" },
    { 0x5C, 0x5F, DEAD_BOMBS,  "cell step and cell of the flame entry (read only by the panel and push block routines)" },
    { 0x6A, 0x72, DEAD_BOMBS,  "the bomb being updated, the flame entry pointers and the owner pointer" },
    { 0x7C, 0x7E, DEAD_BOMBS,  "the small bomb the barrel places (C1:2736)" },
    { 0x7F, 0x84, DEAD_BOMBS,  "the animation table pointer and the bomb being painted (C0:E174, E980)" },
    { 0x40, 0x45, DEAD_BOMBS,  "target cell and pixel centre of the push block (C1:2811)" },
    { 0x85, 0x87, DEAD_BOMBS,  "the object the push block code allocates (C1:2EC4)" },
    { 0x97, 0x99, DEAD_BOMBS,  "slot record pointer of the magnet turn (C1:46E9)" },
    { 0x5D84, 0x5D89, DEAD_BOMBS, "centre cell, graphics index and attribute of the barrel blast (C1:26AA), read only by that routine" },
    /* BlastExtend* (Bomb::extend) */
    { 0x40, 0x43, DEAD_EXTEND, "previous graphics index and cell of the blast being extended (C0:323F-3423)" },
    { 0x4E, 0x4F, DEAD_EXTEND, "entries-left counter" },
    { 0x79, 0x7B, DEAD_EXTEND, "pointer to the last entry written and the saved +$7E byte" },
    /* magnets (magnet.cpp) */
    { 0x20, 0x20, DEAD_MAGNET, "slots left of the free object search (C1:2EC4)" },
    { 0x40, 0x45, DEAD_MAGNET, "scan counter and the pixel centre of a cell (C0:EE1C)" },
    { 0x5C, 0x5F, DEAD_MAGNET, "scan counter and the turn's graphics (C1:46E9)" },
    { 0x7F, 0x81, DEAD_MAGNET, "the free object search pointer" },
    { 0x85, 0x87, DEAD_MAGNET, "the object just found (C1:2EC4 leaves it for its caller; the carrier code is the only one)" },
    { 0x8E, 0x99, DEAD_MAGNET, "bomb and object pointers of the pull and catch routines, the slot record (C1:4579-46E9)" },
    /* objects (objects.cpp) */
    { 0x4A, 0x4D, DEAD_OBJECTS, "the pixel position handed to the map lookup (C0:BFE2)" },
    { 0x4E, 0x4F, DEAD_OBJECTS, "the map index it works out" },
    { 0x5E, 0x5F, DEAD_OBJECTS, "the tile it read (C0:BEA6)" },
    /* player motion (player_motion.cpp) */
    { 0x40, 0x43, DEAD_MOTION, "the speed left after a slide step (C0:C388-C4D9)" },
    { 0x4A, 0x4B, DEAD_MOTION, "the pad word (C0:C2CE)" },
    { 0x4E, 0x4F, DEAD_MOTION, "the pad bits of one axis (C0:C139, C1E3)" },
    /* thrown bombs (thrown.cpp, Object::spawn_from, Player::pick_up_bomb) */
    { 0x20, 0x20, DEAD_THROWN, "slots left of the effect slot search (C0:2F1B)" },
    { 0x70, 0x78, DEAD_THROWN, "the record pointer, the new object and the animation tables (C0:2196-21DC, 2F1B)" },
    { 0x7C, 0x7E, DEAD_THROWN, "the frame pointer of the animation (C0:21B0)" },
    { 0x82, 0x84, DEAD_THROWN, "the bomb whose blast mark is cleared (C0:E2F7)" },
    { 0x5BFE, 0x5C00, DEAD_THROWN, "the object pointer C0:2F1B keeps for C0:2F0A" },
    { 0x5C08, 0x5C0C, DEAD_THROWN, "the path pointer bytes of C0:2C03, copied on at once" },
    /* stage (stage.cpp: the cell search) */
    { 0x46, 0x4F, DEAD_STAGE, "pixel position, cell and graphics index of the cell search's last look (C0:37E2, 3778)" },
    { 0x40, 0x41, DEAD_STAGE_CELLS, "the cell counter of the map builders (C0:F6E5, C1:2139); not the decoders': UnpackRuns's caller counts VRAM addresses in $40" },
    { 0x42, 0x45, DEAD_STAGE_SETUP, "graphics map offsets and the run marker of the decoders (C0:F6E5, F2A0, 2024, CC:7D95)" },
    { 0x46, 0x49, DEAD_STAGE_SETUP, "row and word counters of the run decoders (C0:F2A0, 2024, CC:7D95); $4A and $4E are the callers'" },
    { 0x5D62, 0x5D63, DEAD_STAGE_SETUP, "the size of the block just expanded (C0:2024), read by its two callers only (C0:1F54, C1:2D91)" },
    { 0xBC, 0xBD, DEAD_STAGE_SETUP, "the run marker and the cell count of the decoders (C0:F2A0, 2024, F672, F840), their only readers" },
    { 0x5BF2, 0x5BF3, DEAD_STAGE_ITEMS, "the blocks still to go (C0:F50D)" },
    { 0x79, 0x7B, DEAD_STAGE_SETUP, "the tileset's graphics table pointer (C0:F6E5)" },
    { 0x58, 0x5F, DEAD_STAGE, "its row / column counters" },
    /* palette (palette.cpp: the stage's colours and the players') */
    { 0x40, 0x41, DEAD_PALETTE, "the colour counter of the row copies (C0:14DD, 14F4) and the world's row (C0:139E)" },
    { 0x6D, 0x7B, DEAD_PALETTE, "the copy's destination, the two source pointers and the world's table pointers (C0:1446, 131C)" },
    { 0x7F, 0x81, DEAD_PALETTE, "the address of level 7's row (C0:1498)" },
    /* screen, pads, random numbers (screen.cpp, pads.cpp, random.cpp) */
    { 0x40, 0x41, DEAD_SCREEN, "the register offset of the mode table (C0:F02A)" },
    { 0x73, 0x75, DEAD_SCREEN, "the mode table's pointer" },
    { 0x60, 0x61, DEAD_SCROLL, "the second layer's y position on its way to the PPU (C0:159E)" },
    { 0x40, 0x43, DEAD_PAUSE,  "the sound command of the pause (C1:09C3)" },
    { 0x40, 0x41, DEAD_PADS,   "the buttons being filtered (C0:1625-172A)" },
    { 0x40, 0x45, DEAD_RANDOM, "factors and product of the multiplications (C0:0D02, 0D20)" },
    { 0xD8, 0xD9, DEAD_RANDOM, "the multiplier C0:0D02 shifts out" },
    /* match (match.cpp) */
    { 0x40, 0x43, DEAD_MATCH, "the sound command (C0:0D34) and the players counted (C0:0A38, 0AC8)" },
    { 0x6A, 0x6C, DEAD_MATCH, "the player looked at (C0:01EE, 0B05, 0B8A)" },
    /* the tile lookup the C callers take as a value (stage.cpp: Stage_TileUnder) */
    { 0x4E, 0x4F, DEAD_TILE_LOOKUP,   "the map index C0:BFE2 leaves; its callers use the returned cell and tile" },
    /* player (player.cpp: bomb button) */
    { 0x1E, 0x1F, DEAD_PLAYER, "bomb list index of the check for a bomb under the player ($1C is the caller's object loop: not ours)" },
    { 0x5A, 0x5F, DEAD_PLAYER, "special cell list index, object list index, the player's cell" },
    { 0x6D, 0x6F, DEAD_PLAYER, "object pointer of the object-on-cell check" },
    { 0x79, 0x7E, DEAD_PLAYER, "the new bomb (C0:34C0 BombPlace) and what its blast extension leaves" },
    { 0x40, 0x43, DEAD_PLAYER, "what the blast extension leaves" },
    { 0x4E, 0x4F, DEAD_PLAYER, "entries-left counter of the blast extension" },
    { 0x97, 0x99, DEAD_PLAYER, "the Louie's object while it takes the hit (C1:2A3F)" },
    { 0x40, 0x45, DEAD_PLAYER, "the pixel centre of the cell a hazard puts the player in (C0:456D)" },
    /* sound (sound.cpp: the SPC upload, C3:A303 / A385) */
    { 0x08, 0x0D, DEAD_SOUND,  "transfer counter, block length and stream pointer of the upload (C3:A5CE, A647)" },
    { 0x70, 0x78, DEAD_SOUND,  "the pack list pointer the upload walks and the copies of the data pointer (C3:A385)" },
    /* scenes (scenes.cpp: the password screen) */
    { 0x40, 0x43, DEAD_SCENES, "the draw's tile word and slot counter (CC:1ABA, 1BD7)" },
    { 0x6A, 0x6C, DEAD_SCENES, "the value and limit pointers of the option rows (CC:6563, 66E0, 689B)" },
    { 0x7F, 0x80, DEAD_SCENES, "the row flag pointer of the option rows" },
    { 0x6D, 0x6E, DEAD_SCENES, "the digit cell the draw and the spinner point at (table CC:1A90)" },
    { 0x73, 0x78, DEAD_SCENES, "the cell table pointer, the code table pointer and the VRAM table pointer (CC:1AA0, 1926)" },
    { 0x7C, 0x7E, DEAD_SCENES, "the tile table pointer of the digit draw (CC:1AA0)" },
    /* bosses (bosses.cpp: the sun) */
    { 0x40, 0x4B, DEAD_PALETTE_FADES, "the colour and its channels on the way (CC:E7D4, E88A), the palette counted (CC:E95E)" },
    { 0x6A, 0x6F, DEAD_PALETTE_FADES, "the shown and the wanted colour's pointers (CC:E7D4)" },
    { 0x40, 0x43, DEAD_SCENE_RANDOM, "the product (CC:5A61)" },
    { 0x4A, 0x4D, DEAD_SCENE_RANDOM, "its factors" },
    { 0x40, 0x43, DEAD_BOSSES, "speed / spark mask / priority and the draw offsets handed to the boss routines (C:E73D, E36E, E655)" },
    { 0x6A, 0x6F, DEAD_BOSSES, "the child's code pointer and the box the checks take" },
    { 0x70, 0x72, DEAD_BOSSES, "the flame sense list and the record a spawned child got" },
    { 0x76, 0x7B, DEAD_BOSSES, "the hurt phase's flame and bomb lists" },
    /* the routines every boss calls (bosses.cpp); each adapter poisons only what its routine wrote,
     * the callers keep other values in the same bytes (the spark spawn reads $48/$4A it set) */
    { 0x44, 0x45, DEAD_BOSS_CHILD, "the record a new child was linked in front of (C:E655)" },
    { 0x46, 0x4D, DEAD_BOSS_FLAME, "the cell, tile and pixel position of the sense point (C:A266, A2C4)" },
    { 0x46, 0x47, DEAD_BOSS_BOX, "the last compare value of the box test (C:A573, 9775)" },
    { 0x73, 0x75, DEAD_BOSS_HURT, "the palette script record the hurt flash hands to C:E3D0" },
    { 0x42, 0x45, DEAD_BOSS_SETUP, "the counters of the tile decompression (C:E446) of the boss setups (C:97F0, A9EE, BE05, C63D) and of the scene picture (C:E32E)" },
    { 0x48, 0x49, DEAD_BOSS_SETUP, "the run counter of the same" },
    { 0x6A, 0x6F, DEAD_BOSS_SETUP, "the decompression's output pointer, the tile source pointer and the last child's code pointer" },
    { 0x70, 0x78, DEAD_BOSS_SETUP, "the colour copies' pointers, the scene map pointers and the last child's record" },
    /* enemies (enemies.cpp, objects.cpp: the walker core) */
    { 0x52, 0x53, DEAD_ENEMIES, "centre tolerance of the near-centre test (C1:6315, 6366)" },
    { 0x5E, 0x5F, DEAD_ENEMY_CELL, "the random direction pick (C1:6466), the harmless-type scan (C1:5624)" },
    { 0x22, 0x23, DEAD_CONTACT, "the list position of the enemy-on-cell scan (C1:558E)" },
    { 0x97, 0x99, DEAD_CONTACT, "the pointer to the object the scan looks at (C1:558E)" },
    { 0x20, 0x21, DEAD_ALLOC, "the slot count of the free-object search (C1:2EC4)" },
    { 0x7F, 0x81, DEAD_ALLOC, "the slot pointer of the free-object search (C1:2EC4)" },
    { 0x85, 0x87, DEAD_ALLOC, "the free object it found (C1:2EC4)" },
    { 0x40, 0x42, DEAD_DROP, "the tile table pointer of a dropped carried object (C1:525E)" },
    { 0x58, 0x59, DEAD_DROP, "the heading of a dropped carried object (C1:525E)" },
    { 0x7F, 0x81, DEAD_DISPATCH, "the jump vector of the type routine (C1:61E8)" },
    { 0x40, 0x45, DEAD_CHASE, "the cell and its centre of a chaser's step, detour and turns (C1:8843-8EA9); not the probed cell ($46, LastCellTested: real state, C1:64D6 reads it)" },
    { 0x40, 0x45, DEAD_WALK, "the cell and its pixel centre of a walker's step (C1:77AD, 8074, 9BFB via C0:EE1C), the neighbour scan's cell (C1:6571), a look's step, cell and range (C1:8AF9): left by the native type routines unwritten" },
    { 0x68, 0x69, DEAD_SIGHT, "the list position of the look for a bomb layer in the cell (C1:813D), set and read there only" },
    { 0xA6, 0xA8, DEAD_SIGHT, "the pointer to the object that look is at (C1:813D), set and read there only" },
    { 0x50, 0x51, DEAD_SIGHT, "the direction a look for the player noted (C1:8AF9, 9325-942A): only the routine that looked reads it" },
    /* sprites (sprites.cpp) */
    { 0x40, 0x4F, DEAD_SPRITES, "a piece's offset, attributes, high bits and tile copy (C0:9DBB-A0B8)" },
    { 0x79, 0x7B, DEAD_SPRITES, "the pointer to the piece drawn (C0:9D93)" },
    { 0x1C, 0x1D, DEAD_DRAW_ORDER, "the position in the draw list (C1:0F10)" },
    { 0x20, 0x23, DEAD_DRAW_ORDER, "the position of the sort (C0:28A7), the counters of the slot share-out (C0:2869)" },
    { 0x40, 0x43, DEAD_DRAW_ORDER, "the compare and swap words of the sort (C0:28A7)" },
    { 0x6A, 0x6B, DEAD_DRAW_ORDER, "the object drawn (C1:0F10)" },
    { 0x9A, 0x9C, DEAD_DRAW_ORDER, "the object put into the draw list (C1:0F10)" },
    /* objects (object_motion.cpp, object_list.cpp) */
    { 0x40, 0x43, DEAD_HEADING, "the headings along the two axes (C0:A8D3)" },
    { 0x48, 0x4F, DEAD_OBJECT_CELL, "the position of the object (C0:A4F7, A515)" },
    { 0x40, 0x42, DEAD_ANIMATION, "a script's jump target (C0:2675), the animation number (C0:1DCB)" },
    { 0x48, 0x4F, DEAD_ANIMATION, "the flags and direction being changed (C0:22E2, 224A)" },
    { 0x73, 0x7F, DEAD_ANIMATION, "the pointers to the script, its lists and the command's code (C0:249D, 21B0, 21DC, C1:4E82)" },
    { 0x80, 0x81, DEAD_ANIMATION, "the rest of the last one" },
    { 0x76, 0x78, DEAD_START_ANIMATION, "the pointer to the animation's sets (C0:21DC); the callers keep a pointer in $73" },
    { 0x7C, 0x7E, DEAD_START_ANIMATION, "the pointer to its frames (C0:21B0)" },
    { 0x1E, 0x1F, DEAD_OBJECT_LIST, "the slot count (C1:540F, C0:28F6)" },
    { 0x40, 0x43, DEAD_OBJECT_LIST, "the headings along the two axes (C0:A8D3)" },
    { 0x6A, 0x6B, DEAD_OBJECT_LIST, "the object looked at" },
    { 0x20, 0x21, DEAD_STAGE_OBJECTS, "a byte after the stage's list (C0:1D91)" },
    { 0x70, 0x7F, DEAD_STAGE_OBJECTS, "the record's address (C0:2153), the animation's pointers" },
    { 0xB2, 0xB6, DEAD_STAGE_OBJECTS, "the position in the stage's list, the slot number (C0:2460)" },
    { 0x48, 0x4F, DEAD_PLAIN_TYPES, "positions, counters and cells of the enemy types that report nothing (C1:B347, BA6B)" },
    { 0x56, 0x57, DEAD_PLAIN_TYPES, "the cell the igniter looks for a bomb on (C1:BBD9)" },
    { 0x9D, 0x9F, DEAD_PLAIN_TYPES, "the magnet record pointer (C1:AC2E)" },
    { 0xA0, 0xA2, DEAD_PLAIN_TYPES, "the bomb pointer of the igniter's bomb search (C1:BBD9)" },
    { 0x5C0E, 0x5C11, DEAD_PLAIN_TYPES, "the cell and graphics index handed to C0:EE71 (C1:AF90)" },
    { 0x5C86, 0x5C88, DEAD_PLAIN_TYPES, "the bomb pointer kept across C0:EE71 (C1:AF90)" },
    { 0x2A70, 0x2A79, DEAD_PLAIN_TYPES, "the four distances a bomb eater sorts (C1:B440, C0:28A7); every user of the list fills it first" },
    /* blocks (blocks.cpp) */
    { 0x1E, 0x1E, DEAD_BLOCKS, "the slot count of the record search (C0:DE63, DEA5)" },
    { 0x20, 0x23, DEAD_BLOCKS, "positions in the bomb and object lists (C0:D7F3, DD9B, C1:03D2)" },
    { 0x40, 0x51, DEAD_BLOCKS, "cells, centres, pictures, counters (C0:D52B-DE13, F428, C1:0761, 2200); not $52, which thrown bombs take along" },
    { 0x54, 0x5F, DEAD_BLOCKS, "cells, centres, pictures, counters (C0:D52B-DE13, F428, C1:0761, 2200)" },
    { 0x6A, 0x6B, DEAD_BLOCKS, "the record or bomb looked at" },
    { 0x6D, 0x6F, DEAD_BLOCKS, "the pointer to the pictures (C0:DA60, DCDA)" },
    { 0x70, 0x78, DEAD_BLOCKS, "the bomb's owner (C0:E651), the pointers of a spawned object (C0:2196)" },
    { 0x7C, 0x7E, DEAD_BLOCKS, "the frame pointer of its animation (C0:21B0)" },
    { 0x82, 0x87, DEAD_BLOCKS, "the bomb found (C0:DB61), the dust object (C1:0761)" },
    { 0x97, 0x99, DEAD_BLOCKS, "the object looked at (C0:D9F0, DD9B)" },
    { 0xAC, 0xAE, DEAD_BLOCKS, "the record kept over the bomb search (C1:03D2)" },
    { 0x2860, 0x28A1, DEAD_BLOCKS, "the list of the live records (C0:DE63, DEA5); made anew by each user" },
    { 0x5DE6, 0x5DE7, DEAD_BLOCKS, "a word C0:E076 zeroes and nothing reads" },
    { 0x5CD8, 0x5CDD, DEAD_BLOCKS, "the picture, time and tile due (C0:DA60)" },
    /* the buttons for bombs (player.cpp, bombs.cpp) */
    { 0x40, 0x43, DEAD_BOMB_BUTTONS, "positions in the bomb and object lists, the owner compared (C0:2B25, 29FD)" },
    { 0x48, 0x49, DEAD_BOMB_BUTTONS, "the owner whose bombs are listed (C0:2A7A)" },
    { 0x7C, 0x7E, DEAD_BOMB_BUTTONS, "the bomb looked at (C0:2B25, 2AB5)" },
    { 0x97, 0x99, DEAD_BOMB_BUTTONS, "the sliding bomb (C0:29FD)" },
    { 0x29E0, 0x2A6F, DEAD_BOMB_BUTTONS, "the remote bombs and their serials (C0:2B25); only 2AB5 reads them" },
    { 0x5CAE, 0x5CB0, DEAD_BOMB_BUTTONS, "the player kept while a bomb lands (C0:29C0)" },
    { 0x5CB2, 0x5CB3, DEAD_BOMB_BUTTONS, "the list position kept (C0:29C0)" },
    { 0x4E, 0x4F, DEAD_BLAST_CLEAR, "cells left (C0:E318-E3E7)" },
    { 0x5E, 0x5F, DEAD_BLAST_CLEAR, "the cell cleared last" },
    { 0x70, 0x72, DEAD_BLAST_CLEAR, "the flame entry; the kick sets it anew at once" },
    /* bombs on the move (moving_bomb.cpp) */
    { 0x22, 0x23, DEAD_MOVING_BOMB, "the position in the object list (C0:8C6F)" },
    { 0x40, 0x45, DEAD_MOVING_BOMB, "headings, centres, path pointers, a list position (C0:8537-9354)" },
    { 0x48, 0x4F, DEAD_MOVING_BOMB, "the position looked up (C1:2FC2-3076)" },
    { 0x54, 0x5F, DEAD_MOVING_BOMB, "cells, the bomb's kind and position, list positions (C0:8537, 865F-87A8, C1:04A0, 0F81, 1F95)" },
    { 0x6D, 0x7F, DEAD_MOVING_BOMB, "the object looked at (C0:86B4-87A8), the path pointers, the bomb" },
    { 0x85, 0x87, DEAD_MOVING_BOMB, "the object in the way (C0:8537, 8D6A)" },
    { 0x8B, 0x8D, DEAD_MOVING_BOMB, "the bomb kept while a player loses its own (C0:8537)" },
    { 0x97, 0x99, DEAD_MOVING_BOMB, "the players left, the object on a belt (C0:8D6A, 8C6F)" },
    { 0xAF, 0xB1, DEAD_MOVING_BOMB, "the object looked at (C1:04A0, 050E)" },
    { 0x5C04, 0x5C05, DEAD_MOVING_BOMB, "whether a player was hit (C0:8D6A)" },
    { 0x5C0C, 0x5C0D, DEAD_MOVING_BOMB, "the tile an item lands on (C0:93F6)" },
    { 0x5C0E, 0x5C11, DEAD_MOVING_BOMB, "the cell and graphics index handed to C0:EE71" },
    { 0x5C86, 0x5C88, DEAD_MOVING_BOMB, "the bomb kept across C0:EE71" },
    { 0x5E5E, 0x5E60, DEAD_MOVING_BOMB, "a pointer kept (C1:0000)" },
    /* what a player loses (player_items.cpp) */
    { 0x20, 0x21, DEAD_ITEM_LOSS, "slots left of the effect slot search (C0:2F1B)" },
    { 0x40, 0x43, DEAD_ITEM_LOSS, "the path pointer (C0:2C59), the sound" },
    { 0x70, 0x84, DEAD_ITEM_LOSS, "the spawned object's pointers, the code of a sort (C0:8F02), the player" },
    { 0x5BFE, 0x5C00, DEAD_ITEM_LOSS, "the object pointer C0:2F1B keeps for C0:2F0A" },
    { 0x5C04, 0x5C05, DEAD_ITEM_LOSS, "whether a player was hit (C0:8D6A)" },
    { 0x5C08, 0x5C0C, DEAD_ITEM_LOSS, "the path pointer bytes of C0:2C59, copied on at once" },
    { 0x5C70, 0x5C7B, DEAD_ITEM_LOSS, "things to lose, their count, the turn (C0:914A-9231)" },
    { 0x5C84, 0x5C85, DEAD_ITEM_LOSS, "the picture of the thing lost (C0:8F02)" },
    /* hud (hud.cpp) */
    { 0x40, 0x41, DEAD_HUD_SPLIT, "the remainder of the decimal split (C1:1CA3)" },
    { 0x60, 0x67, DEAD_HUD_WORDS, "the digits' map words the counters, the wins and the team wins are written from (C1:1A24, 1195D, 116D2)" },
    { 0x5DEC, 0x5DED, DEAD_HUD_WORDS, "whether the score has shown a digit yet (C1:1AAE), set again every time it draws" },
    { 0x5DF0, 0x5DF9, DEAD_HUD_SPLIT, "the score's digits (C1:1BA3), only turned into the map words at $5DFA" },
    { 0x5E16, 0x5E1F, DEAD_HUD_SPLIT, "the digits of the decimal split (C1:1CA3), read by the routine that split" },
    /* a player's frame (player_update.cpp, player_walls.cpp); not $52 and $82, which bombs on the move read */
    { 0x1E, 0x20, DEAD_PLAYER_UPDATE, "bombs and slots left of the searches (C0:B1F8, 2F1B)" },
    { 0x40, 0x45, DEAD_PLAYER_UPDATE, "headings, list positions, cell centres (C0:A8D3, AC8D, B155)" },
    { 0x48, 0x51, DEAD_PLAYER_UPDATE, "the position looked up, the cell it kicks from (C0:A98E-BFE1)" },
    { 0x54, 0x5F, DEAD_PLAYER_UPDATE, "the cell ahead, the bomb scan's position and list index (C0:AA13-AB8B, AC8D, B155)" },
    { 0x6D, 0x7E, DEAD_PLAYER_UPDATE, "the object looked at, the spawned object's pointers (C0:AA13, 2196-21DC)" },
    { 0x7F, 0x81, DEAD_PLAYER_UPDATE, "the jump into the direction table (C0:A98E)" },
    { 0x85, 0x8A, DEAD_PLAYER_UPDATE, "the object in the way, the bomb kept while it is knocked down (C0:AC8D, B155)" },
    { 0x5BF4, 0x5BFB, DEAD_PLAYER_UPDATE, "the point tested, the slide's flags (C0:A98E-BE75); C0:F50D sets its own" },
    { 0x5BFE, 0x5C03, DEAD_PLAYER_UPDATE, "the tiles at the corners and ahead (C0:AED4-BE75)" },
    { 0x5C0C, 0x5C0F, DEAD_PLAYER_UPDATE, "the direction it turns to (C0:AE25), the cell handed to C0:EE1C" },
    { 0x5C80, 0x5C81, DEAD_PLAYER_UPDATE, "the sides that are shut (C0:B505-B62C)" },
    { 0x5CA8, 0x5CA9, DEAD_PLAYER_UPDATE, "the direction of a push (C0:ACD4)" },
    { 0x5E2E, 0x5E2F, DEAD_PLAYER_UPDATE, "the cell of the block it pushes (C0:AC4B)" },
    { 0x5CAA, 0x5CAD, DEAD_MOVING_BOMB, "the pushed block's cell and graphics index (C0:9543, 958B)" },
    /* a player thrown off its cell (player_pushed_off.cpp) */
    { 0x40, 0x45, DEAD_PUSHED_OFF, "the way it goes, the cell centre (C0:843E, 83C2, EE1C)" },
    { 0x48, 0x4F, DEAD_PUSHED_OFF, "the position looked up (C0:BEA6)" },
    /* a player on a spring (player_spring.cpp) */
    { 0x40, 0x45, DEAD_SPRING, "the direction the pad says, the cell centre (C0:5F45, EE1C)" },
    { 0x48, 0x4F, DEAD_SPRING, "the position looked up (C0:BEA6)" },
    { 0x5A, 0x5F, DEAD_SPRING, "the search for the spring's record (C0:486F, 48F5)" },
    { 0x70, 0x75, DEAD_SPRING, "the shadow's record and object (C0:4C0C, 5B89)" },
    /* the battle arenas (battle_arena.cpp, player_arena.cpp); $52 is real state (the last kick's step) */
    { 0x40, 0x45, DEAD_BATTLE_ARENA, "the colours' offsets, the lever's picture, the cell centre (C0:3EBB, 40EF, EE1C)" },
    { 0x48, 0x51, DEAD_BATTLE_ARENA, "the picture put, the position looked up (C0:3778, 3E2B)" },
    { 0x58, 0x5F, DEAD_BATTLE_ARENA, "the search of the map, the mark put (C0:3778, 3E2B)" },
    { 0x70, 0x75, DEAD_BATTLE_ARENA, "the skull's record and object (C0:EE71)" },
    { 0x7F, 0x81, DEAD_BATTLE_ARENA, "the jump into the table (C0:36E6)" },
    { 0x88, 0x8A, DEAD_BATTLE_ARENA, "the list of pictures (C0:3896, 3AD0)" },
    { 0x94, 0x99, DEAD_BATTLE_ARENA, "the code looked for, the list made (C0:3761)" },
    { 0x5C0E, 0x5C11, DEAD_BATTLE_ARENA, "the cell and graphics index handed to C0:EE71" },
    { 0x5CE6, 0x5CEB, DEAD_BATTLE_ARENA, "the position in the lists, the cell and graphics index put (C0:38BC, 3AF6)" },
    /* the players the game plays (computer_player.cpp) */
    { 0x40, 0x45, DEAD_COMPUTER_PLAYER, "the player's number times 3, half cells compared, the cell centre (C0:1DCB, C67F, EE1C)" },
    { 0x4A, 0x51, DEAD_COMPUTER_PLAYER, "the position looked up, the cell looked at (C0:BEA6, C1:7CA9); not $52" },
    { 0x54, 0x5F, DEAD_COMPUTER_PLAYER, "the ways out compared, distances, the cell looked at (C0:CA11, C86D, D344)" },
    { 0x88, 0x8A, DEAD_COMPUTER_PLAYER, "the rival (C0:CE91)" },
    { 0x94, 0x99, DEAD_COMPUTER_PLAYER, "the route and the step (C0:D504, CD53)" },
    { 0x5DB8, 0x5DC7, DEAD_COMPUTER_PLAYER, "the ways out (C1:7CA9-7EB5)" },
    { 0x5DCE, 0x5DD5, DEAD_COMPUTER_PLAYER, "what lies each way (C0:D13D-D403)" },
    /* players that push each other (crowd.cpp) */
    { 0x40, 0x45, DEAD_CROWD, "the distance of two players, the members shared out (C0:7EAE, 7DD6)" },
    { 0x50, 0x51, DEAD_CROWD, "the position in the row, who presses against whom (C0:6B1B, 74F8); not $52, a kick's step" },
    { 0x54, 0x57, DEAD_CROWD, "who presses against whom (C0:6B1B)" },
    { 0x5C, 0x5F, DEAD_CROWD, "the two sides' pressure (C0:7A7F)" },
    { 0x6D, 0x75, DEAD_CROWD, "the members (C0:7DD6, 7111)" },
    { 0x7F, 0x8D, DEAD_CROWD, "the member looked at, the two of a pair (C0:6FE3, 6B1B)" },
    { 0x97, 0x99, DEAD_CROWD, "the member looked at (C0:6B94)" },
    { 0x22, 0x23, DEAD_PLAYER_ARENA, "the position in the object list (C0:5182)" },
    { 0x40, 0x45, DEAD_PLAYER_ARENA, "directions, pictures, cell centres (C0:4337-68B6)" },
    { 0x48, 0x51, DEAD_PLAYER_ARENA, "the position looked up, the teleport's number (C0:4D33, 5264)" },
    { 0x5A, 0x5F, DEAD_PLAYER_ARENA, "the pixels it is pushed back, the cell looked for (C0:5182, 5264)" },
    { 0x70, 0x75, DEAD_PLAYER_ARENA, "the shadow's record and object (C0:4C0C, 5B89)" },
    { 0x7F, 0x81, DEAD_PLAYER_ARENA, "the jump into the tables (C0:4337, 5741)" },
    { 0x85, 0x87, DEAD_PLAYER_ARENA, "the player while its bomb flies off (C0:4599)" },
    { 0x97, 0x99, DEAD_PLAYER_ARENA, "the object looked at (C0:5182)" },
    { 0xAF, 0xB1, DEAD_PLAYER_ARENA, "the object looked at (C1:0456)" },
    { 0x5C0E, 0x5C0F, DEAD_PLAYER_ARENA, "the cell handed to C0:EE1C (C0:4D98, 456D)" },
    /* the player's part of a stage frame (stage_frame.cpp, stage_world.cpp, player_floor.cpp) */
    { 0x40, 0x45, DEAD_STAGE_WORLD, "the cell looked for, the colours' offsets, cell centres (C1:40B9, 42A5, 4CAB)" },
    { 0x48, 0x4F, DEAD_STAGE_WORLD, "the player's neighbours, the position looked up (C1:4CAB, C0:BEA6)" },
    { 0x54, 0x5F, DEAD_STAGE_WORLD, "the cells ahead of the player, the traps left (C0:642B, C1:4CAB)" },
    { 0x7F, 0x81, DEAD_STAGE_WORLD, "the jump into the tables (C1:4031, 4281)" },
    /* field items (field_items.cpp) */
    { 0x20, 0x21, DEAD_FIELD_ITEMS, "slots left of the search (C1:2EF9)" },
    { 0x40, 0x45, DEAD_FIELD_ITEMS, "the list's fill, the cell looked at, the cell centre (C0:9712, EE1C)" },
    { 0x48, 0x51, DEAD_FIELD_ITEMS, "the position looked up, the number put (C0:A515, 963E)" },
    { 0x7F, 0x81, DEAD_FIELD_ITEMS, "the slot looked at (C1:2EF9)" },
    { 0x85, 0x87, DEAD_FIELD_ITEMS, "the slot taken (C1:2EF9)" },
    { 0x5E42, 0x5E43, DEAD_FIELD_ITEMS, "the cell; nothing reads it (C0:963E)" },
    /* menu widgets (menu.cpp) */
    { 0x40, 0x45, DEAD_MENU_DRAW, "the tile word, the loop counters and the VRAM word of the menu drawers (CC:661F, 7A64-7BC3); every caller sets $44 before a block" },
    { 0x6A, 0x6C, DEAD_MENU_DRAW, "the pointer into the rows' pictures and the tile bytes, left advanced (CC:661F, 69C1, 7A9E, 7BC3)" },
    { 0x6D, 0x72, DEAD_MENU_LISTS, "the tile table of the block lists and the list's own pointer, left advanced (CC:7A64, 7B8B)" },
    { 0x40, 0x43, DEAD_SCENE_GRAPHICS, "the VRAM word, the row and column counters of the scenes' graphics loaders (CC:7C4B, 613A)" },
    { 0x6D, 0x6F, DEAD_SCENE_GRAPHICS, "the bank pointer of the VRAM bank loader, left advanced (CC:7C4B)" },
    { 0x6D, 0x6F, DEAD_MENU_PADS, "the pointer into the table of the winner's pad (CC:75EB)" },
};
const int g_ndead_scratch = sizeof g_dead_scratch / sizeof g_dead_scratch[0];

static uint8_t s_dead_mask[0x20000];
static int s_dead_ready;

int dead_scratch(uint32_t off)
{
    if (!s_dead_ready) {
        for (int i = 0; i < g_ndead_scratch; i++)
            for (uint32_t a = g_dead_scratch[i].lo; a <= g_dead_scratch[i].hi; a++) s_dead_mask[a] = 1;
        s_dead_ready = 1;
    }
    return off < 0x20000 && s_dead_mask[off];
}

void dead_scratch_poison(int owner)
{
    static int on = -1;
    static unsigned long mask = ~0ul;       /* SBM2_POISON_MASK=hex: only the owners with their bit set (to find a live range) */
    if (on < 0) {
        const char *e = getenv("SBM2_POISON"), *m = getenv("SBM2_POISON_MASK");
        on = e && *e == '1';
        if (m && *m) mask = strtoul(m, 0, 16);
    }
    if (!on || !(owner < 64 ? mask >> owner & 1 : mask >> 63)) return;
    for (int i = 0; i < g_ndead_scratch; i++)
        if (g_dead_scratch[i].owner == owner)
            for (uint32_t a = g_dead_scratch[i].lo; a <= g_dead_scratch[i].hi; a++) g_ram[a] = 0xA5;
}
