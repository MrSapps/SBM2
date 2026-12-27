// The ranges, by the module that stopped writing them.
#include "dead_scratch.hpp"

#include <bitset>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace {

struct Range {
    uint16_t first, last;
    const char *why;
};

const Range kRanges[] = {
    // bombs (bombs.cpp: update_all, the blast code, the barrel)
    { 0x1C, 0x1F, "what the last loop of the frame leaves: list index and slot counter (C0:E0AA, DEEE, C1:0F10). Within a frame $1C is real: the tag of the things made" },
    { 0x48, 0x4B, "opposite flame list and the item's graphics cell while a blast is resolved (C0:EAA7-ED42)" },
    { 0x4C, 0x4F, "the flame entry's cell and the entries-left counter of the blast loops" },
    { 0x5C, 0x5F, "cell step and cell of the flame entry (read only by the panel and push block routines)" },
    { 0x6A, 0x72, "the bomb being updated, the flame entry pointers and the owner pointer" },
    { 0x7C, 0x7E, "the small bomb the barrel places (C1:2736)" },
    { 0x7F, 0x84, "the animation table pointer and the bomb being painted (C0:E174, E980)" },
    { 0x40, 0x45, "target cell and pixel centre of the push block (C1:2811)" },
    { 0x85, 0x87, "the object the push block code allocates (C1:2EC4)" },
    { 0x97, 0x99, "slot record pointer of the magnet turn (C1:46E9)" },
    { 0x5D84, 0x5D89, "centre cell, graphics index and attribute of the barrel blast (C1:26AA), read only by that routine" },
    // BlastExtend* (Bomb::extend)
    { 0x40, 0x43, "previous graphics index and cell of the blast being extended (C0:323F-3423)" },
    { 0x4E, 0x4F, "entries-left counter" },
    { 0x79, 0x7B, "pointer to the last entry written and the saved +$7E byte" },
    // magnets (magnet.cpp)
    { 0x20, 0x20, "slots left of the free object search (C1:2EC4)" },
    { 0x40, 0x45, "scan counter and the pixel centre of a cell (C0:EE1C)" },
    { 0x5C, 0x5F, "scan counter and the turn's graphics (C1:46E9)" },
    { 0x7F, 0x81, "the free object search pointer" },
    { 0x85, 0x87, "the object just found (C1:2EC4 leaves it for its caller; the carrier code is the only one)" },
    { 0x8E, 0x99, "bomb and object pointers of the pull and catch routines, the slot record (C1:4579-46E9)" },
    // objects (objects.cpp)
    { 0x4A, 0x4D, "the pixel position handed to the map lookup (C0:BFE2)" },
    { 0x4E, 0x4F, "the map index it works out" },
    { 0x5E, 0x5F, "the tile it read (C0:BEA6)" },
    // player motion (player_motion.cpp)
    { 0x40, 0x43, "the speed left after a slide step (C0:C388-C4D9)" },
    { 0x4A, 0x4B, "the pad word (C0:C2CE)" },
    { 0x4E, 0x4F, "the pad bits of one axis (C0:C139, C1E3)" },
    // thrown bombs (thrown.cpp, Object::spawn_from, Player::pick_up_bomb)
    { 0x20, 0x20, "slots left of the effect slot search (C0:2F1B)" },
    { 0x70, 0x78, "the record pointer, the new object and the animation tables (C0:2196-21DC, 2F1B)" },
    { 0x7C, 0x7E, "the frame pointer of the animation (C0:21B0)" },
    { 0x82, 0x84, "the bomb whose blast mark is cleared (C0:E2F7)" },
    { 0x5BFE, 0x5C00, "the object pointer C0:2F1B keeps for C0:2F0A" },
    { 0x5C08, 0x5C0C, "the path pointer bytes of C0:2C03, copied on at once" },
    // stage (stage.cpp: the cell search)
    { 0x46, 0x4F, "pixel position, cell and graphics index of the cell search's last look (C0:37E2, 3778)" },
    { 0x40, 0x41, "the cell counter of the map builders (C0:F6E5, C1:2139); not the decoders': UnpackRuns's caller counts VRAM addresses in $40" },
    { 0x42, 0x45, "graphics map offsets and the run marker of the decoders (C0:F6E5, F2A0, 2024, CC:7D95)" },
    { 0x46, 0x49, "row and word counters of the run decoders (C0:F2A0, 2024, CC:7D95); $4A and $4E are the callers'" },
    { 0x5D62, 0x5D63, "the size of the block just expanded (C0:2024), read by its two callers only (C0:1F54, C1:2D91)" },
    { 0xBC, 0xBD, "the run marker and the cell count of the decoders (C0:F2A0, 2024, F672, F840), their only readers" },
    { 0x5BF2, 0x5BF3, "the blocks still to go (C0:F50D)" },
    { 0x79, 0x7B, "the tileset's graphics table pointer (C0:F6E5)" },
    { 0x58, 0x5F, "its row / column counters" },
    // palette (palette.cpp: the stage's colours and the players')
    { 0x40, 0x41, "the colour counter of the row copies (C0:14DD, 14F4) and the world's row (C0:139E)" },
    { 0x6D, 0x7B, "the copy's destination, the two source pointers and the world's table pointers (C0:1446, 131C)" },
    { 0x7F, 0x81, "the address of level 7's row (C0:1498)" },
    // screen, pads, random numbers (screen.cpp, pads.cpp, random.cpp)
    { 0x40, 0x41, "the register offset of the mode table (C0:F02A)" },
    { 0x73, 0x75, "the mode table's pointer" },
    { 0x60, 0x61, "the second layer's y position on its way to the PPU (C0:159E)" },
    { 0x40, 0x43, "the sound command of the pause (C1:09C3)" },
    { 0x40, 0x41, "the buttons being filtered (C0:1625-172A)" },
    { 0x40, 0x45, "factors and product of the multiplications (C0:0D02, 0D20)" },
    { 0xD8, 0xD9, "the multiplier C0:0D02 shifts out" },
    // match (match.cpp)
    { 0x40, 0x43, "the sound command (C0:0D34) and the players counted (C0:0A38, 0AC8)" },
    { 0x6A, 0x6C, "the player looked at (C0:01EE, 0B05, 0B8A)" },
    // the tile lookup the C callers take as a value (stage.cpp: Stage_TileUnder)
    { 0x4E, 0x4F, "the map index C0:BFE2 leaves; its callers use the returned cell and tile" },
    // player (player.cpp: bomb button)
    { 0x1E, 0x1F, "bomb list index of the check for a bomb under the player ($1C is the caller's object loop: not ours)" },
    { 0x5A, 0x5F, "special cell list index, object list index, the player's cell" },
    { 0x6D, 0x6F, "object pointer of the object-on-cell check" },
    { 0x79, 0x7E, "the new bomb (C0:34C0 BombPlace) and what its blast extension leaves" },
    { 0x40, 0x43, "what the blast extension leaves" },
    { 0x4E, 0x4F, "entries-left counter of the blast extension" },
    { 0x97, 0x99, "the Louie's object while it takes the hit (C1:2A3F)" },
    { 0x40, 0x45, "the pixel centre of the cell a hazard puts the player in (C0:456D)" },
    // sound (sound.cpp: the SPC upload, C3:A303 / A385)
    { 0x08, 0x0D, "transfer counter, block length and stream pointer of the upload (C3:A5CE, A647)" },
    { 0x70, 0x78, "the pack list pointer the upload walks and the copies of the data pointer (C3:A385)" },
    // scenes (password_screen.cpp)
    { 0x40, 0x43, "the draw's tile word and slot counter (CC:1ABA, 1BD7)" },
    { 0x6A, 0x6C, "the value and limit pointers of the option rows (CC:6563, 66E0, 689B)" },
    { 0x7F, 0x80, "the row flag pointer of the option rows" },
    { 0x6D, 0x6E, "the digit cell the draw and the spinner point at (table CC:1A90)" },
    { 0x73, 0x78, "the cell table pointer, the code table pointer and the VRAM table pointer (CC:1AA0, 1926)" },
    { 0x7C, 0x7E, "the tile table pointer of the digit draw (CC:1AA0)" },
    // bosses (boss_sun*.cpp)
    { 0x40, 0x4B, "the colour and its channels on the way (CC:E7D4, E88A), the palette counted (CC:E95E)" },
    { 0x6A, 0x6F, "the shown and the wanted colour's pointers (CC:E7D4)" },
    { 0x40, 0x43, "the product (CC:5A61)" },
    { 0x4A, 0x4D, "its factors" },
    { 0x40, 0x43, "speed / spark mask / priority and the draw offsets handed to the boss routines (C:E73D, E36E, E655)" },
    { 0x6A, 0x6F, "the child's code pointer and the box the checks take" },
    { 0x70, 0x72, "the flame sense list and the record a spawned child got" },
    { 0x76, 0x7B, "the hurt phase's flame and bomb lists" },
    /* the routines every boss calls (boss.cpp, boss_shared.cpp); each adapter poisons only what its routine wrote,
     * the callers keep other values in the same bytes (the spark spawn reads $48/$4A it set) */
    { 0x44, 0x45, "the record a new child was linked in front of (C:E655)" },
    { 0x46, 0x4D, "the cell, tile and pixel position of the sense point (C:A266, A2C4)" },
    { 0x46, 0x47, "the last compare value of the box test (C:A573, 9775)" },
    { 0x73, 0x75, "the palette script record the hurt flash hands to C:E3D0" },
    { 0x42, 0x45, "the counters of the tile decompression (C:E446) of the boss setups (C:97F0, A9EE, BE05, C63D) and of the scene picture (C:E32E)" },
    { 0x48, 0x49, "the run counter of the same" },
    { 0x6A, 0x6F, "the decompression's output pointer, the tile source pointer and the last child's code pointer" },
    { 0x70, 0x78, "the colour copies' pointers, the scene map pointers and the last child's record" },
    // enemies (enemies.cpp, objects.cpp: the walker core)
    { 0x52, 0x53, "centre tolerance of the near-centre test (C1:6315, 6366)" },
    { 0x5E, 0x5F, "the random direction pick (C1:6466), the harmless-type scan (C1:5624)" },
    { 0x22, 0x23, "the list position of the enemy-on-cell scan (C1:558E)" },
    { 0x97, 0x99, "the pointer to the object the scan looks at (C1:558E)" },
    { 0x20, 0x21, "the slot count of the free-object search (C1:2EC4)" },
    { 0x7F, 0x81, "the slot pointer of the free-object search (C1:2EC4)" },
    { 0x85, 0x87, "the free object it found (C1:2EC4)" },
    { 0x40, 0x42, "the tile table pointer of a dropped carried object (C1:525E)" },
    { 0x58, 0x59, "the heading of a dropped carried object (C1:525E)" },
    { 0x7F, 0x81, "the jump vector of the type routine (C1:61E8)" },
    { 0x40, 0x45, "the cell and its centre of a chaser's step, detour and turns (C1:8843-8EA9); not the probed cell ($46, LastCellTested: real state, C1:64D6 reads it)" },
    { 0x40, 0x45, "the cell and its pixel centre of a walker's step (C1:77AD, 8074, 9BFB via C0:EE1C), the neighbour scan's cell (C1:6571), a look's step, cell and range (C1:8AF9): left by the native type routines unwritten" },
    { 0x68, 0x69, "the list position of the look for a bomb layer in the cell (C1:813D), set and read there only" },
    { 0xA6, 0xA8, "the pointer to the object that look is at (C1:813D), set and read there only" },
    { 0x50, 0x51, "the direction a look for the player noted (C1:8AF9, 9325-942A): only the routine that looked reads it" },
    // sprites (sprites.cpp)
    { 0x40, 0x4F, "a piece's offset, attributes, high bits and tile copy (C0:9DBB-A0B8)" },
    { 0x79, 0x7B, "the pointer to the piece drawn (C0:9D93)" },
    { 0x20, 0x23, "the position of the sort (C0:28A7), the counters of the slot share-out (C0:2869)" },
    { 0x40, 0x43, "the compare and swap words of the sort (C0:28A7)" },
    { 0x6A, 0x6B, "the object drawn (C1:0F10)" },
    { 0x9A, 0x9C, "the object put into the draw list (C1:0F10)" },
    // objects (object_motion.cpp, object_list.cpp)
    { 0x40, 0x43, "the headings along the two axes (C0:A8D3)" },
    { 0x48, 0x4F, "the position of the object (C0:A4F7, A515)" },
    { 0x40, 0x42, "a script's jump target (C0:2675), the animation number (C0:1DCB)" },
    { 0x48, 0x4F, "the flags and direction being changed (C0:22E2, 224A)" },
    { 0x73, 0x7F, "the pointers to the script, its lists and the command's code (C0:249D, 21B0, 21DC, C1:4E82)" },
    { 0x80, 0x81, "the rest of the last one" },
    { 0x76, 0x78, "the pointer to the animation's sets (C0:21DC); the callers keep a pointer in $73" },
    { 0x7C, 0x7E, "the pointer to its frames (C0:21B0)" },
    { 0x1E, 0x1F, "the slot count (C1:540F, C0:28F6)" },
    { 0x40, 0x43, "the headings along the two axes (C0:A8D3)" },
    { 0x6A, 0x6B, "the object looked at" },
    { 0x20, 0x21, "a byte after the stage's list (C0:1D91)" },
    { 0x70, 0x7F, "the record's address (C0:2153), the animation's pointers" },
    { 0xB2, 0xB6, "the position in the stage's list, the slot number (C0:2460)" },
    { 0x48, 0x4F, "positions, counters and cells of the enemy types that report nothing (C1:B347, BA6B)" },
    { 0x56, 0x57, "the cell the igniter looks for a bomb on (C1:BBD9)" },
    { 0x9D, 0x9F, "the magnet record pointer (C1:AC2E)" },
    { 0xA0, 0xA2, "the bomb pointer of the igniter's bomb search (C1:BBD9)" },
    { 0x5C0E, 0x5C11, "the cell and graphics index handed to C0:EE71 (C1:AF90)" },
    { 0x5C86, 0x5C88, "the bomb pointer kept across C0:EE71 (C1:AF90)" },
    { 0x3F8E, 0x3F91, "a row of fewer than four players: what lay behind the end of the list it was sorted in (C0:7C7C)" },
    { 0x3F9E, 0x3FA1, "the same of the other axis (C0:7D29)" },
    { 0x2A70, 0x2A79, "the four distances a bomb eater sorts (C1:B440, C0:28A7); every user of the list fills it first" },
    // blocks (blocks.cpp)
    { 0x1E, 0x1E, "the slot count of the record search (C0:DE63, DEA5)" },
    { 0x20, 0x23, "positions in the bomb and object lists (C0:D7F3, DD9B, C1:03D2)" },
    { 0x40, 0x51, "cells, centres, pictures, counters (C0:D52B-DE13, F428, C1:0761, 2200); not $52, which thrown bombs take along" },
    { 0x54, 0x5F, "cells, centres, pictures, counters (C0:D52B-DE13, F428, C1:0761, 2200)" },
    { 0x6A, 0x6B, "the record or bomb looked at" },
    { 0x6D, 0x6F, "the pointer to the pictures (C0:DA60, DCDA)" },
    { 0x70, 0x78, "the bomb's owner (C0:E651), the pointers of a spawned object (C0:2196)" },
    { 0x7C, 0x7E, "the frame pointer of its animation (C0:21B0)" },
    { 0x82, 0x87, "the bomb found (C0:DB61), the dust object (C1:0761)" },
    { 0x97, 0x99, "the object looked at (C0:D9F0, DD9B)" },
    { 0xAC, 0xAE, "the record kept over the bomb search (C1:03D2)" },
    { 0x2860, 0x28A1, "the list of the live records (C0:DE63, DEA5); made anew by each user" },
    { 0x5DE6, 0x5DE7, "a word C0:E076 zeroes and nothing reads" },
    { 0x5CD8, 0x5CDD, "the picture, time and tile due (C0:DA60)" },
    // the buttons for bombs (player.cpp, bombs.cpp)
    { 0x40, 0x43, "positions in the bomb and object lists, the owner compared (C0:2B25, 29FD)" },
    { 0x48, 0x49, "the owner whose bombs are listed (C0:2A7A)" },
    { 0x7C, 0x7E, "the bomb looked at (C0:2B25, 2AB5)" },
    { 0x97, 0x99, "the sliding bomb (C0:29FD)" },
    { 0x29E0, 0x2A6F, "the remote bombs and their serials (C0:2B25); only 2AB5 reads them" },
    { 0x5CAE, 0x5CB0, "the player kept while a bomb lands (C0:29C0)" },
    { 0x5CB2, 0x5CB3, "the list position kept (C0:29C0)" },
    { 0x4E, 0x4F, "cells left (C0:E318-E3E7)" },
    { 0x5E, 0x5F, "the cell cleared last" },
    { 0x70, 0x72, "the flame entry; the kick sets it anew at once" },
    // bombs on the move (moving_bomb.cpp)
    { 0x22, 0x23, "the position in the object list (C0:8C6F)" },
    { 0x40, 0x45, "headings, centres, path pointers, a list position (C0:8537-9354)" },
    { 0x48, 0x4F, "the position looked up (C1:2FC2-3076)" },
    { 0x54, 0x5F, "cells, the bomb's kind and position, list positions (C0:8537, 865F-87A8, C1:04A0, 0F81, 1F95)" },
    { 0x6D, 0x7F, "the object looked at (C0:86B4-87A8), the path pointers, the bomb" },
    { 0x85, 0x87, "the object in the way (C0:8537, 8D6A)" },
    { 0x8B, 0x8D, "the bomb kept while a player loses its own (C0:8537)" },
    { 0x97, 0x99, "the players left, the object on a belt (C0:8D6A, 8C6F)" },
    { 0xAF, 0xB1, "the object looked at (C1:04A0, 050E)" },
    { 0x5C04, 0x5C05, "whether a player was hit (C0:8D6A)" },
    { 0x5C0C, 0x5C0D, "the tile an item lands on (C0:93F6)" },
    { 0x5C0E, 0x5C11, "the cell and graphics index handed to C0:EE71" },
    { 0x5C86, 0x5C88, "the bomb kept across C0:EE71" },
    { 0x5E5E, 0x5E60, "a pointer kept (C1:0000)" },
    // what a player loses (player_items.cpp)
    { 0x20, 0x21, "slots left of the effect slot search (C0:2F1B)" },
    { 0x40, 0x43, "the path pointer (C0:2C59), the sound" },
    { 0x70, 0x84, "the spawned object's pointers, the code of a sort (C0:8F02), the player" },
    { 0x5BFE, 0x5C00, "the object pointer C0:2F1B keeps for C0:2F0A" },
    { 0x5C04, 0x5C05, "whether a player was hit (C0:8D6A)" },
    { 0x5C08, 0x5C0C, "the path pointer bytes of C0:2C59, copied on at once" },
    { 0x5C70, 0x5C7B, "things to lose, their count, the turn (C0:914A-9231)" },
    { 0x5C84, 0x5C85, "the picture of the thing lost (C0:8F02)" },
    // hud (hud.cpp)
    { 0x40, 0x41, "the remainder of the decimal split (C1:1CA3)" },
    { 0x60, 0x67, "the digits' map words the counters, the wins and the team wins are written from (C1:1A24, 1195D, 116D2)" },
    { 0x5DEC, 0x5DED, "whether the score has shown a digit yet (C1:1AAE), set again every time it draws" },
    { 0x5DF0, 0x5DF9, "the score's digits (C1:1BA3), only turned into the map words at $5DFA" },
    { 0x5E16, 0x5E1F, "the digits of the decimal split (C1:1CA3), read by the routine that split" },
    // a player's frame (player_update.cpp, player_walls.cpp); not $52 and $82, which bombs on the move read
    { 0x1E, 0x20, "bombs and slots left of the searches (C0:B1F8, 2F1B)" },
    { 0x40, 0x45, "headings, list positions, cell centres (C0:A8D3, AC8D, B155)" },
    { 0x48, 0x51, "the position looked up, the cell it kicks from (C0:A98E-BFE1)" },
    { 0x54, 0x5F, "the cell ahead, the bomb scan's position and list index (C0:AA13-AB8B, AC8D, B155)" },
    { 0x6D, 0x7E, "the object looked at, the spawned object's pointers (C0:AA13, 2196-21DC)" },
    { 0x7F, 0x81, "the jump into the direction table (C0:A98E)" },
    { 0x85, 0x8A, "the object in the way, the bomb kept while it is knocked down (C0:AC8D, B155)" },
    { 0x5BF4, 0x5BFB, "the point tested, the slide's flags (C0:A98E-BE75); C0:F50D sets its own" },
    { 0x5BFE, 0x5C03, "the tiles at the corners and ahead (C0:AED4-BE75)" },
    { 0x5C0C, 0x5C0F, "the direction it turns to (C0:AE25), the cell handed to C0:EE1C" },
    { 0x5C80, 0x5C81, "the sides that are shut (C0:B505-B62C)" },
    { 0x5CA8, 0x5CA9, "the direction of a push (C0:ACD4)" },
    { 0x5E2E, 0x5E2F, "the cell of the block it pushes (C0:AC4B)" },
    { 0x5CAA, 0x5CAD, "the pushed block's cell and graphics index (C0:9543, 958B)" },
    // a player thrown off its cell (player_pushed_off.cpp)
    { 0x40, 0x45, "the way it goes, the cell centre (C0:843E, 83C2, EE1C)" },
    { 0x48, 0x4F, "the position looked up (C0:BEA6)" },
    // a player on a spring (player_spring.cpp)
    { 0x40, 0x45, "the direction the pad says, the cell centre (C0:5F45, EE1C)" },
    { 0x48, 0x4F, "the position looked up (C0:BEA6)" },
    { 0x5A, 0x5F, "the search for the spring's record (C0:486F, 48F5)" },
    { 0x70, 0x75, "the shadow's record and object (C0:4C0C, 5B89)" },
    // the battle arenas (battle_arena.cpp, player_arena.cpp); $52 is real state (the last kick's step)
    { 0x40, 0x45, "the colours' offsets, the lever's picture, the cell centre (C0:3EBB, 40EF, EE1C)" },
    { 0x48, 0x51, "the picture put, the position looked up (C0:3778, 3E2B)" },
    { 0x58, 0x5F, "the search of the map, the mark put (C0:3778, 3E2B)" },
    { 0x70, 0x75, "the skull's record and object (C0:EE71)" },
    { 0x7F, 0x81, "the jump into the table (C0:36E6)" },
    { 0x88, 0x8A, "the list of pictures (C0:3896, 3AD0)" },
    { 0x94, 0x99, "the code looked for, the list made (C0:3761)" },
    { 0x5C0E, 0x5C11, "the cell and graphics index handed to C0:EE71" },
    { 0x5CE6, 0x5CEB, "the position in the lists, the cell and graphics index put (C0:38BC, 3AF6)" },
    // the players the game plays (computer_player.cpp)
    { 0x40, 0x45, "the player's number times 3, half cells compared, the cell centre (C0:1DCB, C67F, EE1C)" },
    { 0x4A, 0x51, "the position looked up, the cell looked at (C0:BEA6, C1:7CA9); not $52" },
    { 0x54, 0x5F, "the ways out compared, distances, the cell looked at (C0:CA11, C86D, D344)" },
    { 0x88, 0x8A, "the rival (C0:CE91)" },
    { 0x94, 0x99, "the route and the step (C0:D504, CD53)" },
    { 0x5DB8, 0x5DC7, "the ways out (C1:7CA9-7EB5)" },
    { 0x5DCE, 0x5DD5, "what lies each way (C0:D13D-D403)" },
    // players that push each other (crowd.cpp)
    { 0x40, 0x45, "the distance of two players, the members shared out (C0:7EAE, 7DD6)" },
    { 0x50, 0x51, "the position in the row, who presses against whom (C0:6B1B, 74F8); not $52, a kick's step" },
    { 0x54, 0x57, "who presses against whom (C0:6B1B)" },
    { 0x5C, 0x5F, "the two sides' pressure (C0:7A7F)" },
    { 0x6D, 0x75, "the members (C0:7DD6, 7111)" },
    { 0x7F, 0x8D, "the member looked at, the two of a pair (C0:6FE3, 6B1B)" },
    { 0x97, 0x99, "the member looked at (C0:6B94)" },
    { 0x22, 0x23, "the position in the object list (C0:5182)" },
    { 0x40, 0x45, "directions, pictures, cell centres (C0:4337-68B6)" },
    { 0x48, 0x51, "the position looked up, the teleport's number (C0:4D33, 5264)" },
    { 0x5A, 0x5F, "the pixels it is pushed back, the cell looked for (C0:5182, 5264)" },
    { 0x70, 0x75, "the shadow's record and object (C0:4C0C, 5B89)" },
    { 0x7F, 0x81, "the jump into the tables (C0:4337, 5741)" },
    { 0x85, 0x87, "the player while its bomb flies off (C0:4599)" },
    { 0x97, 0x99, "the object looked at (C0:5182)" },
    { 0xAF, 0xB1, "the object looked at (C1:0456)" },
    { 0x5C0E, 0x5C0F, "the cell handed to C0:EE1C (C0:4D98, 456D)" },
    // the player's part of a stage frame (stage_frame.cpp, stage_world.cpp, player_floor.cpp)
    { 0x40, 0x45, "the cell looked for, the colours' offsets, cell centres (C1:40B9, 42A5, 4CAB)" },
    { 0x48, 0x4F, "the player's neighbours, the position looked up (C1:4CAB, C0:BEA6)" },
    { 0x54, 0x5F, "the cells ahead of the player, the traps left (C0:642B, C1:4CAB)" },
    { 0x7F, 0x81, "the jump into the tables (C1:4031, 4281)" },
    // field items (field_items.cpp)
    { 0x20, 0x21, "slots left of the search (C1:2EF9)" },
    { 0x40, 0x45, "the list's fill, the cell looked at, the cell centre (C0:9712, EE1C)" },
    { 0x48, 0x51, "the position looked up, the number put (C0:A515, 963E)" },
    { 0x7F, 0x81, "the slot looked at (C1:2EF9)" },
    { 0x85, 0x87, "the slot taken (C1:2EF9)" },
    { 0x5E42, 0x5E43, "the cell; nothing reads it (C0:963E)" },
    // menu widgets (menu.cpp)
    { 0x40, 0x45, "the tile word, the loop counters and the VRAM word of the menu drawers (CC:661F, 7A64-7BC3); every caller sets $44 before a block" },
    { 0x6A, 0x6C, "the pointer into the rows' pictures and the tile bytes, left advanced (CC:661F, 69C1, 7A9E, 7BC3)" },
    { 0x6D, 0x72, "the tile table of the block lists and the list's own pointer, left advanced (CC:7A64, 7B8B)" },
    { 0x40, 0x43, "the VRAM word, the row and column counters of the scenes' graphics loaders (CC:7C4B, 613A)" },
    { 0x6D, 0x6F, "the bank pointer of the VRAM bank loader, left advanced (CC:7C4B)" },
    { 0x6D, 0x6F, "the pointer into the table of the winner's pad (CC:75EB)" },
    // sound (sound.cpp)
    { 0x1C82, 0x1C89, "the last command of each kind, and what the sound chip had to answer" },
    // the state (GameState)
    { 0x5C32, 0x5C39, "the player's speed before the frame, kept beside its place" },
    { 0x5CEC, 0x5CED, "the cell of the note that was looked at last" },
    // the picture (screen.cpp)
    { 0x3730, 0x38F0, "the edges of the frame, as the picture chip took them line by line" },
    { 0x38, 0x38, "that they are shown" },
    { 0x10, 0x11, "the screen mode's number" },
};

