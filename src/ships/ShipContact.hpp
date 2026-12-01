#pragma once
#include "math/Vec3.hpp"
#include <string>

// Another ship in the world, as seen by the player.
//
// For now NPC ships fly fixed two-body orbits about a body ("on rails"), so
// their state at any past moment is exact — which is what light-lag needs:
// the player never sees where a ship IS, only where it WAS when the light
// now arriving left it.  (Ships that manoeuvre will need a recorded history
// instead; positionAt() is the only thing that would change.)
class ShipContact {
public:
    // State relative to `parent` (Ephemeris index) at sim time t0.
    ShipContact(std::string name, int parent, Vec3 r_rel, Vec3 v_rel, double t0);

    // Circular orbit of the given altitude and inclination (to the ecliptic)
    // about `parent`, starting at sim time t0.
    static ShipContact circularOrbit(std::string name, int parent, double altitude_m,
                                     double inclination_rad, double t0);

    const std::string& name()   const { return m_name; }
    int                parent() const { return m_parent; }
    double             period() const;            // s (0 if not a closed orbit)

    // True state (solar frame) at sim time t — "ground truth", not observable.
    Vec3 positionAt(double t) const;
    Vec3 velocityAt(double t) const;

    // What an observer at `observer` sees at sim time t: the state at the
    // moment the arriving light left the ship.
    struct Sighting {
        Vec3   pos;          // last known position (solar frame)
        Vec3   vel;
        double t_emit;       // when that light left the ship
        double delay;        // light travel time, s
    };
    Sighting observedFrom(const Vec3& observer, double t) const;

private:
    std::string m_name;
    int    m_parent;
    Vec3   m_r0, m_v0;       // relative to parent at m_t0
    double m_t0;
};
