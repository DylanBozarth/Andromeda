#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "math/Constants.hpp"
#include "imgui.h"

void SpaceRenderer::renderImGuiShipStatus(double sim_t,
                                           const SolarSystem& sys,
                                           const Spacecraft& ship,
                                           const LightCone& observer)
{
    constexpr float PANEL_W      = 300.f;
    constexpr float PANEL_MARGIN =  10.f;
    float panel_x = (float)m_w - PANEL_W - PANEL_MARGIN;

    ImGui::SetNextWindowPos({panel_x, 10.f});
    ImGui::SetNextWindowSize({PANEL_W, 0.f});
    ImGui::SetNextWindowBgAlpha(0.65f);
    ImGui::Begin("##ship", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMouseInputs);

    ImGui::TextColored({1.0f, 0.08f, 0.55f, 1.f}, "%s", ship.name().c_str());
    ImGui::Separator();

    Vec3   earth_pos    = sys.getPosition("Earth", sim_t);
    double dist_earth_m = (ship.position() - earth_pos).length();
    ImGui::Text("Dist from Earth:  %.3f AU", dist_earth_m / Constants::AU);

    double spd_vs_earth = ship.speedRelativeTo("Earth", sim_t, sys);
    ImGui::Text("Speed vs Earth:   %.2f km/s", spd_vs_earth / 1000.0);
    double spd_vs_sun = ship.velocity().length();
    ImGui::Text("Speed vs Sun:     %.1f km/s (%.3f%% c)", spd_vs_sun / 1000.0,
                100.0 * spd_vs_sun / Constants::C);
    ImGui::Text("Engine:           %s",
                (m_autopilot && m_autopilot->phase() == RouteExecutor::Phase::Cruise)
                    ? m_autopilot->maneuverText() : "Idle");
    ImGui::Text("Propellant:       %.0f kg",   ship.propellantMass());

    ImGui::Spacing();
    ImGui::TextColored({0.8f, 0.8f, 0.4f, 1.f}, "Light delays from ship");
    ImGui::Separator();

    static const char* DELAY_TARGETS[] = {
        "Mercury","Venus","Earth","Mars","Jupiter","Saturn","Uranus","Neptune"
    };
    for (const char* name : DELAY_TARGETS) {
        try {
            ObservedState obs      = observer.observe(name, sim_t, sys);
            double        delay_min = obs.light_delay_s / 60.0;
            if (delay_min < 60.0)
                ImGui::Text("  %-8s  %.1f sim-min", name, delay_min);
            else
                ImGui::Text("  %-8s  %.1f sim-hr",  name, delay_min / 60.0);
        } catch (...) {}
    }
    ImGui::End();
}
