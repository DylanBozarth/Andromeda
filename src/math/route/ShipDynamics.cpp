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
    double peri = a * (1.0 - e), apo = a * (1.0 + e);
    if (peri <= b.radius) return false;                                // grazes the surface
    if (body != Ephemeris::SUN && apo > 0.8 * b.soi) return false;     // could leave the SOI
    // Rails skip collision checks, so the orbit must not cross any other
    // body's path (a moon of the same planet, or for solar orbits any
    // planet, moon or asteroid shell).  Otherwise integrate it step by step.
    if (body == Ephemeris::SUN) {
        for (int i = 1; i < eph.count(); ++i)
            if (eph.shellMax(i) >= peri && eph.shellMin(i) <= apo) return false;
    } else {
        for (int c : eph.children(body)) {
            const auto& m = eph.body(c);
            if (!m.el) continue;
            if (m.el->a * (1.0 + m.el->e) + m.radius >= peri &&
                m.el->a * (1.0 - m.el->e) - m.radius <= apo) return false;
        }
    }
    return true;
}

// Body states at the two ends of each integration step.  Consecutive steps
// share an endpoint, so two slots per body halve the Kepler solves.
class StateCache {
    std::vector<double>      m_t[2];
    std::vector<StateVector> m_s[2];
public:
    StateCache() {
        size_t n = (size_t)Ephemeris::instance().count();
        for (int k = 0; k < 2; ++k) { m_t[k].assign(n, -1e300); m_s[k].resize(n); }
    }
    StateVector at(int i, double t) {
        size_t u = (size_t)i;
        if (m_t[0][u] == t) return m_s[0][u];
        if (m_t[1][u] == t) return m_s[1][u];
        int k = m_t[0][u] < m_t[1][u] ? 0 : 1;   // overwrite the older slot
        m_t[k][u] = t;
        m_s[k][u] = Ephemeris::instance().state(i, t);
        return m_s[k][u];
    }
};

struct Contact {
    int    body = -1;
    double frac = 2.0;   // fraction of the step at first touch
    Vec3   normal;       // outward surface normal at first touch
};

// Swept test of one step against every body's surface.  Relative motion is
// taken as linear across the step, so even a ship at a few % of c cannot
// tunnel through a small moon or asteroid between steps.
Contact sweep(const Vec3& p0, const Vec3& p1, double t0, double t1,
              StateCache& cache, std::vector<int>& cand)
{
    const auto& eph = Ephemeris::instance();
    double r0 = p0.length(), r1 = p1.length(), L = (p1 - p0).length();
    cand.clear();
    eph.bodiesInShell(std::min(r0, r1) - L, std::max(r0, r1), cand);

    Contact hit;
    for (int i : cand) {
        double R = eph.body(i).radius;
        if (R <= 0.0) continue;
        Vec3 d0 = p0 - cache.at(i, t0).position;
        Vec3 dd = (p1 - cache.at(i, t1).position) - d0;
        double c = d0.lengthSquared() - R * R;
        double f;
        if (c <= 0.0) {
            f = 0.0;                                   // already touching / inside
        } else {
            double a = dd.lengthSquared(), b = d0.dot(dd);
            if (a <= 0.0 || b >= 0.0) continue;        // not closing in
            double disc = b * b - a * c;
            if (disc < 0.0) continue;                  // misses
            f = (-b - std::sqrt(disc)) / a;
            if (f > 1.0) continue;                     // not reached this step
        }
        if (f < hit.frac) {
            Vec3 dc = d0 + dd * f;
            hit.body   = i;
            hit.frac   = f;
            hit.normal = dc.lengthSquared() > 0.0 ? dc.normalized() : Vec3{0, 0, 1};
        }
    }
    return hit;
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
    StateCache       cache;
    std::vector<int> cand;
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
        double t_prev = t;
        t += dt;

        // ── Collision: nothing passes through a planet, moon or asteroid ───
        Contact hit = sweep(p, s.pos, t_prev, t, cache, cand);
        if (hit.body >= 0) {
            const auto& hb = eph.body(hit.body);
            StateVector bs = cache.at(hit.body, t);
            Vec3   v_rel = s.vel - bs.velocity;
            double v_in  = -v_rel.dot(hit.normal);
            // Sitting on a surface, one step of gravity (plus slack) is the
            // most a resting ship can sink; anything faster is a crash.
            double g_surf = hb.GM / (hb.radius * hb.radius);
            bool   crash  = v_in > 1.5 * g_surf * dt + 2.0;
            if (crash && impact_body) {
                // Headless route simulation: report it so the route is rejected.
                *impact_body = hit.body;
                s.pos = p + (s.pos - p) * hit.frac;
                return t_prev + dt * hit.frac;
            }
            // Live ship (or a resting contact): stop at the surface.  A crash
            // kills all relative motion; a resting contact only the inward
            // part, so a ship can still slide and lift off under thrust.
            s.pos = bs.position + hit.normal * (hb.radius + 1.0);
            if (crash) {
                v_rel = Vec3{};
                if (ap) ap->crashed(hb.name);
            } else if (v_in > 0.0) {
                v_rel += hit.normal * v_in;
            }
            s.vel = bs.velocity + v_rel;
        }
        if (samples) samples->push_back({ t, s.pos, s.vel, (float)throttle });
    }
    return t;
}

} // namespace ShipDynamics