// What is in GameState now (state.hpp) or only passes through while a stage is set up.
struct { uint32_t first, last; } constexpr kMoved[] = {
    { 0x0001C, 0x00021 }, { 0x027A0, 0x0295F }, { 0x029B2, 0x02A1F },   // (list places, unused lists)
    // the bosses, the computers' plans, the crowd's order, the hunters' ways, the digits of the panel, the scenes
    { 0x00002, 0x000BB }, { 0x00500, 0x01C79 }, { 0x01C7C, 0x01FFF }, { 0x03F88, 0x03FA7 }, { 0x05DA0, 0x05DC6 },
    { 0x05DFA, 0x05E03 }, { 0x05E0A, 0x05E0F }, { 0x14003, 0x1402F },
    { 0x05DAE, 0x05DAF },            // (that a flame stopped, which nothing read)
    { 0x000F8, 0x000F8 },            // (the bombs a boss dropped, once more)
    { 0x0102A, 0x0102C },            // (what called the boss)
    { 0x00001, 0x00003 }, { 0x000BB, 0x000BB }, { 0x01840, 0x01C61 }, { 0x01C8A, 0x01C8C },
    { 0x02000, 0x0261F }, { 0x02A70, 0x02FEF }, { 0x03FA8, 0x04027 }, { 0x04828, 0x05827 },
    { 0x05E6E, 0x05ECD }, { 0x05EEE, 0x05EF8 }, { 0x07800, 0x07BFF },
    { 0x02FF0, 0x032EF }, { 0x03B48, 0x03F87 }, { 0x05828, 0x05BF1 },
    { 0x10000, 0x1143F }, { 0x12000, 0x14002 }, { 0x16000, 0x1FFFF },
};

