#pragma once
#include "npcs/NpcBase.hpp"
#include "npcs/NpcSupplyShip.hpp"
#include "Solar-system-builder/simulation/SolarSystem.hpp"
#include "math/route/Ephemeris.hpp"
#include "math/route/RoutePlanner.hpp"
#include "ships/ShipContact.hpp"
#include <vector>
#include <memory>
#include <string>

// Central manager for all NPC activity.
// Owns bases, supply ships, and the economy.
// Updated each frame from main.cpp.
//
// Design: bases autonomously produce/consume supplies. When a base has
// surplus and another has deficit, the manager spawns supply ships to
// bridge the gap. Supply ships run pre-planned routes and reload when
// they arrive.

class NpcManager {
public:
    NpcManager();

    // Initialise the NPC world: create default bases on each planet.
    // Call once at startup after SolarSystem is ready.
    void init(const SolarSystem& sys, double t0);

    // Tick all bases and supply ships forward by dt sim seconds.
    // Handles production, consumption, ship routing, and cargo transfer.
    void tick(double dt, double sim_t, const SolarSystem& sys);

    // Accessors
    const std::vector<std::unique_ptr<NpcBase>>& bases() const { return m_bases; }
    const std::vector<std::unique_ptr<NpcSupplyShip>>& supplyShips() const { return m_supplyShips; }
    std::vector<ShipContact>& visibleContacts() { return m_visibleContacts; }

    // Find a base by index
    const NpcBase* base(int i) const {
        return (i >= 0 && i < (int)m_bases.size()) ? m_bases[(size_t)i].get() : nullptr;
    }

    // Get or create a supply route between two bases.
    // Returns the route plan, or nullptr if not yet planned.
    const RoutePlan* getRoute(int fromIdx, int toIdx) const;

    // Average market price for a supply type across all bases (higher = scarcer).
    double marketPrice(SupplyType t) const;

private:
    std::vector<std::unique_ptr<NpcBase>>       m_bases;
    std::vector<std::unique_ptr<NpcSupplyShip>> m_supplyShips;
    std::vector<ShipContact>                     m_visibleContacts; // for LightCone observation

    // Route cache keyed by (fromIdx << 8) | toIdx
    struct RouteEntry {
        int    key = 0;              // (fromIdx << 8) | toIdx
        std::unique_ptr<RoutePlan> plan;
        double validUntil = 0;       // sim time when this route expires
    };
    std::vector<RouteEntry> m_routeCache;

    // Plan a route between two bases if needed
    void ensureRoute(int fromIdx, int toIdx, double sim_t, const SolarSystem& sys);

    // Find a surplus→deficit pair and dispatch a supply ship
    void dispatchSupplyRun(double sim_t, const SolarSystem& sys);

    // Handle a supply ship arriving at its destination
    void handleArrival(NpcSupplyShip& ship, double sim_t);

    // Update visible contacts from supply ships (light-lagged)
    void updateVisibleContacts(double sim_t, const Vec3& observerPos);

    // Counter to limit dispatch frequency (once every N ticks)
    int m_dispatchCooldown = 0;
    static constexpr int DISPATCH_INTERVAL = 300; // ~5 sim minutes at 144×
};
