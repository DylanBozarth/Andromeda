#include "Ephemeris.hpp"
#include "OrbitMath.hpp"
#include "math/Constants.hpp"
#include "Solar-system-builder/data/PlanetaryData.hpp"
#include "Solar-system-builder/data/MoonData.hpp"
#include "Solar-system-builder/data/AsteroidData.hpp"
#include <cmath>

const Ephemeris& Ephemeris::instance() {
    static const Ephemeris eph;
    return eph;
}

Ephemeris::Ephemeris() {
    m_bodies.reserve(1 + PLANETS.size() + MOONS.size() + ASTEROIDS.size());
    m_bodies.push_back({ "Sun", -1, nullptr, Constants::GM_SUN, Constants::R_SUN,
                         1e30, EphemBody::Kind::Star });

    for (const auto& p : PLANETS) {
        double soi = OrbitMath::soiRadius(p.elements.a, p.GM, Constants::GM_SUN);
        m_bodies.push_back({ p.name, SUN, &p.elements, p.GM, p.radius, soi,
                             EphemBody::Kind::Planet });
    }

    for (const auto& m : MOONS) {
        int parent = find(m.parent);
        if (parent < 0) continue;
        double soi = OrbitMath::soiRadius(m.elements.a, m.GM, m_bodies[(size_t)parent].GM);
        m_bodies.push_back({ m.name, parent, &m.elements, m.GM, m.radius, soi,
                             EphemBody::Kind::Moon });
    }

    // Asteroids carry no gravity in the game's physics (GM = 0 in
    // SolarSystem::getAllStates), so they get no SOI either: the ship can only
    // station-keep beside them, never orbit.
    for (const auto& a : ASTEROIDS) {
        m_bodies.push_back({ a.name, SUN, &a.elements, 0.0, a.radius, 0.0,
                             EphemBody::Kind::Asteroid });
    }

    for (int i = 0; i < count(); ++i) {
        const auto& b = m_bodies[(size_t)i];
        if (b.kind == EphemBody::Kind::Star || b.kind == EphemBody::Kind::Planet ||
            (b.kind == EphemBody::Kind::Moon && b.GM > 1e11))
            m_gravity.push_back(i);
    }
}

int Ephemeris::find(std::string_view name) const {
    for (int i = 0; i < count(); ++i)
        if (name == m_bodies[(size_t)i].name) return i;
    return -1;
}

StateVector Ephemeris::state(int i, double t) const {
    const auto& b = m_bodies[(size_t)i];
    if (b.parent < 0) return { Vec3{}, Vec3{} };
    StateVector local = KeplerSolver::solve(*b.el, t);
    if (b.parent == SUN) return local;
    StateVector ps = state(b.parent, t);
    return { ps.position + local.position, ps.velocity + local.velocity };
}

std::vector<int> Ephemeris::chain(int i) const {
    std::vector<int> c;
    for (int k = i; k >= 0; k = m_bodies[(size_t)k].parent) c.insert(c.begin(), k);
    return c;
}

std::vector<int> Ephemeris::children(int i) const {
    std::vector<int> c;
    for (int k = 0; k < count(); ++k)
        if (m_bodies[(size_t)k].parent == i) c.push_back(k);
    return c;
}

Vec3 Ephemeris::orbitNormal(int i) const {
    const auto& b = m_bodies[(size_t)i];
    if (!b.el) return { 0.0, 0.0, 1.0 };
    double si = std::sin(b.el->i), ci = std::cos(b.el->i);
    return { si * std::sin(b.el->Omega), -si * std::cos(b.el->Omega), ci };
}

std::vector<int> Ephemeris::dominantChain(const Vec3& pos, double t) const {
    std::vector<int> c{ SUN };
    int current = SUN;
    for (;;) {
        int next = -1;
        for (int k = 0; k < count(); ++k) {
            const auto& b = m_bodies[(size_t)k];
            if (b.parent != current || !isMassive(k)) continue;
            if ((pos - position(k, t)).lengthSquared() < b.soi * b.soi) { next = k; break; }
        }
        if (next < 0) break;
        c.push_back(next);
        current = next;
    }
    return c;
}
