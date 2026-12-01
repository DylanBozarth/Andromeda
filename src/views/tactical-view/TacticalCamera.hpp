#pragma once
#include "math/Vec3.hpp"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

// Orbit camera for the tactical view, true scale.
//
// Everything is drawn relative to `focus` in double precision and divided by
// `range` before going to float, so the view is equally sharp at 1 km and at
// 50 AU (a float scene in metres or AU would jitter at one end or the other).
//
// Sim frame: X/Y ecliptic plane, Z ecliptic north.
// Scene frame: x = X, y = Z (up), z = Y — same convention as the other views.
class TacticalCamera {
public:
    Vec3   focus;                 // solar frame, m
    double range     = 1.0e8;     // camera distance from focus, m
    float  azimuth   = -90.f;     // degrees
    float  elevation = 55.f;      // degrees, clamped to ±89
    float  fov       = 45.f;      // degrees

    static constexpr double MIN_RANGE = 1.0e3;
    static constexpr double MAX_RANGE = 1.0e13;   // ≈ 67 AU

    static glm::vec3 toScene(const Vec3& v) { return { (float)v.x, (float)v.z, (float)v.y }; }
    static Vec3 fromScene(const glm::vec3& s) { return { s.x, s.z, s.y }; }

    glm::vec3 lookDir() const {
        float el = glm::radians(elevation), az = glm::radians(azimuth);
        return { std::cos(el) * std::cos(az), std::sin(el), std::cos(el) * std::sin(az) };
    }

    // Camera position in the solar frame (m).
    Vec3 position() const { return focus + fromScene(lookDir()) * range; }

    // View-projection in "range units" (scene point = (p − focus) / range).
    glm::mat4 viewProj(float aspect) const {
        glm::mat4 view = glm::lookAt(lookDir(), glm::vec3(0.f), glm::vec3(0.f, 1.f, 0.f));
        glm::mat4 proj = glm::perspective(glm::radians(fov), aspect, 1.0e-5f, 1.0e5f);
        return proj * view;
    }

    glm::vec3 sceneOf(const Vec3& p) const { return toScene((p - focus) / range); }

    void handleMouse(float dx, float dy) {
        azimuth   += dx * 0.3f;
        elevation  = std::clamp(elevation + dy * 0.3f, -89.f, 89.f);
    }

    void handleScroll(float delta) {
        range = std::clamp(range * std::pow(0.88, (double)delta), MIN_RANGE, MAX_RANGE);
    }
};
