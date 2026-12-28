// A value of a table as the text of one cell of a CSV file, and back. A letter says what kind of value it is:
//   B, X a byte (decimal, hexadecimal), b a signed one; W, H, w words likewise
//   N a reference to something in the same group of files, in 16 bits; P one to anything, or a number, in 24 bits
//   D whole and 256ths as a decimal; V a speed in 256ths, signed, likewise; Q 65536ths; M whole and 65536ths
//   A a direction of the pad, F one something faces or flies in; c a cell of the stage; O a distance with 4096 added
//   K a thing a player has, by name (k: in 16 bits); t one it can lose; I an item, or the end of a list; d a disease
//   E a kind of enemy, by name; G a stage; L a number or the end of a list; C twice the number
//   T the ticks of a wait; j how long a button is held or not
//   R a row of the palette and S a tile of the scene's, both kept as the original's places for them
#pragma once
#include <cstdint>
#include <string>

namespace assets {

uint32_t cell_bytes(char value);
bool refers(char value);                                    // its text may be the label of a row
std::string show_cell(char value, uint32_t v);
bool parse_cell(char value, const std::string &text, uint32_t &out);     // false: that can't be there

}  // namespace assets
