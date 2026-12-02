#include "RouteExecutor.hpp"
#include "Ephemeris.hpp"
#include "OrbitMath.hpp"
#include "NBody.hpp"
#include "math/Constants.hpp"
#include <cmath>
#include <limits>
#include <algorithm>

namespace {
constexpr double INF = std::numeric_limits<double>::infinity();

// Corrections smaller than this are navigation noise, not worth an engine start.
constexpr double MIN_TCM_DV = 0.05;      // m/s
// A "correction" bigger than this means the Lambert solve went degenerate.
constexpr double MAX_TCM_DV = 2.0e4;     // m/s
// Closed-loop burns (escape, capture) end once the velocity error is below this.
constexpr double CLOSED_LOOP_DONE = 0.3; // m/s

// Escape-hyperbola geometry at a burn point rr (relative to the body): the
// burn is perpendicular to rr in the plane of (rr, v∞), which keeps periapsis
// at the current radius, and the outgoing asymptote sits acos(-1/e) past rr.
// Cost = burn Δv + the correction a misaligned asymptote will need later
// (≈ v∞ × angular error).
double escapeBurn(const Vec3& rr, const Vec3& vv, const Vec3& vinf_vec, double mu, Vec3& v_new) {
    double vinf   = std::max(vinf_vec.length(), 1e-3);
    double rrn    = rr.length();
    double e      = 1.0 + rrn * vinf * vinf / mu;
    double th_inf = std::acos(-1.0 / e);
    double ang    = std::acos(std::clamp(rr.normalized().dot(vinf_vec / vinf), -1.0, 1.0));
    v_new = OrbitMath::perpendicularTowards(rr, vinf_vec) * std::sqrt(vinf * vinf + 2.0 * mu / rrn);
    return (v_new - vv).length() + vinf * std::abs(ang - th_inf);
}

// How long it's worth waiting for a well-placed burn: one period of a proper
// bound orbit (not a radial fall), capped.  0 = no orbit to time against.
double alignWindow(const Vec3& r, const Vec3& v, double mu, double cap) {
    double rn = r.length(), vn = v.length();
    double energy = 0.5 * vn * vn - mu / rn;
    if (energy >= 0.0 || vn < 1.0 || r.cross(v).length() / (rn * vn) < 0.3) return 0.0;
    double a = -mu / (2.0 * energy);
    return std::min(Constants::TWO_PI * std::sqrt(a * a * a / mu), cap);
}
} // namespace

// ── Setup ─────────────────────────────────────────────────────────────────────

void RouteExecutor::engage(const RoutePlan& plan, double t_now, const DriveSpec& drive) {
    m_plan       = plan;
    m_drive      = drive;
    m_node       = 0;
    m_dv_used    = 0.0;
    m_tcm_count  = 0;
    m_t_departed = 0.0;
    m_fail.clear();
    m_burn       = Burn::None;
    m_pending    = {};
    m_capture_lead = 0.0;
    m_escape_speed = 0.0;
    m_torch_climbing = false;
    m_dep_window_open = false;
    m_dep_burn_t = -1.0;
    m_dep_moon   = -2;
    m_dep_stage  = 0;
    m_dep_period = 0.0;
    m_frame      = -1;
    m_exclude    = -1;
    m_aim_fixed_for = -1;
    m_leg_start  = t_now;
    m_next_tcm   = t_now;
    m_tph        = Torch::Accel;
    m_A = m_B = m_zem = m_zev = {};
    m_t1 = m_t2 = 0.0;
    m_next_guid  = t_now;
    m_phase = plan.nodes.size() >= 2 ? Phase::WaitingDeparture : Phase::Idle;
}

void RouteExecutor::abort() {
    m_phase = Phase::Idle;
    m_burn  = Burn::None;
}

void RouteExecutor::startLeg(double t) {
    m_leg_start     = t;
    m_frame         = -1;
    m_aim_fixed_for = -1;
    m_next_tcm      = t;
}

void RouteExecutor::queueImpulse(const Vec3& dv) {
    if (dv.length() < MIN_TCM_DV) return;
    m_pending = dv;
    m_burn    = Burn::Impulse;
}

void RouteExecutor::onDelivered(const Vec3& dv) {
    m_dv_used += dv.length();
    if (m_plan.torch && m_phase == Phase::Cruise && (m_tph == Torch::Accel || m_tph == Torch::Brake)) {
        m_A -= dv;
        m_t1 = m_drive.burnTime(m_mass, m_A.length());
    }
    if (m_burn == Burn::Impulse) {
        m_pending -= dv;
        if (m_pending.length() < 0.5 * MIN_TCM_DV) { m_pending = {}; m_burn = Burn::None; }
    }
}

// Engine command for whatever ballistic burn is in progress.
ThrustCmd RouteExecutor::command(double /*t*/, const Vec3& /*pos*/, const Vec3& /*vel*/) {
    if (m_burn == Burn::None || !active()) return {};
    double need = m_pending.length();
    if (need < 1e-3) return {};
    if (m_mass <= m_drive.dry_mass + 1e-6) { fail("Out of propellant"); return {}; }
    return { m_pending / need, 1.0, need };
}

