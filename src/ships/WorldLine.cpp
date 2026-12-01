#include "WorldLine.hpp"
#include "math/route/Ephemeris.hpp"
#include "math/route/OrbitMath.hpp"
#include "math/Constants.hpp"
#include <algorithm>
#include <cmath>

void WorldLine::truncateFrom(double t) {
    while (!m_segs.empty() && m_segs.back().t_begin >= t) m_segs.pop_back();
    if (!m_segs.empty() && m_segs.back().parent < 0) {
        // Keep the recorded path up to t (plus one sample past it so the
        // spline still spans t).
        auto& s = m_segs.back().samples;
        auto it = std::upper_bound(s.begin(), s.end(), t,
                                   [](double v, const TrajSample& x) { return v < x.t; });
        if (it != s.end()) s.erase(it + 1 < s.end() ? it + 1 : s.end(), s.end());
    }
    m_end = std::numeric_limits<double>::infinity();
}

void WorldLine::setRails(double t_begin, int parent, const Vec3& r_rel, const Vec3& v_rel, double t_ref) {
    truncateFrom(t_begin);
    Segment s;
    s.t_begin = t_begin;
    s.parent  = parent;
    s.r_ref   = r_rel;
    s.v_ref   = v_rel;
    s.t_ref   = t_ref;
    m_segs.push_back(std::move(s));
}

void WorldLine::setSamples(const std::vector<TrajSample>& samples) {
    if (samples.size() < 2) return;
    truncateFrom(samples.front().t);
    Segment s;
    s.t_begin = samples.front().t;
    s.samples = samples;
    m_segs.push_back(std::move(s));
}

void WorldLine::endAt(double t) {
    truncateFrom(t);
    m_end = t;
}

const WorldLine::Segment* WorldLine::segmentAt(double t) const {
    if (!existsAt(t)) return nullptr;
    // Last segment that has begun by t (few segments: linear scan is fine).
    const Segment* s = &m_segs.front();
    for (const auto& seg : m_segs) {
        if (seg.t_begin <= t) s = &seg;
        else break;
    }
    return s;
}

bool WorldLine::state(double t, Vec3& pos, Vec3& vel) const {
    const Segment* s = segmentAt(t);
    if (!s) return false;
    const auto& eph = Ephemeris::instance();

    if (s->parent >= 0) {
        Vec3 r, v;
        OrbitMath::propagateKepler(s->r_ref, s->v_ref, t - s->t_ref, eph.body(s->parent).GM, r, v);
        StateVector ps = eph.state(s->parent, t);
        pos = ps.position + r;
        vel = ps.velocity + v;
        return true;
    }

    const auto& smp = s->samples;
    if (t <= smp.front().t) { pos = smp.front().pos; vel = smp.front().vel; return true; }
    if (t >= smp.back().t) {
        // Past the recorded path with nothing after it: coast in a straight line.
        pos = smp.back().pos + smp.back().vel * (t - smp.back().t);
        vel = smp.back().vel;
        return true;
    }
    auto it = std::upper_bound(smp.begin(), smp.end(), t,
                               [](double v, const TrajSample& x) { return v < x.t; });
    const TrajSample& a = *(it - 1);
    const TrajSample& b = *it;
    double h = b.t - a.t;
    if (h <= 0.0) { pos = b.pos; vel = b.vel; return true; }
    // Cubic Hermite on position, with the recorded velocities as tangents.
    double u = (t - a.t) / h, u2 = u * u, u3 = u2 * u;
    double h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u;
    double h01 = -2 * u3 + 3 * u2,    h11 = u3 - u2;
    pos = a.pos * h00 + a.vel * (h10 * h) + b.pos * h01 + b.vel * (h11 * h);
    double d00 = (6 * u2 - 6 * u) / h, d10 = 3 * u2 - 4 * u + 1;
    double d01 = (-6 * u2 + 6 * u) / h, d11 = 3 * u2 - 2 * u;
    vel = a.pos * d00 + a.vel * d10 + b.pos * d01 + b.vel * d11;
    return true;
}

int WorldLine::parentAt(double t) const {
    const Segment* s = segmentAt(t);
    return s ? s->parent : -1;
}

double WorldLine::periodAt(double t) const {
    const Segment* s = segmentAt(t);
    if (!s || s->parent < 0) return 0.0;
    double mu = Ephemeris::instance().body(s->parent).GM;
    double energy = 0.5 * s->v_ref.lengthSquared() - mu / s->r_ref.length();
    if (energy >= 0.0 || mu <= 0.0) return 0.0;
    double a = -mu / (2.0 * energy);
    return Constants::TWO_PI * std::sqrt(a * a * a / mu);
}

bool WorldLine::retarded(const Vec3& observer, double t_now, double& t_emit) const {
    if (m_segs.empty()) return false;
    // g(te) = te + |x(te) − observer|/c − t_now rises monotonically (ships are
    // slower than light), so the root is bracketed by [first light, t_now].
    // Nothing in the solar system is more than a few light-days away; a ship
    // that has "always" existed is searched that far back.
    constexpr double MAX_LOOKBACK = 30.0 * 86400.0;
    double lo = std::max(begin(), t_now - MAX_LOOKBACK);
    double hi = std::min(t_now, std::nextafter(m_end, -INFINITY));
    if (hi < lo) return false;

    auto g = [&](double te, double& d) -> double {
        Vec3 p, v;
        if (!state(te, p, v)) return INFINITY;
        d = (p - observer).length() / Constants::C;
        return te + d - t_now;
    };
    double d;
    if (g(lo, d) > 0.0) return false;          // its earliest light hasn't arrived
    double ghi = g(hi, d);
    if (ghi < 0.0) return false;               // its last light has already gone past
    if (ghi == 0.0) { t_emit = hi; return true; }

    // Fixed-point (light-time) iteration, kept inside the bracket.
    double te = std::clamp(t_now - d, lo, hi);
    for (int i = 0; i < 60; ++i) {
        double gv = g(te, d);
        if (gv > 0.0) hi = te; else lo = te;
        double next = t_now - d;
        if (!(next > lo && next < hi)) next = 0.5 * (lo + hi);
        if (std::abs(next - te) < 1e-3 || hi - lo < 1e-3) { te = next; break; }
        te = next;
    }
    t_emit = te;
    return true;
}
