#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "imgui.h"

void SpaceRenderer::renderImGuiClock(double sim_t)
{
    ImGui::SetNextWindowPos({10.f, 10.f});
    ImGui::SetNextWindowBgAlpha(0.65f);
    ImGui::Begin("##clock", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMouseInputs);

    double days = sim_t / 86400.0;
    int    yr   = 2000 + (int)(days / 365.25);
    ImGui::TextColored({0.3f, 1.f, 0.5f, 1.f}, "ANDROMEDA");
    ImGui::Separator();
    ImGui::Text("J2000 + %.1f days  (~%d AD)", days, yr);
    ImGui::Text("Sim speed: 24x  (1 h real = 1 d sim)");
    ImGui::End();
}