// Deepest body on the path from the planning frame down to the next node's
// body whose sphere of influence contains the ship.
int RouteExecutor::frameFor(const Vec3& pos, double t) const {
    const auto& eph  = Ephemeris::instance();
    const auto& node = m_plan.nodes[(size_t)m_node];
    auto chain = eph.chain(node.body < 0 ? m_plan.central : node.body);
    for (int i = (int)chain.size() - 1; i >= 0; --i) {
        int b = chain[(size_t)i];
        if (b == m_plan.central) return b;
        if (!eph.isMassive(b)) continue;
        double soi = eph.body(b).soi;
        if ((pos - eph.position(b, t)).lengthSquared() < soi * soi) return b;
    }
    return m_plan.central;
}

// ── Public step ───────────────────────────────────────────────────────────────

ThrustCmd RouteExecutor::update(double t, const Vec3& pos, const Vec3& vel, double mass) {
    m_mass = mass;
    if (!active()) return {};
    if (m_phase == Phase::WaitingDeparture) {
        depart(t, pos, vel);
        if (m_phase != Phase::Cruise || !m_plan.torch) return command(t, pos, vel);
    }
    if (m_plan.torch) return torch(t, pos, vel);

    const auto& eph = Ephemeris::instance();
    RouteNode&  node = m_plan.nodes[(size_t)m_node];

    // Impact check against the bodies we are interacting with.
    for (int b : { node.body, m_exclude, m_frame }) {
        if (b <= 0 || !eph.isMassive(b)) continue;
        if ((pos - eph.position(b, t)).length() < eph.body(b).radius) {
            fail(std::string("Impact with ") + eph.body(b).name);
            return {};
        }
    }

    if (m_burn == Burn::Escape)  { escapeStep(t, pos, vel);  return command(t, pos, vel); }
    if (m_burn == Burn::Capture) { captureStep(t, pos, vel); return command(t, pos, vel); }

    // Station-keeping arrivals have no SOI to re-aim in: keep the braking
    // lead current from the closing speed.
    if (node.kind == NodeKind::Arrive && node.station_keep) {
        Vec3 vrel = vel - eph.state(node.body, t).velocity;
        m_capture_lead = 0.5 * m_drive.burnTime(m_mass, vrel.length());
    }
    // Capture is a finite burn: start it so it's centred on periapsis.
    if (node.kind == NodeKind::Arrive && t >= node.t - m_capture_lead) {
        startCapture(t);
        captureStep(t, pos, vel);
        return command(t, pos, vel);
    }
    if (t >= node.t) { executeNode(t, pos, vel); return command(t, pos, vel); }

    // Still climbing out of the body we just left: let gravity do its thing,
    // the TCM after SOI exit will clean up whatever is left over.
    if (m_exclude >= 0) {
        double soi = eph.body(m_exclude).soi;
        if ((pos - eph.position(m_exclude, t)).lengthSquared() < soi * soi) return command(t, pos, vel);
        m_exclude  = -1;
        m_next_tcm = t;
    }

    int F = frameFor(pos, t);

    // Arriving at the planning frame's own body (orbit change): size the
    // capture burn once.
    if (node.kind == NodeKind::Arrive && node.body == m_plan.central && m_aim_fixed_for != node.body) {
        m_aim_fixed_for = node.body;
        StateVector bs = eph.state(node.body, t);
        Vec3 r = pos - bs.position, v = vel - bs.velocity;
        double mu = eph.body(node.body).GM, rn = r.length(), rp = node.r_target;
        double vp = std::sqrt(std::max(0.0, v.lengthSquared() - 2.0 * mu / rn + 2.0 * mu / rp));
        m_capture_lead = 0.5 * m_drive.burnTime(m_mass, std::abs(vp - std::sqrt(mu / rp)));
    }

    // Just entered the destination's (or flyby body's) SOI: re-aim the
    // periapsis from the real approach and re-time it to the natural
    // hyperbolic arrival, so the final corrections stay small.
    if (F == node.body && node.body != m_plan.central && m_aim_fixed_for != node.body &&
        (node.kind == NodeKind::Arrive || node.kind == NodeKind::Flyby) && !node.station_keep)
    {
        m_aim_fixed_for = node.body;
        StateVector bs = eph.state(node.body, t);
        Vec3   r  = pos - bs.position, v = vel - bs.velocity;
        double mu = eph.body(node.body).GM;
        double rn = r.length();
        double vinf = std::sqrt(std::max(1.0, v.lengthSquared() - 2.0 * mu / rn));
        double rp   = node.r_target;

        if (node.kind == NodeKind::Arrive) {
            Vec3 s_hat = v.normalized();
            Vec3 nref  = eph.orbitNormal(node.body) * (node.retrograde ? -1.0 : 1.0);
            // Keep the approach's own orbit plane when it already circles the
            // body in the requested sense — only the miss distance changes.
            // Otherwise swing round to the other side of the body.
            Vec3 h = r.cross(v);
            Vec3 n_hat = (h.length() > 1e-3 * rn * v.length() && h.dot(nref) > 0.0)
                       ? h.normalized()
                       : OrbitMath::perpendicularTowards(s_hat, nref);
            Vec3 rp_vec, vp_vec;
            OrbitMath::approachPeriapsis(s_hat, n_hat, rp, vinf, mu, rp_vec, vp_vec);
            node.aim    = rp_vec;
            node.normal = n_hat;
            // Capture burn length at periapsis speed → how early to light up.
            double dvc = std::abs(vp_vec.length() - std::sqrt(mu / rp));
            m_capture_lead = 0.5 * m_drive.burnTime(m_mass, dvc);
        }

        // Time from the current radius to periapsis on that hyperbola.
        double e = 1.0 + rp * vinf * vinf / mu;
        double a = -mu / (vinf * vinf);
        double coshF = (1.0 - rn / a) / e;
        if (coshF > 1.0 && v.dot(r) < 0.0) {
            double F_an = std::acosh(coshF);
            double dt_p = std::sqrt(-a * a * a / mu) * (e * std::sinh(F_an) - F_an);
            node.t = t + dt_p;
        }
        m_next_tcm = t;
    }

    // Entered the parent planet's SOI on the way to one of its moons: plan a
    // periapsis that grazes the moon's orbit (smallest relative speed) and
    // time it for when the moon is actually there.
    if (node.kind == NodeKind::Arrive && F != node.body && F != m_plan.central &&
        m_aim_fixed_for != F && eph.body(node.body).parent == F && eph.body(node.body).el)
    {
        m_aim_fixed_for = F;
        StateVector fsv = eph.state(F, t);
        Vec3   r  = pos - fsv.position, v = vel - fsv.velocity;
        double mu = eph.body(F).GM, rn = r.length();
        double vinf = std::sqrt(std::max(1.0, v.lengthSquared() - 2.0 * mu / rn));
        double aL   = eph.body(node.body).el->a;
        Vec3 s_hat  = v.normalized();
        Vec3 n_hat  = OrbitMath::perpendicularTowards(s_hat, eph.orbitNormal(node.body));
        Vec3 rp_vec, vp_vec;
        OrbitMath::approachPeriapsis(s_hat, n_hat, aL, vinf, mu, rp_vec, vp_vec);

        double t_p = node.t;
        double e = 1.0 + aL * vinf * vinf / mu, a = -mu / (vinf * vinf);
        double coshF = (1.0 - rn / a) / e;
        if (coshF > 1.0 && v.dot(r) < 0.0) {
            double Fa = std::acosh(coshF);
            t_p = t + std::sqrt(-a * a * a / mu) * (e * std::sinh(Fa) - Fa);
        }
        double PL = Constants::TWO_PI * std::sqrt(aL * aL * aL / mu);
        Vec3 p_hat = rp_vec.normalized();
        double best = INF, t_star = t_p;
        for (int k = 0; k <= 400; ++k) {
            double tk = t_p - PL + 2.0 * PL * k / 400.0;
            if (tk < t + 3600.0) continue;
            Vec3 m = eph.position(node.body, tk) - eph.position(F, tk);
            double ang = std::acos(std::clamp(m.normalized().dot(p_hat), -1.0, 1.0));
            if (ang < best) { best = ang; t_star = tk; }
        }
        node.t = t_star;
        m_next_tcm = t;
    }

    if (F != m_frame) { m_frame = F; m_next_tcm = t; }
    if (t >= m_next_tcm) tcm(t, pos, vel, F);
    return command(t, pos, vel);
}