const std::bitset<0x20000> &unused() {
    static const auto all = [] {
        std::bitset<0x20000> bits;
        for (const Range &r : kRanges) for (uint32_t at = r.first; at <= r.last; at++) bits.set(at);
        for (const auto &r : kMoved) for (uint32_t at = r.first; at <= r.last; at++) bits.set(at);
        // (of an object: the piece of its picture that was drawn last)
        for (uint32_t object = 0x8000; object < 0x10000; object += 0x100)
            for (uint32_t field : {0x0A, 0x0B, 0x7C, 0x7D, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87}) bits.set(object + field);
        return bits;
    }();
    return all;
}

}  // namespace

bool dead_scratch(uint32_t offset) { return offset < unused().size() && unused()[offset]; }

// SBM2_DUMP=<frame>:<file>: the memory of that frame, to compare two builds by.
void dump_memory(const uint8_t *memory) {
    static const char *const wanted = std::getenv("SBM2_DUMP");
    static long frame = 0;
    if (!wanted || ++frame != std::atol(wanted)) return;
    std::ofstream(std::strchr(wanted, ':') + 1, std::ios::binary).write(reinterpret_cast<const char *>(memory), 0x20000);
}

void dead_scratch_poison(uint8_t *memory) {
    if (std::getenv("SBM2_DUMP_HERE")) dump_memory(memory);
    static const char *const wanted = std::getenv("SBM2_POISON");
    if (!wanted || *wanted != '1') return;
    for (const Range &r : kRanges) for (uint32_t at = r.first; at <= r.last; at++) memory[at] = 0xA5;
}
