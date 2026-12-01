#include "NBody.hpp"
#include "Ephemeris.hpp"
#include <algorithm>
#include <cmath>

namespace NBody {

std::vector<Body> makeSet(const std::vector<int>& exclude) {
    const auto& eph = Ephemeris::instance();
    std::vector<Body> s;
    for (int idx : eph.gravitySet()) {
        if (std::find(exclude.begin(), exclude.end(), idx) != exclude.end()) continue;
        s.push_back({ idx, eph.body(idx).GM, eph.body(idx).radius, {}, {} });
    }
    return s;
}

void evaluate(double t, std::vector<Body>& set) {
    const auto& eph = Ephemeris::instance();
    for (auto& b : set) {
        StateVector sv = eph.state(b.idx, t);
        b.pos = sv.position;
        b.vel = sv.velocity;
    }
}

Vec3 accel(const Vec3& p, const std::vector<Body>& set) {
    Vec3 a;
    for (const auto& b : set) {
        Vec3   dr = b.pos - p;
        double d2 = dr.lengthSquared();
        double d  = std::sqrt(d2);
        if (d < b.radius) continue;          // same convention as Spacecraft::computeGravity
        a += dr * (b.GM / (d2 * d));
    }
    return a;
}

double stepSize(const Vec3& pos, const Vec3& vel, const std::vector<Body>& set,
                double eta, double dt_min, double dt_max)
{
    double tau = 1e30;
    for (const auto& b : set) {
        Vec3   dr = pos - b.pos;
        double r  = dr.length();
        double vr = (vel - b.vel).length();
        tau = std::min(tau, std::sqrt(r * r * r / b.GM));
        if (vr > 0.0) tau = std::min(tau, 4.0 * r / vr);
    }
    return std::clamp(eta * tau, dt_min, dt_max);
}

void rk4Step(Vec3& pos, Vec3& vel, double t, double dt,
             const std::vector<Body>& s0, std::vector<Body>& sm, std::vector<Body>& s1)
{
    evaluate(t + 0.5 * dt, sm);
    evaluate(t + dt, s1);
    Vec3 k1v = accel(pos, s0),                         k1p = vel;
    Vec3 k2v = accel(pos + k1p * (0.5 * dt), sm),      k2p = vel + k1v * (0.5 * dt);
    Vec3 k3v = accel(pos + k2p * (0.5 * dt), sm),      k3p = vel + k2v * (0.5 * dt);
    Vec3 k4v = accel(pos + k3p * dt, s1),              k4p = vel + k3v * dt;
    pos += (k1p + k2p * 2.0 + k3p * 2.0 + k4p) * (dt / 6.0);
    vel += (k1v + k2v * 2.0 + k3v * 2.0 + k4v) * (dt / 6.0);
}

int insideBody(const Vec3& p, const std::vector<Body>& set) {
    for (size_t i = 0; i < set.size(); ++i)
        if ((p - set[i].pos).lengthSquared() < set[i].radius * set[i].radius) return (int)i;
    return -1;
}

bool propagate(Vec3& pos, Vec3& vel, double t0, double t1, const std::vector<int>& exclude) {
    std::vector<Body> s0 = makeSet(exclude), sm = s0, s1 = s0;
    double t = t0;
    for (long n = 0; t < t1 && n < 2'000'000; ++n) {
        evaluate(t, s0);
        if (insideBody(pos, s0) >= 0) return false;
        // Predictions may stride up to 5 days in open space (the step still
        // shrinks automatically near any body); the live ship and the drawn
        // route use half-day steps for a smooth path.
        double dt = std::min(stepSize(pos, vel, s0, 0.02, 0.5, 5.0 * 86400.0), t1 - t);
        rk4Step(pos, vel, t, dt, s0, sm, s1);
        t += dt;
    }
    return true;
}

} // namespace NBody
