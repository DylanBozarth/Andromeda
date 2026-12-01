#include "RouteSimulator.hpp"
#include "RouteExecutor.hpp"
#include "Ephemeris.hpp"
#include "OrbitMath.hpp"
#include "NBody.hpp"
#include "math/Constants.hpp"
#include <cmath>
#include <algorithm>

namespace {

constexpr long MAX_STEPS = 4'000'000;

// ── Hazard model constants (game-design estimates, not measurements) ─────────
// Main-belt population: ~1.1–1.9 million asteroids larger than 1 km is the
// commonly quoted range; we take 1.5e6 and extend it down to 10 m bodies with a
// collisional-equilibrium size distribution, N(>D) ∝ D^-2.5.
constexpr double BELT_N_1KM      = 1.5e6;
constexpr double BELT_D_MIN_KM   = 0.01;
constexpr double BELT_SIZE_SLOPE = 2.5;
constexpr double SHIP_RADIUS_M   = 25.0;
constexpr double DEBRIS_RADIUS_M = 10.0;
constexpr double BELT_DISPERSION = 5000.0;   // m/s random velocity of belt material
constexpr double NAV_SIGMA_CRUISE = 1.0e6;   // m — position knowledge vs catalogued asteroids
constexpr double NAV_SIGMA_LOCAL  = 5.0e4;   // m — position knowledge near a planet/moon
constexpr double JUPITER_RAD_PER_HOUR = 3e-7; // failure probability per hour inside 15 R_J

double beltRadialProfile(double r_au) {
    if (r_au < 2.0 || r_au > 3.5) return 0.0;
    if (r_au < 2.2) return (r_au - 2.0) / 0.2;
    if (r_au > 3.2) return (3.5 - r_au) / 0.3;
    return 1.0;
}
double beltScaleHeightAU(double r_au) { return 0.12 * r_au; }

// Peak number density (objects/m³) so that the torus integrates to the
// assumed population.
double beltPeakDensity() {
    static const double n0 = [] {
        double total_au3 = 0.0;              // ∫ R(r) 2πr · 2H(r) dr
        const int N = 2000;
        for (int i = 0; i < N; ++i) {
            double r = 2.0 + 1.5 * (i + 0.5) / N;
            total_au3 += beltRadialProfile(r) * Constants::TWO_PI * r *
                         2.0 * beltScaleHeightAU(r) * (1.5 / N);
        }
        double n_obj = BELT_N_1KM * std::pow(1.0 / BELT_D_MIN_KM, BELT_SIZE_SLOPE);
        double au3   = Constants::AU * Constants::AU * Constants::AU;
        return n_obj / (total_au3 * au3);
    }();
    return n0;
}

double beltDensity(const Vec3& p) {
    double r_au = std::sqrt(p.x * p.x + p.y * p.y) / Constants::AU;
    double rad  = beltRadialProfile(r_au);
    if (rad <= 0.0) return 0.0;
    double z_au = std::abs(p.z) / Constants::AU;
    return beltPeakDensity() * rad * std::exp(-z_au / beltScaleHeightAU(r_au));
}

double segmentMinDist(const Vec3& a0, const Vec3& a1) {
    // min |a0 + s (a1 - a0)| for s in [0,1]
    Vec3 d = a1 - a0;
    double dd = d.lengthSquared();
    double s  = dd > 0.0 ? std::clamp(-a0.dot(d) / dd, 0.0, 1.0) : 0.0;
    return (a0 + d * s).length();
}

double passProbability(double miss, double hit_radius, double sigma) {
    if (miss <= hit_radius) return 1.0;
    // 2-D Gaussian miss distribution in the encounter plane.
    double p = (hit_radius * hit_radius) / (2.0 * sigma * sigma) *
               std::exp(-(miss * miss) / (2.0 * sigma * sigma));
    return std::min(1.0, p);
}

} // namespace

// ── Simulation ────────────────────────────────────────────────────────────────

