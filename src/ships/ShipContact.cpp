#include "ShipContact.hpp"
#include "math/route/Ephemeris.hpp"
#include "math/route/OrbitMath.hpp"
#include <cmath>

ShipContact ShipContact::circularOrbit(std::string name, int parent, double altitude_m,
                                       double inclination_rad, double t_ref, double since)
{
    const auto& b = Ephemeris::instance().body(parent);
    double r = b.radius + altitude_m;
    double v = std::sqrt(b.GM / r);
    // Ascending node along +x; tilt the orbit plane about x by the inclination.
    Vec3 r0{ r, 0.0, 0.0 };
    Vec3 v0{ 0.0, v * std::cos(inclination_rad), v * std::sin(inclination_rad) };
    WorldLine wl;
    wl.setRails(since, parent, r0, v0, t_ref);
    return ShipContact(std::move(name), std::move(wl));
}

Vec3 ShipContact::positionAt(double t) const {
    Vec3 p, v;
    m_history.state(t, p, v);
    return p;
}

Vec3 ShipContact::velocityAt(double t) const {
    Vec3 p, v;
    m_history.state(t, p, v);
    return v;
}

std::optional<ShipContact::Sighting> ShipContact::observedFrom(const Vec3& observer, double t) const {
    double t_emit;
    if (!m_history.retarded(observer, t, t_emit)) return std::nullopt;
    Sighting s;
    m_history.state(t_emit, s.pos, s.vel);
    s.t_emit = t_emit;
    s.delay  = t - t_emit;
    s.parent = m_history.parentAt(t_emit);
    return s;
}

ShipContact::Prediction ShipContact::predict(const Sighting& seen, double t) {
    const auto& eph = Ephemeris::instance();
    int D = eph.dominantChain(seen.pos, seen.t_emit).back();
    StateVector d0 = eph.state(D, seen.t_emit), d1 = eph.state(D, t);
    Vec3 r, v;
    OrbitMath::propagateKepler(seen.pos - d0.position, seen.vel - d0.velocity,
                               t - seen.t_emit, eph.body(D).GM, r, v);
    return { d1.position + r, d1.velocity + v };
}