// ── Departure ─────────────────────────────────────────────────────────────────

void RouteExecutor::depart(double t, const Vec3& pos, const Vec3& vel) {
    const auto& eph = Ephemeris::instance();
    const RouteNode& d    = m_plan.nodes[0];
    const RouteNode& next = m_plan.nodes[1];

    if (m_plan.torch) {
        // Torch routes simply light the engine at departure time; the
        // acceleration phase climbs out of any parking orbit on its own.
        if (t < d.t) return;
        m_phase      = Phase::Cruise;
        m_node       = (int)m_plan.nodes.size() - 1;
        m_t_departed = t;
        m_tph        = Torch::Accel;
        m_next_guid  = t;
        m_torch_climbing = true;
        m_escape_body    = -1;
        return;
    }

    if (d.body < 0) {
        // Free-space departure: the departure burn is the first TCM, lit
        // early by half its duration so it's centred on the planned time.
        if (!m_dep_window_open) {
            m_dep_window_open = true;
            m_dep_burn_t = d.t - 0.5 * m_drive.burnTime(m_mass, d.dv_est);
        }
        if (t < m_dep_burn_t) return;
        m_phase      = Phase::Cruise;
        m_node       = 1;
        m_t_departed = t;
        startLeg(t);
        m_frame = frameFor(pos, t);
        tcm(t, pos, vel, m_frame);
        // Leaving a parking orbit around the planning body (e.g. LEO → Moon):
        // a long fixed-direction burn would swing round with the orbit, so
        // burn prograde up to the transfer speed instead; the next
        // correction trims the direction.
        StateVector cs = eph.state(m_plan.central, t);
        Vec3 rc = pos - cs.position, vc = vel - cs.velocity;
        if (m_burn == Burn::None) {
            // Lambert from here failed (typically a ~180° transfer, where the
            // plane is undefined) — fly the planned departure velocity; the
            // next correction is off that degenerate geometry.
            Vec3 dv = d.v_rel - vc;
            if (dv.length() > MIN_TCM_DV) queueImpulse(dv);
        }
        if (m_burn == Burn::Impulse && m_plan.central != Ephemeris::SUN && m_pending.length() > 200.0) {
            const Vec3& r = rc;
            const Vec3& v = vc;
            if (0.5 * v.lengthSquared() - eph.body(m_plan.central).GM / r.length() < 0.0) {
                m_escape_speed      = (v + m_pending).length();
                m_escape_body       = m_plan.central;
                m_escape_tangential = true;
                m_burn              = Burn::Escape;
                m_burn_started      = t;
                m_burn_expected     = std::max(60.0, m_drive.burnTime(m_mass, m_pending.length()));
                escapeStep(t, pos, vel);
            }
        }
        return;
    }

    const int    D   = d.body;
    const double muD = eph.body(D).GM;
    const double cap = 0.25 * (next.t - d.t);

    // Parked around one of D's moons (e.g. leaving Jupiter from Europa)?
    if (m_dep_moon == -2) {
        auto ch = eph.dominantChain(pos, t);
        m_dep_moon = (ch.size() >= 2 && ch[ch.size() - 2] == D) ? ch.back() : -1;
    }
    const int M = m_dep_moon;

    auto relTo = [&](int body, double tt, const Vec3& p, const Vec3& v, Vec3& r_out, Vec3& v_out) {
        StateVector bs = eph.state(body, tt);
        r_out = p - bs.position;
        v_out = v - bs.velocity;
    };
    auto moonRelD = [&](double tt, Vec3& r_out, Vec3& v_out) {
        StateVector ms = eph.state(M, tt), ds = eph.state(D, tt);
        r_out = ms.position - ds.position;
        v_out = ms.velocity - ds.velocity;
    };

    if (!m_dep_window_open) {
        // What has to be in the right place: the ship itself, or its moon.
        Vec3 r0, v0;
        if (M >= 0) moonRelD(t, r0, v0); else relTo(D, t, pos, vel, r0, v0);
        double W = alignWindow(r0, v0, muD, cap);
        m_dep_period = W;
        if (t < d.t - 0.5 * W) return;

        // Re-solve the first leg from the body's real position so a late
        // engage still leaves on a good asymptote.
        m_dep_window_open = true;
        m_dep_vinf = d.v_rel;
        double tb = std::max(t, d.t);
        if (next.t - tb > 3600.0) {
            StateVector cs = eph.state(m_plan.central, tb);
            StateVector b0 = eph.state(D, tb);
            Vec3 tgt = (next.body < 0 ? Vec3{} : eph.position(next.body, next.t)) + next.aim
                     - eph.position(m_plan.central, next.t);
            Vec3 v1, v2;
            if (OrbitMath::solveLambert(b0.position - cs.position, tgt, next.t - tb,
                                        eph.body(m_plan.central).GM, m_plan.frame_normal, v1, v2))
                m_dep_vinf = v1 - (b0.velocity - cs.velocity);
        }

        // Scan the window for the best-placed moment.
        m_dep_t1 = std::max(t, d.t);
        double best_dv = d.dv_est;
        if (W > 0.0) {
            double best = INF;
            for (int k = 0; k < 720; ++k) {
                double dt = W * k / 720.0;
                Vec3 rk, vk, vn;
                if (M >= 0) moonRelD(t + dt, rk, vk);
                else        OrbitMath::propagateKepler(r0, v0, dt, muD, rk, vk);
                double c = escapeBurn(rk, vk, m_dep_vinf, muD, vn);
                if (c < best) { best = c; m_dep_t1 = t + dt; best_dv = (vn - vk).length(); }
            }
        } else {
            Vec3 r, v;
            relTo(D, t, pos, vel, r, v);
            best_dv = std::abs(std::sqrt(m_dep_vinf.lengthSquared() + 2.0 * muD / r.length()) - v.length());
        }
        m_dep_stage  = (M >= 0) ? 1 : 2;
        // Finite burn: light up half a burn early so it's centred on the
        // ideal impulsive moment.
        m_dep_burn_t = m_dep_t1 - (M >= 0 ? 0.0 : 0.5 * m_drive.burnTime(m_mass, best_dv));
    }

    if (m_dep_stage == 1) {
        // Escape the moon on a hyperbola that leaves it with exactly the
        // velocity the planet-level escape needs at the moon's position.
        Vec3 rM, vM, VD;
        moonRelD(m_dep_t1, rM, vM);
        escapeBurn(rM, vM, m_dep_vinf, muD, VD);
        m_dep_w = VD - vM;

        double muM = eph.body(M).GM;
        Vec3 r, v;
        relTo(M, t, pos, vel, r, v);
        double Wm    = alignWindow(r, v, muM, cap);
        double start = m_dep_t1 - 0.5 * Wm;
        if (t < start) { m_dep_burn_t = start; return; }
        m_dep_burn_t = t;
        double best_dv = m_dep_w.length();
        if (Wm > 0.0) {
            double best = INF;
            for (int k = 0; k < 720; ++k) {
                double dt = Wm * k / 720.0;
                Vec3 rk, vk, vn;
                OrbitMath::propagateKepler(r, v, dt, muM, rk, vk);
                double c = escapeBurn(rk, vk, m_dep_w, muM, vn);
                if (c < best) { best = c; m_dep_burn_t = t + dt; best_dv = (vn - vk).length(); }
            }
        }
        m_dep_burn_t = std::max(t, m_dep_burn_t - 0.5 * m_drive.burnTime(m_mass, best_dv));
        m_dep_stage = 2;
    }

    if (t < m_dep_burn_t) return;

    // Light the engine: closed-loop escape burn.
    m_phase      = Phase::Cruise;
    m_node       = 1;
    m_t_departed = t;
    startLeg(t);
    m_exclude    = D;
    m_burn       = Burn::Escape;
    m_escape_body       = (M >= 0) ? M : D;
    m_escape_vinf       = (M >= 0) ? m_dep_w : m_dep_vinf;
    m_escape_tangential = (M >= 0) || m_dep_period > 0.0;
    m_burn_started  = t;
    m_burn_expected = 2.0 * std::max(60.0, m_dep_t1 - t);
    escapeStep(t, pos, vel);
}

