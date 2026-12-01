#pragma once
#include "math/Vec3.hpp"
#include <vector>

// Point-mass N-body propagation of a massless spacecraft through the solar
// system (Sun, planets, major moons — Ephemeris::gravitySet()).  Variable-step
// RK4 with the step tied to the local dynamical time of the nearest body, so
// cruise steps are hours and periapsis passes are seconds.
//
// Shared by the autopilot (to predict where a course correction really
// lands) and the headless route simulator, so both see identical physics.
namespace NBody {

    struct Body {
        int    idx;
        double GM;
        double radius;
        Vec3   pos;
        Vec3   vel;
    };

    // Gravity set, optionally without some bodies (by Ephemeris index).
    std::vector<Body> makeSet(const std::vector<int>& exclude = {});

    // Fill positions/velocities at time t.
    void evaluate(double t, std::vector<Body>& set);

    Vec3 accel(const Vec3& p, const std::vector<Body>& set);

    // Suggested step (s) from bodies already evaluated at the current time.
    double stepSize(const Vec3& pos, const Vec3& vel, const std::vector<Body>& set,
                    double eta = 0.02, double dt_min = 0.5, double dt_max = 43200.0);

    // One RK4 step from t to t+dt.  `s0` must already be evaluated at t;
    // `sm`, `s1` are scratch sets (same layout) evaluated inside.
    void rk4Step(Vec3& pos, Vec3& vel, double t, double dt,
                 const std::vector<Body>& s0, std::vector<Body>& sm, std::vector<Body>& s1);

    // Index into `set` of a body the point is inside, or -1.
    int insideBody(const Vec3& p, const std::vector<Body>& set);

    // Propagate pos/vel from t0 to t1 (t1 > t0).  Returns false on impact.
    bool propagate(Vec3& pos, Vec3& vel, double t0, double t1,
                   const std::vector<int>& exclude = {});

} // namespace NBody
