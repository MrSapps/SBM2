// The ending is a chain of screens (screens.hpp): the story's last picture, a wheel that turns and zooms in, the
// credits typed on a plane that zooms, with a shower of sprites over them, the photo and the epilogue.
#pragma once
#include <cstdint>

#include "scene_record.hpp"
#include "data.hpp"

namespace ending {

// The shower of sprites over the credits.
void start_cast(scene::Task t);

// The tiles of the wheel and of the credits.
constexpr data::Ref kTiles = data::Name::BannerTiles;
// What lies beyond the edges of the plane (scene_plane::set_settings).
constexpr uint16_t kPlaneSettings = 0xC0;

}  // namespace ending
