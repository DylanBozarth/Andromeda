#pragma once
#include "ships/WorldLine.hpp"
#include "math/Vec3.hpp"
#include <optional>
#include <string>

// Another ship in the world, as seen by the player.
//
// Its full history lives in a WorldLine (ground truth).  The player never
// sees where a ship IS, only where it WAS when the light now arriving left
// it — and nothing at all until the first light from the ship (or from its
// arrival somewhere) has had time to cross the distance.
class ShipContact {
public:
    ShipContact(std::string name, WorldLine history)
        : m_name(std::move(name)), m_history(std::move(history)) {}

    // A circular orbit of the given altitude and inclination (to the ecliptic)
    // about `parent` (Ephemeris index), phased so it crosses the ascending
    // node at t_ref.  The ship exists from `since` on (WorldLine::ALWAYS:
    // it has been there since before the game began).
    static ShipContact circularOrbit(std::string name, int parent, double altitude_m,
                                     double inclination_rad, double t_ref,
                                     double since = WorldLine::ALWAYS);

    const std::string& name()    const { return m_name; }
    WorldLine&         history()       { return m_history; }
    const WorldLine&   history() const { return m_history; }

    // Ground truth — not observable.  Callers check existsAt() first.
    bool existsAt(double t)   const { return m_history.existsAt(t); }
    Vec3 positionAt(double t) const;
    Vec3 velocityAt(double t) const;

    // What an observer at `observer` sees at sim time t, or nothing when no
    // light from the ship has reached it yet.
    struct Sighting {
        Vec3   pos;          // last known position (solar frame)
        Vec3   vel;
        double t_emit;       // when that light left the ship
        double delay;        // light travel time, s
        int    parent;       // body it was orbiting then (-1: in flight)
    };
    std::optional<Sighting> observedFrom(const Vec3& observer, double t) const;

    // Dead-reckoned guess of where a sighted ship is at time t, using only
    // the sighting: it is assumed to keep coasting on its current course
    // under the gravity of whatever dominated where it was seen (so an
    // orbiting ship keeps orbiting).  Imperfect by design: it can't know
    // about burns made since the light left.
    struct Prediction {
        Vec3 pos;
        Vec3 vel;
    };
    static Prediction predict(const Sighting& seen, double t);

private:
    std::string m_name;
    WorldLine   m_history;
};
