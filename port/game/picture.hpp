// The picture the game sets up (video/picture.hpp): one at a time, chosen by game::use.
#pragma once
#include "video/picture.hpp"

namespace core {

extern video::Picture *g_picture;
inline video::Picture &picture() { return *g_picture; }

}  // namespace core
