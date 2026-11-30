#pragma once
#include "math/Vec3.hpp"
#include "math/Constants.hpp"
#include <cmath>

// Returns true when the ship is inside the main asteroid belt's annular zone.
// Bounds (2.0–3.5 AU radial) encompass the main belt (2.2–3.2 AU) with margin
// for the outer Cybele/Hilda groups and a soft inner boundary.
// Only the ecliptic-plane radial distance is checked; inclination is ignored
// to give a clean torus-shaped zone the player crosses naturally.
inline bool inBeltZone(Vec3 solar_pos) {
    double x_AU = solar_pos.x / Constants::AU;
    double y_AU = solar_pos.y / Constants::AU;
    double r_AU = std::sqrt(x_AU*x_AU + y_AU*y_AU);
    return r_AU >= 2.0 && r_AU <= 3.5;
}