// Keep pushing toward the escape-hyperbola velocity for wherever the ship is
// now; the burn ends when it's matched.
void RouteExecutor::escapeStep(double t, const Vec3& pos, const Vec3& vel) {
    const auto& eph = Ephemeris::instance();
    StateVector bs = eph.state(m_escape_body, t);
    Vec3 r = pos - bs.position, v = vel - bs.velocity;
    double mu = eph.body(m_escape_body).GM;
    Vec3 v_new;
    if (m_escape_tangential) {
        // Prograde burn until the orbit has the energy for the wanted v∞.
        // Timing (centred on the aligned point) sets the asymptote; any
        // residual direction error is a course correction after SOI exit.
        double vinf = m_escape_vinf.length();
        double need = m_escape_speed > 0.0 ? m_escape_speed
                                           : std::sqrt(vinf * vinf + 2.0 * mu / r.length());
        v_new = v.normalized() * std::max(need, v.length());
    } else {
        // No orbit to time the burn with: push straight along v∞, unless
        // that points into the body — then burn tangentially.
        double vinf = std::max(m_escape_vinf.length(), 1e-3);
        Vec3 s_hat  = m_escape_vinf / vinf;
        Vec3 dir    = (r.dot(s_hat) >= 0.0) ? s_hat : OrbitMath::perpendicularTowards(r, m_escape_vinf);
        v_new = dir * std::sqrt(vinf * vinf + 2.0 * mu / r.length());
    }
    m_pending = v_new - v;
    if (m_pending.length() < CLOSED_LOOP_DONE || t - m_burn_started > 3.0 * m_burn_expected + 600.0) {
        m_burn = Burn::None;
        m_pending = {};
        m_escape_speed = 0.0;
        // A finite prograde burn only gets the energy right; check the aim
        // soon rather than letting the error grow until mid-course.
        double T = m_plan.nodes[(size_t)m_node].t - t;
        if (T > 0.0) m_next_tcm = std::min(m_next_tcm, t + std::max(300.0, 0.05 * T));
    }
}