SimOutcome simulateRoute(const RoutePlan& plan, const ShipState& start, double t0,
                         const DriveSpec& drive, const std::atomic<bool>* cancel)
{
    const auto& eph = Ephemeris::instance();
    SimOutcome out;
    if (plan.nodes.size() < 2) { out.note = "Empty route"; return out; }

    ShipState s = start;
    double t = t0;
    out.samples.push_back({ t, s.pos, s.vel, 0.f });

    RouteExecutor ap;
    ap.engage(plan, t, drive);

    double t_arrived = -1.0, post_arrival = 0.0;
    double t_limit = plan.t_arrive + std::max(20.0 * 86400.0, 0.5 * (plan.t_arrive - plan.t_depart));
    long steps = 0;

    while (true) {
        if (cancel && cancel->load()) { out.note = "Cancelled"; return out; }
        // Advance in chunks (parked stretches ride analytically in one go).
        double chunk_end = (t_arrived >= 0.0) ? t_arrived + post_arrival : t_limit;
        chunk_end = std::min(chunk_end, t + 30.0 * 86400.0);
        int hit = -1;
        size_t before = out.samples.size();
        t = ShipDynamics::advance(s, t, chunk_end, &ap, drive, &hit, &out.samples, 50000);
        steps += (long)(out.samples.size() - before);

        if (hit >= 0) { out.note = std::string("Impact with ") + eph.body(hit).name; break; }
        if (ap.phase() == RouteExecutor::Phase::Failed) { out.note = ap.failReason(); break; }
        if (ap.phase() == RouteExecutor::Phase::Arrived && t_arrived < 0.0) {
            // Find when it happened: the last thrusting sample.
            t_arrived = t;
            const auto& last = plan.nodes.back();
            post_arrival = 3.0 * 86400.0;
            if (!last.station_keep && eph.isMassive(last.body)) {
                double mu = eph.body(last.body).GM;
                double rn = (s.pos - eph.position(last.body, t)).length();
                post_arrival = std::min(post_arrival, 1.5 * Constants::TWO_PI * std::sqrt(rn * rn * rn / mu));
            }
            continue;
        }
        if (t_arrived >= 0.0 && t >= t_arrived + post_arrival - 1e-6) { out.ok = true; break; }
        if (t_arrived < 0.0 && t >= t_limit - 1e-6) { out.note = "Missed the encounter"; break; }
        if (steps > MAX_STEPS) { out.note = "Simulation step limit"; break; }
    }

    out.dv        = ap.dvUsed();
    out.tcm_count = ap.tcmCount();
    out.t_depart  = ap.departedAt();
    out.t_arrive  = t_arrived >= 0.0 ? t_arrived : t;
    out.mass_end  = s.mass;
    out.prop_used = start.mass - s.mass;
    for (size_t i = 1; i < out.samples.size(); ++i)
        if (out.samples[i].thrust > 0.f) out.burn_time += out.samples[i].t - out.samples[i - 1].t;

    // Sanity check the final state for real orbits.
    if (out.ok) {
        const auto& last = plan.nodes.back();
        double d = (s.pos - eph.position(last.body, t)).length();
        double expect = std::max(last.r_target, eph.body(last.body).radius);
        if (d > 4.0 * expect + 2.0e6) { out.ok = false; out.note = "Arrived off target"; }
    }
    return out;
}

// ── Hazard assessment ─────────────────────────────────────────────────────────

