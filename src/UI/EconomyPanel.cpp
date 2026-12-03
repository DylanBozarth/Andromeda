#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "npcs/NpcManager.hpp"
#include "npcs/NpcSupply.hpp"
#include "npcs/NpcBase.hpp"
#include "npcs/NpcSupplyShip.hpp"
#include "imgui.h"
#include <imgui_internal.h>

void SpaceRenderer::renderImGuiEconomy(double sim_t)
{
    if (!m_npcManager) return;

    constexpr float PANEL_W = 280.f;
    constexpr float PANEL_MARGIN = 10.f;
    float panel_x = (float)m_w - PANEL_W - PANEL_MARGIN;

    ImGui::SetNextWindowPos({ panel_x, 420.f });
    ImGui::SetNextWindowSize({ PANEL_W, 0.f });
    ImGui::SetNextWindowBgAlpha(0.7f);
    ImGui::Begin("##economy", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNav);

    ImGui::TextColored({ 0.4f, 0.9f, 0.6f, 1.f }, "ECONOMY");
    ImGui::Separator();

    const auto& bases = m_npcManager->bases();
    if (bases.empty()) {
        ImGui::TextDisabled("No bases established");
        ImGui::End();
        return;
    }

    // ── Base status table ─────────────────────────────────────────────────
    for (const auto& base : bases) {
        // Base header with role colour
        float header_col[4];
        switch (base->role()) {
            case BaseRole::Mining:   header_col[0]=0.9f; header_col[1]=0.6f; header_col[2]=0.1f; header_col[3]=1.f; break;
            case BaseRole::Research: header_col[0]=0.3f; header_col[1]=0.6f; header_col[2]=1.0f; header_col[3]=1.f; break;
            case BaseRole::Trading:  header_col[0]=0.5f; header_col[1]=0.5f; header_col[2]=0.8f; header_col[3]=1.f; break;
            case BaseRole::Outpost:  header_col[0]=0.6f; header_col[1]=0.6f; header_col[2]=0.6f; header_col[3]=1.f; break;
        }

        ImGui::TextColored(header_col, "%s", base->name().c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("(%s, %s)", std::string(baseRoleName(base->role())).c_str(), base->planet().c_str());

        // Supply bars
        for (int i = 0; i < 5; ++i) {
            SupplyType t = static_cast<SupplyType>(i);
            double inv = base->inventory(t);
            double cap = base->capacity(t);
            double frac = cap > 0.0 ? inv / cap : 0.0;

            auto col = supplyColor(t);
            // Colour shift: red when low, normal when ok
            if (frac < 0.3f) { col[0] = 0.9f; col[1] = 0.2f; col[2] = 0.2f; }

            char label[32];
            std::snprintf(label, sizeof label, "  %s: %.0f/%.0f", supplyName(t).data(), inv, cap);

            ImGui::TextColored({ col[0], col[1], col[2], col[3] }, "%s", label);
            // Mini bar
            ImGui::SameLine();
            float bar_w = 80.f;
            ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled(pos, { pos.x + bar_w * frac, pos.y + 10.f },
                ImGui::GetColorU32({ col[0], col[1], col[2], 0.6f }));
            ImGui::GetWindowDrawList()->AddRect(pos, { pos.x + bar_w, pos.y + 10.f },
                ImGui::GetColorU32({ col[0], col[1], col[2], 0.3f }));
            ImGui::Dummy({ bar_w, 10.f });
        }
    }

    // ── Supply ships ──────────────────────────────────────────────────────
    ImGui::Separator();
    ImGui::TextColored({ 0.8f, 0.8f, 0.4f, 1.f }, "Supply Ships");

    const auto& ships = m_npcManager->supplyShips();
    if (ships.empty()) {
        ImGui::TextDisabled("No active supply runs");
    } else {
        for (const auto& ship : ships) {
            char phase_label[16] = "Idle";
            switch (ship->phase()) {
                case NpcSupplyShip::Phase::EnRoute:    std::strcpy(phase_label, "En route"); break;
                case NpcSupplyShip::Phase::Unloading:  std::strcpy(phase_label, "Unloading"); break;
                case NpcSupplyShip::Phase::Searching:  std::strcpy(phase_label, "Searching"); break;
                case NpcSupplyShip::Phase::Idle:       std::strcpy(phase_label, "Idle"); break;
            }

            const auto* fromBase = m_npcManager->base(ship->originBase());
            const auto* toBase = m_npcManager->base(ship->destBase());

            char line[128];
            std::snprintf(line, sizeof line, "%s  [%s]  cargo: %.0f kg",
                ship->name().c_str(), phase_label, ship->totalCargo());
            ImGui::Text("%s", line);

            if (fromBase && toBase) {
                ImGui::TextDisabled("  %s → %s", fromBase->name().c_str(), toBase->name().c_str());
            }
        }
    }

    // ── Market prices ─────────────────────────────────────────────────────
    ImGui::Separator();
    ImGui::TextColored({ 0.8f, 0.8f, 0.4f, 1.f }, "Market Prices");
    for (int i = 0; i < 5; ++i) {
        SupplyType t = static_cast<SupplyType>(i);
        auto col = supplyColor(t);
        double price = m_npcManager->marketPrice(t);
        char buf[64];
        std::snprintf(buf, sizeof buf, "  %-8s  %.1f credits", supplyName(t).data(), price);
        ImGui::TextColored({ col[0], col[1], col[2], col[3] }, "%s", buf);
    }

    ImGui::End();
}
