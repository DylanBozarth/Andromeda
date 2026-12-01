#pragma once
#include "math/Vec3.hpp"
#include "Solar-system-builder/physics/KeplerSolver.hpp"
#include <string_view>
#include <vector>

// Indexed, allocation-free view of every body in the solar system, built once
// from the static data tables.  The route planner hammers body positions
// hundreds of thousands of times; going through integer indices instead of
// SolarSystem's name lookups keeps that cheap.  Positions match SolarSystem
// exactly (same Kepler elements, same parent chaining).
//
// Thread-safe: the table is immutable after construction.

struct EphemBody {
    enum class Kind { Star, Planet, Moon, Asteroid };

    const char*            name;
    int                    parent;   // index of parent body, -1 for the Sun
    const OrbitalElements* el;       // nullptr for the Sun
    double                 GM;       // gravitational parameter used by the game's gravity model
    double                 radius;   // m
    double                 soi;      // patched-conic sphere of influence (0 = none)
    Kind                   kind;
};

class Ephemeris {
public:
    static const Ephemeris& instance();

    int  find(std::string_view name) const;   // -1 if unknown
    int  count() const { return (int)m_bodies.size(); }
    const EphemBody& body(int i) const { return m_bodies[(size_t)i]; }

    StateVector state(int i, double t) const;      // solar frame
    Vec3        position(int i, double t) const { return state(i, t).position; }

    // Root-first ancestry chain, e.g. Europa → {Sun, Jupiter, Europa}.
    std::vector<int> chain(int i) const;
    std::vector<int> children(int i) const;

    // Unit angular-momentum vector of body i's orbit about its parent.
    // The Sun returns ecliptic north.
    Vec3 orbitNormal(int i) const;

    // Bodies whose gravity the headless route simulator integrates: the Sun,
    // the planets and every moon massive enough to matter (GM > 1e11).
    const std::vector<int>& gravitySet() const { return m_gravity; }

    // Deepest nested sphere of influence that contains `pos` at time t,
    // root-first: {Sun}, {Sun, Earth}, {Sun, Earth, Moon}, …
    std::vector<int> dominantChain(const Vec3& pos, double t) const;

    // A body is "massive" when it has a gravity well worth orbiting.
    bool isMassive(int i) const { return m_bodies[(size_t)i].GM > 1e8 && m_bodies[(size_t)i].soi > 2.0 * m_bodies[(size_t)i].radius; }

    // Collision broad-phase.  Every body (asteroids and small moons
    // included) stays within a shell of heliocentric distance it can never
    // leave, padded by its radius; append to `out` each body whose shell
    // overlaps [r_lo, r_hi].
    void bodiesInShell(double r_lo, double r_hi, std::vector<int>& out) const;
    double shellMin(int i) const { return m_shell_lo[(size_t)i]; }
    double shellMax(int i) const { return m_shell_hi[(size_t)i]; }

    static constexpr int SUN = 0;

private:
    Ephemeris();
    std::vector<EphemBody> m_bodies;
    std::vector<int>       m_gravity;
    std::vector<double>    m_shell_lo, m_shell_hi;
};