void RouteExecutor::startCapture(double t) {
    if (m_burn == Burn::Capture) return;
    m_burn          = Burn::Capture;
    m_burn_started  = t;
    m_burn_expected = std::max(60.0, 2.0 * m_capture_lead);
    m_node          = (int)m_plan.nodes.size() - 1;
}

// Closed-loop orbit insertion: drive the velocity to a circular orbit at the
// current radius (or to the body's velocity when station-keeping).
void RouteExecutor::captureStep(double t, const Vec3& pos, const Vec3& vel) {
    const auto& eph  = Ephemeris::instance();
    const RouteNode& node = m_plan.nodes.back();
    StateVector bs = eph.state(node.body, t);
    Vec3 r = pos - bs.position, v = vel - bs.velocity;
    Vec3 v_des;
    if (!node.station_keep && eph.isMassive(node.body)) {
        double mu = eph.body(node.body).GM, rn = r.length();
        Vec3 n = r.cross(v);
        n = n.length() > 1e-9 ? n.normalized() : node.normal;
        if (n.dot(node.normal) < 0.0) n = -n;          // honour pro/retrograde request
        v_des = n.cross(r).normalized() * std::sqrt(mu / rn);
    }
    m_pending = v_des - v;
    if (m_pending.length() < CLOSED_LOOP_DONE || t - m_burn_started > 3.0 * m_burn_expected + 600.0) {
        m_burn    = Burn::None;
        m_pending = {};
        m_phase   = Phase::Arrived;
    }
}

// ── Course correction ─────────────────────────────────────────────────────────

