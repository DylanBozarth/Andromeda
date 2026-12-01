#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "Player-ship/zones/Zone.hpp"
#include "Solar-system-builder/belts/BeltZone.hpp"
#include "imgui.h"
#include <cmath>

// ── SpaceRenderer::renderImGuiViewSwitcher ────────────────────────────────────
// Renders the view-mode pill ("Standard" / "Navigation"), the Zone indicator
// below it, and the status text pill below that.  All three are centred at the
// top of the screen and positioned relative to one another.

void SpaceRenderer::renderImGuiViewSwitcher(double sim_t,
                                             const SolarSystem& sys,
                                             const Spacecraft& ship)
{
    static float s_views_w  = 240.f;
    static float s_views_h  =  36.f;
    static float s_zone_w   = 200.f;
    static float s_zone_h   =  28.f;
    static float s_status_w = 200.f;

    float screen_w = ImGui::GetIO().DisplaySize.x;
    float views_x  = std::max(10.f, screen_w * 0.5f - s_views_w * 0.5f);

    ImGui::SetNextWindowPos({views_x, 10.f});
    ImGui::SetNextWindowBgAlpha(0.70f);
    ImGui::Begin("##views", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNav);

    ImGui::TextColored({0.6f, 0.6f, 0.6f, 1.f}, "VIEW");
    ImGui::SameLine();

    bool std_active = (m_view == ViewMode::Standard);
    if (std_active)
        ImGui::PushStyleColor(ImGuiCol_Button, {0.15f, 0.55f, 0.25f, 1.f});
    if (ImGui::Button("Standard"))
        m_view = ViewMode::Standard;
    if (std_active)
        ImGui::PopStyleColor();

    ImGui::SameLine();

    bool nav_active = (m_view == ViewMode::Navigation);
    if (nav_active)
        ImGui::PushStyleColor(ImGuiCol_Button, {0.15f, 0.45f, 0.65f, 1.f});
    if (ImGui::Button("Navigation"))
        m_view = ViewMode::Navigation;
    if (nav_active)
        ImGui::PopStyleColor();

    ImGui::SameLine();

    bool tac_active = (m_view == ViewMode::Tactical);
    if (tac_active)
        ImGui::PushStyleColor(ImGuiCol_Button, {0.55f, 0.30f, 0.12f, 1.f});
    if (ImGui::Button("Tactical View"))
        m_view = ViewMode::Tactical;
    if (tac_active)
        ImGui::PopStyleColor();

    s_views_w = ImGui::GetWindowWidth();
    s_views_h = ImGui::GetWindowHeight();
    ImGui::End();

    // Zone indicator: same horizontal centre, directly below views bar.
    float zone_x = std::max(10.f, screen_w * 0.5f - s_zone_w * 0.5f);
    float zone_y = 10.f + s_views_h + 4.f;

    auto planet_states = sys.getPlanetStates(sim_t);
    auto zone = findZone(ship.position(), planet_states);

    ImGui::SetNextWindowPos({zone_x, zone_y});
    ImGui::SetNextWindowBgAlpha(0.60f);
    ImGui::Begin("##zone", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMouseInputs);
    if (zone) {
        ImGui::TextColored({0.9f, 0.7f, 0.2f, 1.f},
                           "Zone: %s system", (*zone)->planet_name);
    } else if (inBeltZone(ship.position())) {
        ImGui::TextColored({0.9f, 0.75f, 0.5f, 1.f}, "Zone: Asteroid Belt");
    } else {
        ImGui::TextColored({0.5f, 0.7f, 1.0f, 1.f}, "Zone: The Void");
    }
    s_zone_w = ImGui::GetWindowWidth();
    s_zone_h = ImGui::GetWindowHeight();
    ImGui::End();

    if (!m_status_text.empty()) {
        float status_x = std::max(10.f, screen_w * 0.5f - s_status_w * 0.5f);
        float status_y = zone_y + s_zone_h + 4.f;
        ImGui::SetNextWindowPos({status_x, status_y});
        ImGui::SetNextWindowBgAlpha(0.60f);
        ImGui::Begin("##status", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMouseInputs);
        ImGui::TextColored({0.6f, 0.6f, 0.6f, 1.f}, "STATUS");
        ImGui::SameLine();
        ImGui::TextColored({0.5f, 0.9f, 1.0f, 1.f}, "%s", m_status_text.c_str());
        s_status_w = ImGui::GetWindowWidth();
        ImGui::End();
    }
}
