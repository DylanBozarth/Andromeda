#include "ShipContact.hpp"
#include "math/route/Ephemeris.hpp"
#include "math/route/OrbitMath.hpp"
#include "math/Constants.hpp"
#include <cmath>

ShipContact::ShipContact(std::string name, int parent, Vec3 r_rel, Vec3 v_rel, double t0)
    : m_name(std::move(name)), m_parent(parent), m_r0(r_rel), m_v0(v_rel), m_t0(t0) {}

ShipContact ShipContact::circularOrbit(std::string name, int parent, double altitude_m,
                                       double inclination_rad, double t0)
{
    const auto& b = Ephemeris::instance().body(parent);
    double r = b.radius + altitude_m;
    double v = std::sqrt(b.GM / r);
    // Ascending node along +x; tilt the orbit plane about x by the inclination.
    Vec3 r0{ r, 0.0, 0.0 };
    Vec3 v0{ 0.0, v * std::cos(inclination_rad), v * std::sin(inclination_rad) };
    return ShipContact(std::move(name), parent, r0, v0, t0);
}

double ShipContact::period() const {
    double mu = Ephemeris::instance().body(m_parent).GM;
    double energy = 0.5 * m_v0.lengthSquared() - mu / m_r0.length();
    if (energy >= 0.0) return 0.0;
    double a = -mu / (2.0 * energy);
    return Constants::TWO_PI * std::sqrt(a * a * a / mu);
}

Vec3 ShipContact::positionAt(double t) const {
    const auto& eph = Ephemeris::instance();
    Vec3 r, v;
    OrbitMath::propagateKepler(m_r0, m_v0, t - m_t0, eph.body(m_parent).GM, r, v);
    return eph.position(m_parent, t) + r;
}

Vec3 ShipContact::velocityAt(double t) const {
    const auto& eph = Ephemeris::instance();
    Vec3 r, v;
    OrbitMath::propagateKepler(m_r0, m_v0, t - m_t0, eph.body(m_parent).GM, r, v);
    return eph.state(m_parent, t).velocity + v;
}

ShipContact::Sighting ShipContact::observedFrom(const Vec3& observer, double t) const {
    // Solve t_emit + |pos(t_emit) − observer| / c = t.  Ship speeds are ≪ c,
    // so fixed-point iteration converges by a factor v/c per step.
    double t_emit = t;
    for (int i = 0; i < 8; ++i) {
        double d  = (positionAt(t_emit) - observer).length() / Constants::C;
        double nt = t - d;
        if (std::abs(nt - t_emit) < 1e-4) { t_emit = nt; break; }
        t_emit = nt;
    }
    Sighting s;
    s.pos    = positionAt(t_emit);
    s.vel    = velocityAt(t_emit);
    s.t_emit = t_emit;
    s.delay  = t - t_emit;
    return s;
}
