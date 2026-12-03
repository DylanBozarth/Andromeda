#pragma once
#include "npcs/NpcSupply.hpp"
#include "math/Vec3.hpp"
#include <string>

// A planetary base: produces and consumes supplies, can host ships.
// Each base is tied to a specific body (planet or moon) in the solar system.
//
// Base specialisations:
//   — Mining base: high Fuel, Parts production; moderate consumption
//   — Research base: high Science production; needs Food, Water
//   — Trading hub: balanced production, acts as relay for supply ships
//   — Outpost: low production, high consumption (needs resupply)

enum class BaseRole : int { Mining, Research, Trading, Outpost };

inline std::string_view baseRoleName(BaseRole r) {
    static constexpr std::array<const char*, 4> NAMES = {
        "Mining", "Research", "Trading", "Outpost"
    };
    return NAMES[(size_t)r];
}

// Default supply rates for each role (kg/s at SIM_SPEED = 144).
inline SupplyRates roleSupplyRates(BaseRole role) {
    SupplyRates r{};
    switch (role) {
        case BaseRole::Mining:
            r.production[(int)SupplyType::Fuel]  =  8.0;  // refueling station
            r.production[(int)SupplyType::Parts] =  5.0;  // mining operations
            r.consumption[(int)SupplyType::Food] =  2.0;
            r.consumption[(int)SupplyType::Water] = 2.0;
            break;
        case BaseRole::Research:
            r.production[(int)SupplyType::Science] = 10.0; // research output
            r.production[(int)SupplyType::Food]    =  3.0; // hydroponics
            r.consumption[(int)SupplyType::Fuel]   =  2.0;
            r.consumption[(int)SupplyType::Water]  =  4.0;
            r.consumption[(int)SupplyType::Parts]  =  1.0;
            break;
        case BaseRole::Trading:
            r.production[(int)SupplyType::Fuel]    =  4.0;
            r.production[(int)SupplyType::Food]    =  4.0;
            r.production[(int)SupplyType::Parts]   =  3.0;
            r.production[(int)SupplyType::Water]   =  3.0;
            r.production[(int)SupplyType::Science] =  1.0;
            r.consumption[(int)SupplyType::Fuel]   =  1.0;
            r.consumption[(int)SupplyType::Food]   =  2.0;
            r.consumption[(int)SupplyType::Water]  =  2.0;
            break;
        case BaseRole::Outpost:
            r.production[(int)SupplyType::Science] =  2.0; // minimal research
            r.consumption[(int)SupplyType::Fuel]   =  3.0;
            r.consumption[(int)SupplyType::Food]   =  3.0;
            r.consumption[(int)SupplyType::Water]  =  3.0;
            r.consumption[(int)SupplyType::Parts]  =  2.0;
            break;
    }
    return r;
}

class NpcBase {
public:
    NpcBase(std::string name, std::string planet, BaseRole role)
        : m_name(std::move(name)), m_planet(std::move(planet)),
          m_role(role), m_rates(roleSupplyRates(role)) {}

    // Identifyers
    const std::string& name()   const { return m_name; }
    const std::string& planet() const { return m_planet; }
    BaseRole           role()   const { return m_role; }

    // Inventory: current stock of each supply (kg)
    double inventory(SupplyType t) const { return m_inventory[(size_t)t]; }
    void   setInventory(SupplyType t, double v) { m_inventory[(size_t)t] = v; }

    // Max storage capacity per supply type (kg)
    double capacity(SupplyType t) const { return m_capacity[(size_t)t]; }
    void   setCapacity(SupplyType t, double v) { m_capacity[(size_t)t] = v; }

    // Production and consumption rates (kg/s)
    double production(SupplyType t) const { return m_rates.production[(size_t)t]; }
    double consumption(SupplyType t) const { return m_rates.consumption[(size_t)t]; }

    // Tick the base forward by dt seconds of sim time.
    // Produces and consumes supplies, clamped to [0, capacity].
    void tick(double dt);

    // Check if this base needs a particular supply (inventory < 30% capacity).
    bool needs(SupplyType t) const;
    // Check if this base has surplus of a supply (inventory > 70% capacity).
    bool hasSurplus(SupplyType t) const;

    // Total deficit across all supplies (sum of needs weighted by urgency).
    double totalDeficit() const;

private:
    std::string m_name;
    std::string m_planet;
    BaseRole    m_role;
    SupplyRates m_rates;
    double      m_inventory[5]{};   // current stock per supply type
    double      m_capacity[5]{};    // max storage per supply type
};