void RouteExecutor::tcm(double t, const Vec3& pos, const Vec3& vel, int F) {
    const auto& eph  = Ephemeris::instance();
    const RouteNode& node = m_plan.nodes[(size_t)m_node];

    double T     = node.t - t;
    // Final approach inside the destination's own SOI can be minutes long
    // (small moons), so the cut-off there is short; elsewhere it scales with the leg.
    double min_T = (F == node.body) ? 30.0 : std::max(300.0, 2e-4 * (node.t - m_leg_start));
    if (T < min_T) { m_next_tcm = INF; return; }
    // Halve the remaining time between corrections: frequent near the
    // encounter, sparse in deep cruise.
    m_next_tcm = t + 0.5 * T;

    // Approaching the SOI of the system that holds the target: hold off.
    // Corrections here would only fight that body's growing pull; the
    // forced correction at SOI entry re-aims properly in its own frame.
    if (F != node.body && node.body >= 0) {
        int D = node.body;
        while (D >= 0 && eph.body(D).parent != F) D = eph.body(D).parent;
        if (D >= 0 && eph.isMassive(D)) {
            double soi = eph.body(D).soi;
            if ((pos - eph.position(D, t)).lengthSquared() < 4.0 * soi * soi) return;
        }
    }

    StateVector fs  = eph.state(F, t);
    Vec3 f_at_node  = eph.position(F, node.t);
    Vec3 target_abs = (node.body < 0 ? Vec3{} : eph.position(node.body, node.t)) + node.aim;
    Vec3 r1   = pos - fs.position;
    Vec3 r2   = target_abs - f_at_node;
    Vec3 vrel = vel - fs.velocity;

    Vec3 nref;
    if (F == node.body)           nref = node.normal;
    else if (F == m_plan.central) nref = m_plan.frame_normal;
    else {
        // Intermediate frame (e.g. Jupiter on the way to Europa): circle the
        // planet in the same sense as the moon we are chasing.
        int child = node.body;
        while (child >= 0 && eph.body(child).parent != F) child = eph.body(child).parent;
        nref = child >= 0 ? eph.orbitNormal(child) : r1.cross(r2);
    }

    // Near a 180° transfer Lambert's plane is ill-defined: a tiny position
    // error swings the whole orbit plane.  Wait until we're further along.
    double cos_th = r1.normalized().dot(r2.normalized());
    if (cos_th < std::cos(165.0 * Constants::DEG2RAD)) {
        m_next_tcm = t + std::max(60.0, 0.1 * T);
        return;
    }

    double mu_F = eph.body(F).GM;
    Vec3 v1, v2;
    if (!OrbitMath::solveLambert(r1, r2, T, mu_F, nref, v1, v2)) return;

    // Perturbed Lambert: fly the guess through the N-body model and shift a
    // virtual aim point by the miss until the real trajectory hits the real
    // aim.  Bodies deeper than this frame on the way to the target are left
    // out — their pull is handled once we are inside their SOI.
    std::vector<int> excl;
    if (F != node.body && node.body >= 0) {
        for (int b = node.body; b >= 0 && b != F; b = eph.body(b).parent) {
            excl.push_back(b);
            for (int c : eph.gravitySet()) if (eph.body(c).parent == b) excl.push_back(c);
        }
    }
    double tol = std::clamp(1e-5 * r2.length(), 1.0e3, 1.0e6);
    Vec3 aim_v = r2;
    for (int it = 0; it < 6; ++it) {
        Vec3 p = pos, v = fs.velocity + v1;
        if (!NBody::propagate(p, v, t, node.t, excl)) break;
        Vec3 miss = r2 - (p - f_at_node);
        if (miss.length() < tol) break;
        aim_v += miss;
        Vec3 w1, w2;
        if (!OrbitMath::solveLambert(r1, aim_v, T, mu_F, nref, w1, w2)) break;
        v1 = w1; v2 = w2;
    }

    Vec3 dv = v1 - vrel;
    double mag = dv.length();
    if (mag < MIN_TCM_DV || mag > MAX_TCM_DV) return;
    ++m_tcm_count;
    queueImpulse(dv);
}

// ── Node events ───────────────────────────────────────────────────────────────

void RouteExecutor::executeNode(double t, const Vec3& pos, const Vec3& vel) {
    const auto& eph  = Ephemeris::instance();
    RouteNode   node = m_plan.nodes[(size_t)m_node];

    auto advance = [&]() {
        ++m_node;
        startLeg(t);
        if (m_node >= (int)m_plan.nodes.size()) m_phase = Phase::Arrived;
    };

    switch (node.kind) {
    case NodeKind::Flyby: {
        // Powered flyby: at periapsis, trim speed to the planned outgoing
        // value, tangential to the actual radius.
        StateVector bs = eph.state(node.body, t);
        Vec3 r = pos - bs.position, v = vel - bs.velocity;
        Vec3 dv;
        if (r.length() < 5.0 * node.r_target) {
            Vec3 dir = OrbitMath::perpendicularTowards(r, node.v_rel);
            dv = dir * node.v_rel.length() - v;
        }
        m_exclude = node.body;
        advance();
        queueImpulse(dv);
        return;
    }
    case NodeKind::DeepSpace: {
        // Deep-space manoeuvre = first correction toward the next node.
        advance();
        if (m_phase != Phase::Cruise) return;
        m_frame = frameFor(pos, t);
        tcm(t, pos, vel, m_frame);
        return;
    }
    case NodeKind::Arrive:
        startCapture(t);
        captureStep(t, pos, vel);
        return;
    case NodeKind::Depart:
        advance();
        return;
    }
}

// ── Torch guidance ────────────────────────────────────────────────────────────

