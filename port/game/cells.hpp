// The field's cells: what is on a cell, what lies under it, whether a blast reaches it; and the picture with a number,
// now and as it was when the stage began.
#pragma once
#include "state.hpp"

namespace cells {
inline CellMaps &maps() { return g_state->field.maps; }
inline uint16_t &tile(uint16_t cell) { return maps().at(maps().tiles, cell); }
inline uint16_t &under(uint16_t cell) { return maps().at(maps().tiles + CellMaps::kCells, cell); }
inline uint16_t &blast(uint16_t cell) { return maps().at(maps().blasts, cell); }
inline uint16_t &picture(uint16_t number) { return maps().at(maps().pictures, number); }
inline uint16_t &first_picture(uint16_t number) { return maps().at(maps().pictures + CellMaps::kCells, number); }
}  // namespace cells
