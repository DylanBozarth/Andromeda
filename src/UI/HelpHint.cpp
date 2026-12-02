#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "imgui.h"

void SpaceRenderer::renderImGuiHelp()
{
    ImGui::SetNextWindowPos({10.f, (float)m_h - 65.f});
    ImGui::SetNextWindowBgAlpha(0.50f);
    ImGui::Begin("##help", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMouseInputs);
    ImGui::Text("Left-drag: free-look   Scroll: zoom   (camera follows ship, stays free while rotating)");
    ImGui::End();
}