// Re-solve the burn–coast–flip–burn profile from the true state.  The coast
// is predicted as a two-body conic about whichever body dominates right now
// (the Sun in cruise, a planet near one).  At torch speeds gravity barely
// bends the path, and the frequent re-solves absorb what the conic leaves
// out — far cheaper than an N-body prediction on every re-solve.
void RouteExecutor::torchSolve(double t, const Vec3& pos, const Vec3& vel) {
    const auto& eph = Ephemeris::instance();
    RouteNode&  arr = m_plan.nodes.back();
    double tgo = arr.t - t;
    int    L   = arr.body;

    StateVector Ls = eph.state(L, arr.t);
    Vec3 rf = Ls.position + arr.aim;
    Vec3 vf = Ls.velocity + arr.v_rel;

    // Ballistic prediction.  Outside the destination's SOI its own gravity is
    // left out: the burn will be matching its orbit, not falling into it.  A
    // conic that passes "through" a surface is fine — that is exactly the
    // miss the burn has to fix.
    bool inside = eph.isMassive(L) && (pos - eph.position(L, t)).length() < eph.body(L).soi;
    int  D      = inside ? L : eph.dominantChain(pos, t).back();
    if (!inside && D == L) D = eph.body(L).parent;
    Vec3 p, v;
    {
        StateVector ds = eph.state(D, t), df = eph.state(D, arr.t);
        Vec3 r2, v2;
        OrbitMath::propagateKepler(pos - ds.position, vel - ds.velocity, tgo, eph.body(D).GM, r2, v2);
        p = df.position + r2;
        v = df.velocity + v2;
    }
    m_zem = rf - p;
    m_zev = vf - v;
    m_solve_t = t;

    Vec3 A, B;
    double t1, t2;
    bool ok = OrbitMath::solveBurnCoastBurn(m_zem, m_zev, tgo, m_mass, m_drive.thrust,
                                            m_drive.exhaust_vel, A, B, t1, t2, TORCH_DECEL_FRAC);
    if (m_tph != Torch::Decel) { m_A = A; m_t1 = t1; }
    m_B  = B;
    m_t2 = t2;
    // Can't make it in time: run late — but only in the far field.  Close
    // in, the final-approach guidance handles it.
    double total = std::max(1.0, arr.t - m_t_departed);
    if (!ok && m_tph != Torch::Decel && !inside && tgo > 0.2 * total) arr.t += 0.05 * tgo;

    // Re-solve cadence: often near bodies and near phase changes.
    // Scale by SIM_SPEED / 1440 so the cadence stays proportional to
    // orbital motion regardless of the chosen clock speed.
    double speed_scale = Constants::SIM_SPEED / 1440.0;
    double tau = INF;
    if (D != Ephemeris::SUN) {
        double r = (pos - eph.position(D, t)).length();
        tau = std::sqrt(r * r * r / eph.body(D).GM);
    }
    double flip = m_drive.turn_rate > 0.0 ? Constants::PI / m_drive.turn_rate : 0.0;
    double dt_g = std::clamp(0.02 * tgo, 2.0 / speed_scale, 21600.0 / speed_scale);
    dt_g = std::min(dt_g, std::max(2.0 / speed_scale, 0.05 * tau));
    switch (m_tph) {
        case Torch::Accel:
        case Torch::Brake: dt_g = std::min(dt_g, std::max(2.0 / speed_scale, m_t1 / 6.0)); break;
        case Torch::Coast: dt_g = std::min(dt_g, std::max(2.0 / speed_scale, 0.5 * (tgo - m_t2 - flip - 120.0))); break;
        case Torch::Flip:  dt_g = std::min(dt_g, std::max(1.0 / speed_scale, tgo - m_t2)); break;
        case Torch::Decel: dt_g = std::min(dt_g, std::max(1.0 / speed_scale, tgo / 40.0)); break;
    }
    m_next_guid = t + dt_g;
}

ThrustCmd RouteExecutor::torch(double t, const Vec3& pos, const Vec3& vel) {
    const auto& eph = Ephemeris::instance();
    RouteNode&  arr = m_plan.nodes.back();

    if (arr.body > 0 && eph.isMassive(arr.body) &&
        (pos - eph.position(arr.body, t)).length() < eph.body(arr.body).radius) {
        fail(std::string("Impact with ") + eph.body(arr.body).name);
        return {};
    }
    if (m_burn == Burn::Capture) { captureStep(t, pos, vel); return command(t, pos, vel); }
    if (m_mass <= m_drive.dry_mass + 1e-6) { fail("Out of propellant"); return {}; }

    // Still in a closed orbit around the body we're leaving (and it isn't on
    // the way to the target): thrust prograde until the orbit opens up.  A
    // near-fixed burn direction while circling a planet could point down.
    if (m_torch_climbing) {
        int D = eph.dominantChain(pos, t).back();
        auto tchain = eph.chain(arr.body);
        bool toward = std::find(tchain.begin(), tchain.end(), D) != tchain.end();
        if (D == Ephemeris::SUN || toward || !eph.isMassive(D)) {
            m_torch_climbing = false;          // out of every well that isn't on the way
            m_next_guid = t;
        } else {
            StateVector ds = eph.state(D, t);
            Vec3 r = pos - ds.position, v = vel - ds.velocity;
            if (0.5 * v.lengthSquared() - eph.body(D).GM / r.length() < 0.0) {
                m_escape_body = D;
                return { v.normalized(), 1.0, 1.0e9 };
            }
            if (m_escape_body == D) { m_escape_body = -1; m_next_guid = t; }   // just broke free: guidance takes over
        }
    }

    double tgo   = arr.t - t;
    double total = std::max(1.0, arr.t - m_t_departed);
    if (tgo <= std::max(5.0, 1e-4 * total)) {
        // Arrived at the target point: trim the last of the velocity error.
        m_capture_lead = 0.0;
        startCapture(t);
        captureStep(t, pos, vel);
        return command(t, pos, vel);
    }
    if (t >= m_next_guid) torchSolve(t, pos, vel);
    tgo = arr.t - t;

    double a_max = m_drive.thrust / m_mass;
    double flip  = m_drive.turn_rate > 0.0 ? Constants::PI / m_drive.turn_rate : 0.0;

    // Phase follows from the latest solution (only braking is latched):
    //   burn A now  → accelerating (or a braking trim, labelled by direction)
    //   long wait   → coast
    //   nearly time → turn to face the braking direction, engine off
    //   time        → brake under ZEM/ZEV guidance until arrival
    // Commit to final approach inside the destination's SOI or in the last
    // tenth of the trip: from here ZEM/ZEV steers and brakes all the way in.
    bool near_end = tgo < 0.1 * total ||
        (eph.isMassive(arr.body) && arr.body != m_plan.central &&
         (pos - eph.position(arr.body, t)).length() < eph.body(arr.body).soi);
    if (m_tph != Torch::Decel && near_end && m_t1 <= 0.5) {
        m_tph = Torch::Decel;
        torchSolve(t, pos, vel);
    }
    if (m_tph != Torch::Decel) {
        if (m_t1 > 0.5) {
            // Decide Accel vs Brake once, then latch.  The closing velocity
            // changes as the ship orbits, so re-evaluating every solve causes
            // Accel↔Brake oscillation.  Only decide on the very first entry
            // (m_tph is still Accel from engage()) or after a coast/flip.
            if (m_tph != Torch::Accel && m_tph != Torch::Brake) {
                Vec3 closing = vel - eph.state(arr.body, t).velocity;
                m_tph = (m_A.dot(closing) >= 0.0) ? Torch::Accel : Torch::Brake;
            }
            // Once latched into Accel/Brake, stay until the burn completes
            // (tgo drops below m_t1) and we enter coast/flip.
            return { m_A.normalized(), 1.0, m_A.length() };
        }
        if (tgo > m_t2 + flip + 120.0) { m_tph = Torch::Coast; return {}; }
        if (tgo > m_t2) {
            if (m_tph != Torch::Flip) m_next_guid = std::min(m_next_guid, t + 1.0);
            m_tph = Torch::Flip;
            return { m_B.normalized(), 0.0, 0.0 };   // turn around, engine off
        }
        m_tph = Torch::Decel;
        torchSolve(t, pos, vel);                     // fresh miss vectors for braking
    }

    // Deceleration: zero-effort-miss / zero-effort-velocity guidance,
    //   a = 6·ZEM/t² − 2·ZEV/t
    // (evaluated at the last solve).  On the nominal profile this is exactly
    // the constant deceleration that stops the ship on the target.
    double tg  = std::max(1.0, arr.t - m_solve_t);
    Vec3 a_cmd = m_zem * (6.0 / (tg * tg)) - m_zev * (2.0 / tg);
    double am  = a_cmd.length();
    if (am < 1e-9) return {};
    double horizon = std::max(1.0, m_next_guid - t);
    return { a_cmd / am, std::min(1.0, am / a_max), am * horizon * 1.05 + 0.01 };
}

