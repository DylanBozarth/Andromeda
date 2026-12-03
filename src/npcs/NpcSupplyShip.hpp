#pragma once
#include "npcs/NpcSupply.hpp"
#include "ships/WorldLine.hpp"
#include "ships/ShipContact.hpp"
#include "math/route/RouteTypes.hpp"
#include <string>
#include <optional>

// An autonomous supply ship that runs between NPC bases.
// Carries cargo from a surplus base to a needy base.
//
// Lifecycle:
//   1. Spawned by NpcManager with a route from origin → destination base
//   2. Travels on a pre-planned route (RoutePlan)
//   3. On arrival, unloads cargo at destination, finds new route
//   4. Repeats until destroyed or decommissioned

class NpcSupplyShip : public ShipContact {
public:
    NpcSupplyShip(std::string name, WorldLine history,
                  int originBaseIdx, int destBaseIdx)
        : ShipContact(std::move(name), std::move(history)),
          m_originBaseIdx(originBaseIdx), m_destBaseIdx(destBaseIdx) {}

    // Route indices into NpcManager's base list
    int  originBase() const { return m_originBaseIdx; }
    void setOriginBase(int i) { m_originBaseIdx = i; }
    int  destBase()   const { return m_destBaseIdx; }
    void setDestBase(int i)  { m_destBaseIdx = i; }

    // Cargo manifest: how much of each supply type this ship is carrying (kg)
    double cargo(SupplyType t) const { return m_cargo[(size_t)t]; }
    void   setCargo(SupplyType t, double v) { m_cargo[(size_t)t] = v; }

    // Total cargo mass
    double totalCargo() const {
        double total = 0.0;
        for (int i = 0; i < 5; ++i) total += m_cargo[i];
        return total;
    }

    // Max cargo capacity (kg)
    double cargoCapacity() const { return m_cargoCapacity; }
    void   setCargoCapacity(double v) { m_cargoCapacity = v; }

    // Current route plan (empty when between runs)
    const RoutePlan* route() const { return m_route.get(); }
    void setRoute(std::unique_ptr<RoutePlan> r) { m_route = std::move(r); }

    // Phase: where the ship is in its delivery cycle
    enum class Phase { EnRoute, Unloading, Searching, Idle }
    { Phase::Idle };
    Phase phase() const { return m_phase; }
    void  setPhase(Phase p) { m_phase = p; }

    // Time when the ship will arrive at its destination (sim time)
    std::optional<double> arrivalTime() const { return m_arrivalTime; }
    void setArrivalTime(double t) { m_arrivalTime = t; }

private:
    int  m_originBaseIdx;
    int  m_destBaseIdx;
    double m_cargo[5]{};           // current cargo per supply type
    double m_cargoCapacity = 50000.0; // 50 tonnes max cargo
    std::unique_ptr<RoutePlan> m_route;
    Phase  m_phase;
    std::optional<double> m_arrivalTime;
};
