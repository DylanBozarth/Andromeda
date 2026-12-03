#include "npcs/NpcBase.hpp"
#include <algorithm>
#include <cmath>

void NpcBase::tick(double dt) {
    for (int i = 0; i < 5; ++i) {
        SupplyType t = static_cast<SupplyType>(i);
        // Produce
        if (m_rates.production[i] > 0.0) {
            m_inventory[i] += m_rates.production[i] * dt;
            m_inventory[i] = std::min(m_inventory[i], m_capacity[i]);
        }
        // Consume
        if (m_rates.consumption[i] > 0.0) {
            m_inventory[i] -= m_rates.consumption[i] * dt;
            m_inventory[i] = std::max(m_inventory[i], 0.0);
        }
    }
}

bool NpcBase::needs(SupplyType t) const {
    return m_inventory[(size_t)t] < m_capacity[(size_t)t] * 0.3;
}

bool NpcBase::hasSurplus(SupplyType t) const {
    return m_inventory[(size_t)t] > m_capacity[(size_t)t] * 0.7;
}

double NpcBase::totalDeficit() const {
    double deficit = 0.0;
    for (int i = 0; i < 5; ++i) {
        if (m_rates.consumption[i] > 0.0) {
            double threshold = m_capacity[i] * 0.3;
            if (m_inventory[i] < threshold) {
                deficit += (threshold - m_inventory[i]) / std::max(m_capacity[i], 1.0);
            }
        }
    }
    return deficit;
}