// ── Timing / status ───────────────────────────────────────────────────────────

double RouteExecutor::nextEventTime(double t) const {
    if (m_phase == Phase::WaitingDeparture) {
        const RouteNode& d = m_plan.nodes[0];
        if (m_plan.torch) return std::max(t, d.t);
        if (m_dep_window_open) return std::max(t, m_dep_burn_t);
        return std::max(t, d.t - 0.5 * m_dep_period);
    }
    if (m_phase == Phase::Cruise) {
        if (m_plan.torch) return std::min(m_next_guid, m_plan.nodes.back().t);
        if (m_burn != Burn::None) return t;   // burning: step-by-step
        const RouteNode& n = m_plan.nodes[(size_t)m_node];
        double ev = n.t - (n.kind == NodeKind::Arrive ? m_capture_lead : 0.0);
        if (m_next_tcm > t) ev = std::min(ev, m_next_tcm);
        return ev;
    }
    return INF;
}

const char* RouteExecutor::maneuverText() const {
    switch (m_phase) {
    case Phase::Idle:             return "";
    case Phase::WaitingDeparture: return "Waiting for departure";
    case Phase::Arrived:          return "Arrived";
    case Phase::Failed:           return "Aborted";
    case Phase::Cruise: break;
    }
    if (m_burn == Burn::Capture) return m_plan.torch ? "Final approach" : "Capture burn";
    if (m_burn == Burn::Escape || (m_torch_climbing && m_escape_body >= 0)) return "Departure burn";
    if (m_burn == Burn::Impulse) return "Correction burn";
    if (m_plan.torch) {
        switch (m_tph) {
            case Torch::Accel: return "Accelerating";
            case Torch::Brake: return "Decelerating";
            case Torch::Coast: return "Coasting";
            case Torch::Flip:  return "Turning around";
            case Torch::Decel: return "Decelerating";
        }
    }
    return "Coasting";
}

std::string RouteExecutor::statusText(double t) const {
    const auto& eph = Ephemeris::instance();
    switch (m_phase) {
    case Phase::Idle: return "";
    case Phase::WaitingDeparture:
        return "Departure in " + formatDuration(m_plan.nodes[0].t - t) +
               " (" + formatRT(m_plan.nodes[0].t - t) + ") - " + m_plan.target_name;
    case Phase::Cruise: {
        const RouteNode& n = m_plan.torch ? m_plan.nodes.back() : m_plan.nodes[(size_t)m_node];
        std::string what = (n.kind == NodeKind::Flyby)     ? std::string(eph.body(n.body).name) + " flyby"
                         : (n.kind == NodeKind::DeepSpace) ? std::string("deep-space burn")
                         :                                    "arrival at " + m_plan.target_name;
        return std::string(maneuverText()) + " - " + what + " in " + formatDuration(n.t - t) +
               " (" + formatRT(n.t - t) + ")";
    }
    case Phase::Arrived: {
        const char* how = "Arrived";
        if (!m_plan.nodes.empty() && !m_plan.nodes.back().station_keep)
            how = m_plan.arrival.mode == ArrivalMode::LowOrbit ? "Low orbit" : "High orbit";
        return std::string(how) + " - " + m_plan.target_name;
    }
    case Phase::Failed:
        return "Autopilot aborted: " + m_fail;
    }
    return "";
}
