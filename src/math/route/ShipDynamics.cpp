#include "ShipDynamics.hpp"
#include "RouteExecutor.hpp"
#include "Ephemeris.hpp"
#include "NBody.hpp"
#include "OrbitMath.hpp"
#include "math/Constants.hpp"
#include <algorithm>
#include <cmath>

namespace ShipDynamics {

namespace {

constexpr double POINTING_TOL = 2.0 * Constants::DEG2RAD;   // engine fires once aligned this well

// A closed orbit that stays clear of the surface and well inside the body's
// sphere of influence can safely be propagated analytically.
bool onRails(const Vec3& r, const Vec3& v, int body) {
    const auto& eph = Ephemeris::instance();
    const auto& b   = eph.body(body);
    double mu = b.GM, rn = r.length();
    if (mu <= 0.0 || rn <= 0.0) return false;
    double energy = 0.5 * v.lengthSquared() - mu / rn;
    if (energy >= 0.0) return false;
    double a = -mu / (2.0 * energy);
    double h = r.cross(v).length();
    double e = std::sqrt(std::max(0.0, 1.0 - h * h / (mu * a)));
    if (a * (1.0 - e) <= b.radius) return false;                              // grazes the surface
    if (body != Ephemeris::SUN && a * (1.0 + e) > 0.8 * b.soi) return false;  // could leave the SOI
    return true;
}

// Rotate unit vector `from` toward `to` by at most `max_angle` radians.
Vec3 slew(const Vec3& from, const Vec3& to, double max_angle) {
    double c = std::clamp(from.dot(to), -1.0, 1.0);
    double ang = std::acos(c);
    if (ang <= max_angle) return to;
    Vec3 axis = from.cross(to);
    if (axis.length() < 1e-9) axis = OrbitMath::perpendicularTowards(from, Vec3{0, 0, 1});  // 180° flip
    else axis = axis.normalized();
    // Rodrigues rotation of `from` about `axis` by max_angle.
    Vec3 r = from * std::cos(max_angle) + axis.cross(from) * std::sin(max_angle)
           + axis * (axis.dot(from) * (1.0 - std::cos(max_angle)));
    return r.normalized();
}

} // namespace

double advance(ShipState& s, double t0, double t1, RouteExecutor* ap, const DriveSpec& drive,
               int* impact_body, std::vector<TrajSample>* samples, int max_steps)
{
    const auto& eph = Ephemeris::instance();
    std::vector<NBody::Body> g0 = NBody::makeSet(), gm = g0, g1 = g0;
    if (impact_body) *impact_body = -1;
    if (s.att.lengthSquared() < 0.5) s.att = Vec3{1, 0, 0};

    double t = t0;
    for (int step = 0; t < t1 && step < max_steps; ++step) {
        ThrustCmd cmd;
        bool ap_on = ap && ap->active();
        if (ap_on) {
            cmd = ap->update(t, s.pos, s.vel, s.mass);
            if (!ap->active()) return t;   // arrived / failed: let the caller see it at this exact time
        }

        double t_end = t1;
        if (ap && ap->active()) {
            double ev = ap->nextEventTime(t);
            if (ev > t) t_end = std::min(t_end, ev);
        }
        bool flying = ap && ap->phase() == RouteExecutor::Phase::Cruise;
        bool wants_engine = cmd.dir.lengthSquared() > 0.5;

        // ── Parked: ride the orbit analytically ──────────────────────────────
        if (!flying && !wants_engine) {
            int D = eph.dominantChain(s.pos, t).back();
            StateVector ds = eph.state(D, t);
            Vec3 r = s.pos - ds.position, v = s.vel - ds.velocity;
            if (onRails(r, v, D)) {
                double mu = eph.body(D).GM;
                if (samples) {   // a few points so a parked orbit still draws
                    for (int k = 1; k < 24; ++k) {
                        double tk = t + (t_end - t) * k / 24.0;
                        Vec3 rk, vk;
                        OrbitMath::propagateKepler(r, v, tk - t, mu, rk, vk);
                        StateVector dk = eph.state(D, tk);
                        samples->push_back({ tk, dk.position + rk, dk.velocity + vk, 0.f });
                    }
                }
                Vec3 r2, v2;
                OrbitMath::propagateKepler(r, v, t_end - t, mu, r2, v2);
                StateVector ds2 = eph.state(D, t_end);
                s.pos = ds2.position + r2;
                s.vel = ds2.velocity + v2;
                t = t_end;
                if (samples) samples->push_back({ t, s.pos, s.vel, 0.f });
                continue;
            }
        }

        // ── Flight: gravity + engine ─────────────────────────────────────────
        NBody::evaluate(t, g0);
        if (impact_body) {
            int hit = NBody::insideBody(s.pos, g0);
            if (hit >= 0) { *impact_body = g0[(size_t)hit].idx; return t; }
        }
        double dt = std::min(NBody::stepSize(s.pos, s.vel, g0), t_end - t);

        // Attitude: turn toward the command first; the engine stays off
        // until the ship is pointed (a real flip takes time).
        double throttle = 0.0;
        if (wants_engine) {
            Vec3   want = cmd.dir.normalized();
            double ang  = std::acos(std::clamp(s.att.dot(want), -1.0, 1.0));
            if (ang > POINTING_TOL && drive.turn_rate > 0.0) {
                dt = std::min(dt, ang / drive.turn_rate);
                s.att = slew(s.att, want, drive.turn_rate * dt);
            } else {
                s.att = want;
                throttle = std::clamp(cmd.throttle, 0.0, 1.0);
            }
        }

        double prop = s.mass - drive.dry_mass;
        double F    = drive.thrust * throttle;
        if (F > 0.0 && (prop <= 0.0 || drive.exhaust_vel <= 0.0)) F = 0.0;
        if (F > 0.0) {
            double mdot = F / drive.exhaust_vel;
            // Don't overshoot the commanded Δv or run the tank dry mid-step.
            double t_dv = (cmd.dv_limit > 0.0)
                        ? s.mass * (1.0 - std::exp(-cmd.dv_limit / drive.exhaust_vel)) / mdot
                        : dt;
            dt = std::min({ dt, t_dv, prop / mdot });
            dt = std::max(dt, 1e-3);
        }
        dt = std::max(dt, 1e-3);

        // RK4 on position/velocity with thrust F along att and mass m(τ) = m0 − ṁτ.
        double mdot = F > 0.0 ? F / drive.exhaust_vel : 0.0;
        double m0   = s.mass;
        auto thrustAcc = [&](double tau) {
            return F > 0.0 ? s.att * (F / (m0 - mdot * tau)) : Vec3{};
        };
        NBody::evaluate(t + 0.5 * dt, gm);
        NBody::evaluate(t + dt, g1);
        Vec3 p = s.pos, v = s.vel;
        Vec3 k1v = NBody::accel(p, g0) + thrustAcc(0.0),                          k1p = v;
        Vec3 k2v = NBody::accel(p + k1p * (0.5 * dt), gm) + thrustAcc(0.5 * dt),  k2p = v + k1v * (0.5 * dt);
        Vec3 k3v = NBody::accel(p + k2p * (0.5 * dt), gm) + thrustAcc(0.5 * dt),  k3p = v + k2v * (0.5 * dt);
        Vec3 k4v = NBody::accel(p + k3p * dt, g1) + thrustAcc(dt),                k4p = v + k3v * dt;
        s.pos = p + (k1p + k2p * 2.0 + k3p * 2.0 + k4p) * (dt / 6.0);
        s.vel = v + (k1v + k2v * 2.0 + k3v * 2.0 + k4v) * (dt / 6.0);
        if (F > 0.0) {
            double m1 = std::max(drive.dry_mass, m0 - mdot * dt);
            if (ap) ap->onDelivered(s.att * (drive.exhaust_vel * std::log(m0 / m1)));
            s.mass = m1;
        }
        t += dt;
        if (samples) samples->push_back({ t, s.pos, s.vel, (float)throttle });
    }
    return t;
}

} // namespace ShipDynamics
