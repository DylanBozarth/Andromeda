#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

// Follow camera for the standard (ship) view with free-look decoupling.
//
// Normal mode: camera orbits the ship at (target ± distance*lookDir).
// Free-look mode (activated on mouse drag): camera stays at its current
// world position while the ship moves, giving the player a fixed vantage
// point to rotate around. After DECOUPLE_DECAY_S seconds of no input, the
// camera snaps back to follow the ship from its current angle.
//
// The solar system simulation is entirely unaware of this camera — it is a
// pure observer that reads no simulation state and writes none.
class StandardCamera {
public:
    glm::vec3 target     = {0.f, 0.f, 0.f};
    float     distance   = 0.01f;
    float     fov        = 70.f;
    float     near_plane = 0.001f;
    float     far_plane  = 500.f;
    float     max_distance = 32.f;
    float     azimuth    = 45.f;   // degrees, unrestricted
    float     elevation  = 25.f;   // degrees, clamped to ±85

    // Free-look decoupling state.
    static constexpr float DECOUPLE_DECAY_S = 2.5f;  // seconds after last input before re-attach
    bool     decoupled       = false;   // camera not following ship
    glm::vec3 decoupled_pos  = {0.f, 0.f, 0.f};     // fixed scene-local position while decoupled
    double   last_interact_t = 0.0;     // glfwGetTime() of last drag start/end

    // Return true if currently decoupled (free-look active).
    bool isDecoupled(double now) const {
        if (!decoupled) return false;
        return (now - last_interact_t) < DECOUPLE_DECAY_S;
    }

    // Snapshot current follow-mode position and enter decoupled state.
    void decouple() {
        decoupled       = true;
        decoupled_pos   = target - distance * lookDir();
    }

    // Re-attach to the ship, deriving distance/angles from decoupled_pos.
    void reattach() {
        glm::vec3 offset = target - decoupled_pos;
        float dist = glm::length(offset);
        if (dist > 1.0e-9f) {
            distance  = std::clamp(dist, 1.0e-9f, max_distance);
            elevation = std::asin(std::clamp(offset.y / distance, -1.0f, 1.0f)) * 57.295779513f;
            azimuth   = std::atan2(offset.z, offset.x) * 57.295779513f;
        }
        decoupled = false;
    }

    // Called from SpaceRenderer when drag ends, to update the timer.
    void setLastInteract(double t) { last_interact_t = t; }

    // Reset decoupled state (e.g. on view switch or teleport).
    void resetDecouple() { decoupled = false; }

    glm::vec3 lookDir() const {
        float el = glm::radians(elevation);
        float az = glm::radians(azimuth);
        return { std::cos(el)*std::cos(az),
                 std::sin(el),
                 std::cos(el)*std::sin(az) };
    }

    // Camera position: decoupled → fixed; otherwise → behind ship.
    glm::vec3 position(double now = 0.0) const {
        if (isDecoupled(now)) return decoupled_pos;
        return target - distance * lookDir();
    }

    // View matrix: decoupled → lookAt from fixed pos to target;
    // otherwise → standard follow behind ship looking forward.
    glm::mat4 viewMatrix(double now = 0.0) const {
        if (isDecoupled(now)) {
            return glm::lookAt(decoupled_pos, target, glm::vec3(0.f, 1.f, 0.f));
        }
        glm::vec3 dir = lookDir();
        return glm::lookAt(target - distance * dir,
                           target + dir,
                           glm::vec3(0.f, 1.f, 0.f));
    }

    glm::mat4 projMatrix(float aspect) const {
        return glm::perspective(glm::radians(fov), aspect, near_plane, far_plane);
    }

    void handleMouse(float dx, float dy) {
        azimuth   += dx * 0.3f;
        elevation -= dy * 0.3f;
        elevation  = std::clamp(elevation, -85.f, 85.f);
    }

    void handleScroll(float delta) {
        distance *= std::pow(0.95f, delta);
        distance  = std::clamp(distance, 1.0e-9f, max_distance);
    }
};
