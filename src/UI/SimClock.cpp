#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "math/Constants.hpp"
#include "math/route/RouteTypes.hpp"
#include "imgui.h"

void SpaceRenderer::renderImGuiClock(double sim_t)
{
    ImGui::SetNextWindowPos({10.f, 10.f});
    ImGui::SetNextWindowBgAlpha(0.65f);
    ImGui::Begin("##clock", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMouseInputs);

    ImGui::TextColored({0.3f, 1.f, 0.5f, 1.f}, "ANDROMEDA");
    ImGui::Separator();
    ImGui::Text("%s   (J2000 + %.1f d)", formatCalendarDate(sim_t).c_str(), sim_t / 86400.0);
    ImGui::Text("Sim speed: %.0f x  (1 min real = %.1f d sim)",
                Constants::SIM_SPEED, Constants::SIM_SPEED * 60.0 / 86400.0);
    ImGui::End();
}
