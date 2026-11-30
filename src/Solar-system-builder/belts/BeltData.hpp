#pragma once
#include "Solar-system-builder/data/AsteroidData.hpp"
#include <glm/glm.hpp>
#include <cmath>

// Procedural spectral color for any asteroid by index.
// Loosely cycles through C-type (dark grey-brown), S-type (tan-brown), and
// M-type (metallic grey) families so the belt looks heterogeneous.
inline glm::vec3 asteroidColor(std::size_t index) {
    switch (index % 9) {
        case 0: return {0.70f, 0.67f, 0.62f};  // C-type, dark grey-brown
        case 1: return {0.80f, 0.74f, 0.60f};  // S-type, tan
        case 2: return {0.68f, 0.65f, 0.60f};  // C-type, dull brown
        case 3: return {0.86f, 0.80f, 0.60f};  // S-type (bright, Vesta-like)
        case 4: return {0.72f, 0.72f, 0.72f};  // M-type, metallic grey
        case 5: return {0.75f, 0.70f, 0.62f};  // S-type, medium tan
        case 6: return {0.65f, 0.63f, 0.60f};  // C-type, very dark
        case 7: return {0.78f, 0.72f, 0.58f};  // S-type, warm brown
        default: return {0.60f, 0.65f, 0.72f}; // X/B-type, bluish grey
    }
}

// Visual radius for navigation view: Ceres (the largest) → 0.12 scene units,
// smaller asteroids proportionally, minimum 0.03 so tiny ones stay clickable.
inline float asteroidNavRadius(double radius_m) {
    return std::max(0.03f, std::min(0.12f, (float)(radius_m / 4.73e5) * 0.12f));
}
