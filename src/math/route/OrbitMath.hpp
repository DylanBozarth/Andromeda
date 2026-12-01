#pragma once
#include "math/Vec3.hpp"

// Two-body orbital mechanics primitives used by the route planner and the
// autopilot.  Everything here is pure math: positions/velocities are relative
// to the attracting body, mu is its gravitational parameter (m³/s²).
namespace OrbitMath {

    // Stumpff functions C(z), S(z) for the universal-variable formulation.
    double stumpffC(double z);
    double stumpffS(double z);

    // Lambert's problem: find the conic that carries a body from r1 to r2 in
    // exactly `tof` seconds.  The zero-revolution solution whose angular
    // momentum points along `ref_normal` (prograde w.r.t. that normal) is
    // returned.  Returns false when there is no usable solution (degenerate
    // 180° geometry, non-convergence, non-positive tof).
    bool solveLambert(const Vec3& r1, const Vec3& r2, double tof, double mu,
                      const Vec3& ref_normal, Vec3& v1, Vec3& v2);

    // Propagate a two-body state forward (or backward) by dt seconds using the
    // universal Kepler equation.  Works for elliptic and hyperbolic orbits.
    void propagateKepler(const Vec3& r0, const Vec3& v0, double dt, double mu,
                         Vec3& r, Vec3& v);

    // Laplace sphere-of-influence radius of a body of `mu` orbiting a parent
    // of `mu_parent` at semi-major axis `a`.
    double soiRadius(double a, double mu, double mu_parent);

    // Hohmann transfer time between two circular radii.
    double hohmannTime(double r1, double r2, double mu);

    // Oberth-assisted burn from a parking state to a hyperbolic excess speed.
    //   r       : distance from the body at the burn
    //   v_now   : current speed relative to the body
    //   v_inf   : required hyperbolic excess speed
    double escapeDv(double r, double v_now, double v_inf, double mu);

    // Capture from a hyperbolic approach (excess speed v_inf) into a circular
    // orbit of radius r_orb, burning at periapsis.
    double captureDv(double v_inf, double r_orb, double mu);

    // Powered gravity assist estimate.  Given incoming and outgoing hyperbolic
    // excess vectors (relative to the flyby body) and the minimum safe
    // periapsis radius, returns the impulsive Δv needed at periapsis and the
    // periapsis radius actually used.
    double flybyDv(const Vec3& vinf_in, const Vec3& vinf_out, double mu,
                   double rp_min, double& rp_used);

    // Geometry of a hyperbolic approach.  Given the incoming asymptote
    // direction (unit), the desired orbit normal (unit, perpendicular to it),
    // the periapsis radius and v_inf, returns the periapsis position (relative
    // to the body) and the velocity at periapsis.
    void approachPeriapsis(const Vec3& s_hat, const Vec3& n_hat, double rp,
                           double v_inf, double mu, Vec3& r_p, Vec3& v_p);

    // Continuous-thrust transfer, "burn – coast – flip – burn".
    // Over the next T seconds the ship must fix a position error D and a
    // velocity error W relative to where plain coasting would leave it.  It
    // does so with one full-thrust burn at the start (Δv vector A, lasting t1)
    // and one at the end (Δv vector B, lasting t2), coasting in between.
    // Burn lengths follow the rocket equation (mass m0, thrust F, exhaust
    // velocity ve), so the second burn is shorter for the same Δv.
    // Gravity during the burns themselves is ignored here — callers re-solve
    // often from the true state.  Returns false if no such profile fits in T.
    // `decel_frac` < 1 plans the final burn at reduced thrust, leaving the
    // guidance headroom to correct errors while braking.
    bool solveBurnCoastBurn(const Vec3& D, const Vec3& W, double T,
                            double m0, double F, double ve,
                            Vec3& A, Vec3& B, double& t1, double& t2,
                            double decel_frac = 1.0);

    // Unit vector perpendicular to `v`, as close as possible to `pref`.
    Vec3 perpendicularTowards(const Vec3& v, const Vec3& pref);

} // namespace OrbitMath
