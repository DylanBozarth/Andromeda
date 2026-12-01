#pragma once
#include "math/Vec3.hpp"
#include "RouteTypes.hpp"
#include <vector>

class RouteExecutor;

// Full kinematic + propulsion state of the ship.
struct ShipState {
    Vec3   pos;              // solar frame, m
    Vec3   vel;              // m/s
    Vec3   att{1, 0, 0};     // unit vector the engine thrusts along
    double mass = 0.0;       // kg, dry + propellant
};

// Moves the player ship through game time.
//
// One frame can span a lot of sim time (and more after a hitch), so the ship
// is advanced in two regimes:
//   • In flight (autopilot cruising or burning, or coasting on anything that
//     isn't a closed orbit): variable-step RK4 under the gravity of the Sun,
//     planets and major moons, plus engine thrust.  The autopilot is
//     consulted before every step and returns a thrust command.
//   • Parked (a closed orbit well inside one body's sphere of influence, and
//     the autopilot not flying): the exact two-body solution about that
//     body — "on rails".  Third-body tugs on a parking orbit are ignored.
//
// Propulsion is physical: the ship slews its attitude at the drive's turn
// rate (no thrust until it points within ~2° of the command), thrust is
// F along the attitude, and propellant drains at F / v_exhaust, so the
// ship gets lighter and accelerates harder as a burn goes on.
//
// Integration always stops at the autopilot's next event time, so burns and
// course corrections start exactly when scheduled.
namespace ShipDynamics {

    // Advance from t0 toward t1.  `ap` may be null (pure coasting).
    // `impact_body` (optional) receives the Ephemeris index of a body the
    // ship ended up inside (-1 if none); integration stops there.
    // `samples` (optional) receives a point per step, for drawing/analysis.
    // Returns the sim time reached: less than t1 only if the step budget ran
    // out or an impact stopped it.
    double advance(ShipState& s, double t0, double t1, RouteExecutor* ap,
                   const DriveSpec& drive,
                   int* impact_body = nullptr,
                   std::vector<TrajSample>* samples = nullptr,
                   int max_steps = 20000);

} // namespace ShipDynamics