RouteHazard assessHazard(const RoutePlan& plan, const std::vector<TrajSample>& s,
                         double t_arrive)
{
    const auto& eph = Ephemeris::instance();
    RouteHazard h;
    if (s.size() < 2) return h;
    // Only the flight itself counts — not time spent parked before departure.
    const double t_from = plan.t_depart - 3600.0;

    // Destination and its parent chain are excluded from "close pass" risk:
    // getting close to them is the point of the trip.
    int dest = plan.target;
    auto dest_chain   = eph.chain(dest);
    auto origin_chain = eph.dominantChain(s.front().pos, s.front().t);  // where we start (parking orbit)

    // 1. Un-catalogued belt debris: expected strikes = ∫ n σ v_rel dt
    const double sigma_x = Constants::PI * (SHIP_RADIUS_M + DEBRIS_RADIUS_M) *
                                           (SHIP_RADIUS_M + DEBRIS_RADIUS_M);
    double expected = 0.0;
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        if (s[i].t >= t_arrive) break;
        if (s[i].t < t_from) continue;
        double dt = s[i + 1].t - s[i].t;
        const Vec3& p = s[i].pos;
        double rxy = std::sqrt(p.x * p.x + p.y * p.y);
        double r_au = rxy / Constants::AU;
        if (r_au >= 2.0 && r_au <= 3.5 && std::abs(p.z) / Constants::AU < 0.35)
            h.belt_days += dt / 86400.0;
        double n = beltDensity(p);
        if (n <= 0.0) continue;
        double vc = std::sqrt(Constants::GM_SUN / rxy);
        Vec3 v_belt{ -vc * p.y / rxy, vc * p.x / rxy, 0.0 };
        double vrel = std::sqrt((s[i].vel - v_belt).lengthSquared() + BELT_DISPERSION * BELT_DISPERSION);
        expected += n * sigma_x * vrel * dt;
    }
    h.p_debris = 1.0 - std::exp(-expected);

    // 2. Catalogued asteroids: closest approach on ~6-hour segments, coarser
    //    on very long flights (at most ~2,000 segments) to keep planning fast.
    double seg_dt = std::max(6.0 * 3600.0, (t_arrive - t_from) / 2000.0);
    std::vector<const TrajSample*> thin;
    for (const auto& x : s) {
        if (x.t > t_arrive) break;
        if (x.t < t_from) continue;
        if (thin.empty() || x.t - thin.back()->t >= seg_dt) thin.push_back(&x);
    }
    double p_none = 1.0;
    if (thin.size() >= 2) {
        for (int a = 0; a < eph.count(); ++a) {
            const auto& b = eph.body(a);
            if (b.kind != EphemBody::Kind::Asteroid || a == dest) continue;
            double best = 1e30;
            Vec3 prev = thin[0]->pos - eph.position(a, thin[0]->t);
            for (size_t i = 1; i < thin.size(); ++i) {
                Vec3 cur = thin[i]->pos - eph.position(a, thin[i]->t);
                double seg = segmentMinDist(prev, cur);
                best = std::min(best, seg);
                prev = cur;
            }
            if (best < h.closest_ast_m) { h.closest_ast_m = best; h.closest_ast = b.name; }
            p_none *= 1.0 - passProbability(best, b.radius + SHIP_RADIUS_M, NAV_SIGMA_CRUISE);
        }
    }
    h.p_catalog = 1.0 - p_none;

    // 3. Planets and moons: closest altitude, Gaussian miss model.
    // 4. Environment: Jupiter's radiation belts, close solar passes.
    int jupiter = eph.find("Jupiter");
    double rad_hours = 0.0, r_sun_min = 1e30;
    std::vector<double> min_alt((size_t)eph.count(), 1e30);
    for (size_t i = 0; i < s.size(); ++i) {
        const auto& x = s[i];
        if (x.t > t_arrive) break;
        if (x.t < t_from) continue;
        double dt = (i + 1 < s.size()) ? s[i + 1].t - x.t : 0.0;
        r_sun_min = std::min(r_sun_min, x.pos.length());
        for (int k = 1; k < eph.count(); ++k) {
            const auto& b = eph.body(k);
            if (b.kind != EphemBody::Kind::Planet) continue;
            Vec3 pp = eph.position(k, x.t);
            double d = (x.pos - pp).length();
            min_alt[(size_t)k] = std::min(min_alt[(size_t)k], d - b.radius);
            // Radiation only counts when Jupiter is a waypoint, not the destination.
            if (k == jupiter && d < 15.0 * b.radius &&
                std::find(dest_chain.begin(), dest_chain.end(), k) == dest_chain.end())
                rad_hours += dt / 3600.0;
            if (d < b.soi) {
                for (int m = 0; m < eph.count(); ++m) {
                    if (eph.body(m).parent != k) continue;
                    double dm = (x.pos - eph.position(m, x.t)).length();
                    min_alt[(size_t)m] = std::min(min_alt[(size_t)m], dm - eph.body(m).radius);
                }
            }
        }
    }
    double p_ok = 1.0;
    for (int k = 1; k < eph.count(); ++k) {
        double alt = min_alt[(size_t)k];
        if (alt >= 1e29) continue;
        bool is_dest = std::find(dest_chain.begin(), dest_chain.end(), k) != dest_chain.end();
        bool is_orig = std::find(origin_chain.begin(), origin_chain.end(), k) != origin_chain.end();
        if (is_dest || is_orig) continue;
        // Only report passes that are close in that body's own terms.
        if (alt < 200.0 * eph.body(k).radius && alt < h.closest_body_alt_m) {
            h.closest_body_alt_m = alt;
            h.closest_body = eph.body(k).name;
        }
        double p = alt <= 0.0 ? 1.0 : std::exp(-(alt * alt) / (2.0 * NAV_SIGMA_LOCAL * NAV_SIGMA_LOCAL));
        p_ok *= 1.0 - p;
    }
    h.p_planetary = 1.0 - p_ok;

    double p_env = rad_hours * JUPITER_RAD_PER_HOUR;
    double r_sun_au = r_sun_min / Constants::AU;
    if (r_sun_au < 0.3) p_env += 1e-6 * std::pow(0.3 / std::max(r_sun_au, 0.01), 4.0);
    h.p_environment = std::min(1.0, p_env);

    h.p_total = 1.0 - (1.0 - h.p_debris) * (1.0 - h.p_catalog) *
                      (1.0 - h.p_planetary) * (1.0 - h.p_environment);
    return h;
}

std::vector<TrajSample> decimateSamples(const std::vector<TrajSample>& s, size_t max_n) {
    if (s.size() <= max_n || max_n < 2) return s;
    std::vector<TrajSample> out;
    out.reserve(max_n);
    double stride = (double)(s.size() - 1) / (double)(max_n - 1);
    for (size_t i = 0; i < max_n; ++i)
        out.push_back(s[std::min(s.size() - 1, (size_t)std::llround(i * stride))]);
    return out;
}
