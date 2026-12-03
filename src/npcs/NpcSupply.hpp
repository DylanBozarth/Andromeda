#pragma once
#include <string_view>
#include <array>

// Resource types that flow through the NPC economy.
// Each has a name, a default production rate (kg/s at a base),
// and a default consumption rate (kg/s at a base).
enum class SupplyType : int {
    Fuel = 0,
    Food = 1,
    Parts = 2,
    Science = 3,
    Water = 4,
    COUNT = 5
};

inline std::string_view supplyName(SupplyType t) {
    static constexpr std::array<const char*, 5> NAMES = {
        "Fuel", "Food", "Parts", "Science", "Water"
    };
    return NAMES[(size_t)t];
}

// UI colour for each supply (ImGui 0..1 RGBA)
inline std::array<float, 4> supplyColor(SupplyType t) {
    static constexpr std::array<std::array<float, 4>, 5> COLORS = {
        { {0.9f, 0.6f, 0.1f, 1.0f},  // Fuel — amber
          {0.2f, 0.8f, 0.3f, 1.0f},  // Food — green
          {0.5f, 0.5f, 0.8f, 1.0f},  // Parts — steel blue
          {0.3f, 0.6f, 1.0f, 1.0f},  // Science — cyan
          {0.2f, 0.5f, 0.9f, 1.0f} }, // Water — deep blue
    };
    return COLORS[(size_t)t];
}

// Per-base production and consumption rates (kg/s at 144× sim speed).
// Production varies by planet (mining world vs research station).
// Consumption is fairly uniform (crew needs food/water, all need fuel/parts).
struct SupplyRates {
    double production[5] = {};  // kg/s produced per tick
    double consumption[5] = {}; // kg/s consumed per tick
};