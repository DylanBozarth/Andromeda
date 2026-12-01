#include "OrbitMath.hpp"
#include "math/Constants.hpp"
#include <cmath>
#include <algorithm>

namespace OrbitMath {

// ── Stumpff functions ─────────────────────────────────────────────────────────

double stumpffC(double z) {
    if (z > 1e-6)  return (1.0 - std::cos(std::sqrt(z))) / z;
    if (z < -1e-6) return (std::cosh(std::sqrt(-z)) - 1.0) / (-z);
    return 0.5 - z / 24.0 + z * z / 720.0;
}

double stumpffS(double z) {
    if (z > 1e-6) {
        double s = std::sqrt(z);
        return (s - std::sin(s)) / (s * s * s);
    }
    if (z < -1e-6) {
        double s = std::sqrt(-z);
        return (std::sinh(s) - s) / (s * s * s);
    }
    return 1.0 / 6.0 - z / 120.0 + z * z / 5040.0;
}

// ── Lambert (universal variables, bisection on z) ─────────────────────────────
// Bate, Mueller & White formulation.  Time of flight is monotonic in z on the
// valid interval, so a bracketed bisection is slow-ish (~70 iterations) but
// never diverges, which matters more here than raw speed: the planner solves
// tens of thousands of these on a worker thread.

bool solveLambert(const Vec3& r1, const Vec3& r2, double tof, double mu,
                  const Vec3& ref_normal, Vec3& v1, Vec3& v2)
{
    if (tof <= 0.0 || mu <= 0.0) return false;
    double r1n = r1.length(), r2n = r2.length();
    if (r1n <= 0.0 || r2n <= 0.0) return false;

    double cos_dth = std::clamp(r1.dot(r2) / (r1n * r2n), -1.0, 1.0);
    double dth     = std::acos(cos_dth);
    if (r1.cross(r2).dot(ref_normal) < 0.0) dth = Constants::TWO_PI - dth;

    double denom = 1.0 - std::cos(dth);
    if (denom < 1e-12) return false;                       // r1 ∥ r2, same direction
    double A = std::sin(dth) * std::sqrt(r1n * r2n / denom);
    if (std::abs(A) < 1e-9 * std::sqrt(r1n * r2n)) return false;  // 180° transfer: plane undefined

    const double sqmu = std::sqrt(mu);
    auto yOf = [&](double z) {
        return r1n + r2n + A * (z * stumpffS(z) - 1.0) / std::sqrt(stumpffC(z));
    };
    // Returns (tof(z) - tof) * sqrt(mu); negative when z is too small.
    auto F = [&](double z) -> double {
        double y = yOf(z);
        if (y < 0.0) return -1.0;
        double C = stumpffC(z), S = stumpffS(z);
        double x = std::sqrt(y / C);
        return x * x * x * S + A * std::sqrt(y) - sqmu * tof;
    };

    double z_hi = Constants::TWO_PI * Constants::TWO_PI - 1e-9;
    double z_lo = -4.0 * Constants::PI * Constants::PI;
    while (F(z_lo) > 0.0) {
        z_lo *= 2.0;
        if (z_lo < -4.0e5) return false;
    }
    if (F(z_hi) < 0.0) return false;

    double z = 0.0;
    for (int it = 0; it < 200; ++it) {
        z = 0.5 * (z_lo + z_hi);
        if (F(z) > 0.0) z_hi = z; else z_lo = z;
        if (z_hi - z_lo < 1e-11 * std::max(1.0, std::abs(z))) break;
    }

    double y = yOf(z);
    if (y <= 0.0) return false;
    double f    = 1.0 - y / r1n;
    double g    = A * std::sqrt(y / mu);
    double gdot = 1.0 - y / r2n;
    if (std::abs(g) < 1e-12) return false;
    v1 = (r2 - r1 * f) / g;
    v2 = (r2 * gdot - r1) / g;
    return std::isfinite(v1.x) && std::isfinite(v2.x);
}

// ── Universal Kepler propagation ──────────────────────────────────────────────

void propagateKepler(const Vec3& r0, const Vec3& v0, double dt, double mu,
                     Vec3& r, Vec3& v)
{
    double r0n = r0.length();
    if (r0n <= 0.0 || mu <= 0.0 || dt == 0.0) { r = r0; v = v0; return; }
    const double sqmu = std::sqrt(mu);
    double vr0   = r0.dot(v0) / r0n;
    double alpha = 2.0 / r0n - v0.lengthSquared() / mu;   // 1/a

    // Elliptic orbits are periodic — reduce dt to within one period so long
    // waits (months in a parking orbit) stay numerically well conditioned.
    if (alpha > 1e-15) {
        double period = Constants::TWO_PI / std::sqrt(mu * alpha * alpha * alpha);
        dt = std::fmod(dt, period);
    }

    double chi;
    if (alpha > 1e-12) {
        chi = sqmu * dt * alpha;
    } else if (alpha < -1e-12) {
        double a  = 1.0 / alpha;
        double sg = dt > 0 ? 1.0 : -1.0;
        double arg = (-2.0 * mu * alpha * dt) /
                     (r0.dot(v0) + sg * std::sqrt(-mu * a) * (1.0 - r0n * alpha));
        chi = (arg > 0.0) ? sg * std::sqrt(-a) * std::log(arg) : sqmu * dt / r0n;
    } else {
        chi = sqmu * dt / r0n;
    }

    // Kepler's equation in universal form, F(χ) = 0.  F is monotonic in χ
    // (dF/dχ = r/√μ > 0), so Newton is safeguarded with a bracket: plain
    // Newton can diverge for near-parabolic orbits (e.g. a torch ship
    // braking through solar escape speed).
    auto F = [&](double x, double& dF) {
        double z = alpha * x * x;
        double C = stumpffC(z), S = stumpffS(z);
        dF = r0n * vr0 / sqmu * x * (1.0 - alpha * x * x * S)
           + (1.0 - alpha * r0n) * x * x * C + r0n;
        return r0n * vr0 / sqmu * x * x * C
             + (1.0 - alpha * r0n) * x * x * x * S
             + r0n * x - sqmu * dt;
    };
    double lo, hi, dF;
    {
        double probe = (chi != 0.0 && (chi > 0.0) == (dt > 0.0)) ? chi : sqmu * dt / r0n;
        if (dt > 0.0) {
            lo = 0.0; hi = probe;
            for (int k = 0; k < 200 && !(F(hi, dF) > 0.0); ++k) { lo = hi; hi *= 2.0; }
        } else {
            hi = 0.0; lo = probe;
            for (int k = 0; k < 200 && !(F(lo, dF) < 0.0); ++k) { hi = lo; lo *= 2.0; }
        }
    }
    chi = std::clamp(chi, lo, hi);
    for (int it = 0; it < 200; ++it) {
        double Fv = F(chi, dF);
        if (Fv == 0.0) break;
        if (Fv < 0.0) lo = chi; else hi = chi;
        double next = chi - Fv / dF;
        if (!std::isfinite(next) || next <= lo || next >= hi) next = 0.5 * (lo + hi);
        double step = next - chi;
        chi = next;
        if (std::abs(step) < 1e-10 * std::max(1.0, std::abs(chi)) ||
            hi - lo < 1e-12 * std::max(1.0, std::abs(chi))) break;
    }

    double z = alpha * chi * chi;
    double C = stumpffC(z), S = stumpffS(z);
    double f = 1.0 - chi * chi / r0n * C;
    double g = dt - chi * chi * chi * S / sqmu;
    r = r0 * f + v0 * g;
    double rn = r.length();
    double fdot = sqmu / (rn * r0n) * (alpha * chi * chi * chi * S - chi);
    double gdot = 1.0 - chi * chi / rn * C;
    v = r0 * fdot + v0 * gdot;
}

// ── Small helpers ─────────────────────────────────────────────────────────────

double soiRadius(double a, double mu, double mu_parent) {
    if (mu <= 0.0 || mu_parent <= 0.0) return 0.0;
    return a * std::pow(mu / mu_parent, 0.4);
}

double hohmannTime(double r1, double r2, double mu) {
    double a = 0.5 * (r1 + r2);
    return Constants::PI * std::sqrt(a * a * a / mu);
}

double escapeDv(double r, double v_now, double v_inf, double mu) {
    if (mu <= 0.0 || r <= 0.0) return std::abs(v_inf - v_now);
    return std::max(0.0, std::sqrt(v_inf * v_inf + 2.0 * mu / r) - v_now);
}

double captureDv(double v_inf, double r_orb, double mu) {
    if (mu <= 0.0 || r_orb <= 0.0) return v_inf;
    return std::sqrt(v_inf * v_inf + 2.0 * mu / r_orb) - std::sqrt(mu / r_orb);
}

double flybyDv(const Vec3& vinf_in, const Vec3& vinf_out, double mu,
               double rp_min, double& rp_used)
{
    double vi = vinf_in.length(), vo = vinf_out.length();
    rp_used = rp_min;
    if (vi < 1e-3 || vo < 1e-3) return std::abs(vo - vi);

    double cos_d   = std::clamp(vinf_in.dot(vinf_out) / (vi * vo), -1.0, 1.0);
    double d_req   = std::acos(cos_d);
    auto   turn    = [&](double rp) {
        return std::asin(1.0 / (1.0 + rp * vi * vi / mu)) +
               std::asin(1.0 / (1.0 + rp * vo * vo / mu));
    };
    auto peri_dv = [&](double rp) {
        return std::abs(std::sqrt(vo * vo + 2.0 * mu / rp) -
                        std::sqrt(vi * vi + 2.0 * mu / rp));
    };

    double d_max = turn(rp_min);
    if (d_max >= d_req) {
        // Find the periapsis that produces exactly the required bend.
        double lo = rp_min, hi = rp_min * 2.0;
        while (turn(hi) > d_req && hi < 1e15) hi *= 2.0;
        for (int it = 0; it < 80; ++it) {
            double mid = 0.5 * (lo + hi);
            if (turn(mid) > d_req) lo = mid; else hi = mid;
        }
        rp_used = 0.5 * (lo + hi);
        return peri_dv(rp_used);
    }
    // Body can't bend the path enough — the rest of the turn is paid in Δv.
    double deficit = d_req - d_max;
    return peri_dv(rp_min) + 2.0 * vo * std::sin(0.5 * deficit);
}

void approachPeriapsis(const Vec3& s_hat, const Vec3& n_hat, double rp,
                       double v_inf, double mu, Vec3& r_p, Vec3& v_p)
{
    double e = 1.0 + rp * v_inf * v_inf / std::max(mu, 1e-30);
    double k = std::sqrt(std::max(0.0, e * e - 1.0));
    Vec3 ns  = n_hat.cross(s_hat);
    Vec3 P   = (s_hat - ns * k) / e;
    Vec3 Q   = (ns + s_hat * k) / e;
    r_p = P.normalized() * rp;
    v_p = Q.normalized() * std::sqrt(v_inf * v_inf + 2.0 * mu / rp);
}

bool solveBurnCoastBurn(const Vec3& D, const Vec3& W, double T,
                        double m0, double F, double ve,
                        Vec3& A, Vec3& B, double& t1, double& t2,
                        double decel_frac)
{
    decel_frac = std::clamp(decel_frac, 0.05, 1.0);
    t1 = t2 = 0.0;
    A = Vec3{}; B = Vec3{};
    if (T <= 0.0 || F <= 0.0 || ve <= 0.0 || m0 <= 0.0) return false;
    auto burnTime = [&](double m, double dv) { return m * (1.0 - std::exp(-dv / ve)) * ve / F; };

    // Fixed-point iteration on the burn durations.  With burn 1 over [0,t1]
    // and burn 2 over [T−t2,T] (constant direction each):
    //   A + B = W
    //   A (T − t1/2) + B (t2/2) = D
    for (int it = 0; it < 60; ++it) {
        double lever = T - 0.5 * t1 - 0.5 * t2;
        if (lever <= 1e-6 * T) return false;
        Vec3 An = (D - W * (0.5 * t2)) / lever;
        Vec3 Bn = W - An;
        double m1  = m0 * std::exp(-An.length() / ve);
        double nt1 = burnTime(m0, An.length());
        double nt2 = burnTime(m1, Bn.length()) / decel_frac;
        bool done = std::abs(nt1 - t1) < 1e-4 * T + 1e-3 && std::abs(nt2 - t2) < 1e-4 * T + 1e-3;
        A = An; B = Bn;
        t1 = 0.5 * (t1 + nt1);       // damped: robust when the burns fill most of T
        t2 = 0.5 * (t2 + nt2);
        if (done) { t1 = nt1; t2 = nt2; break; }
    }
    return t1 + t2 <= T * 1.0001;
}

Vec3 perpendicularTowards(const Vec3& v, const Vec3& pref) {
    Vec3 vh = v.normalized();
    Vec3 u  = pref - vh * pref.dot(vh);
    if (u.length() < 1e-9 * std::max(1.0, pref.length())) {
        Vec3 alt = std::abs(vh.z) < 0.9 ? Vec3{0, 0, 1} : Vec3{1, 0, 0};
        u = alt - vh * alt.dot(vh);
    }
    return u.normalized();
}

} // namespace OrbitMath
