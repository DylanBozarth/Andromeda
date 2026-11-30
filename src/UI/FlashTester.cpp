#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "Solar-system-builder/renderer/Colors.hpp"
#include "imgui.h"
#include <glm/glm.hpp>

void SpaceRenderer::renderImGuiFlashTester(double sim_t,
                                            const SolarSystem& sys,
                                            const Spacecraft& ship)
{
    ImGui::SetNextWindowPos({(float)m_w - 310.f, 220.f}, ImGuiCond_Once);
    ImGui::SetNextWindowSize({300.f, 0.f}, ImGuiCond_Once);
    ImGui::SetNextWindowBgAlpha(0.72f);
    ImGui::Begin("Light Flash Test", nullptr,
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav);

    ImGui::TextColored({0.9f, 0.9f, 0.3f, 1.f}, "Trigger a flash at a planet.");
    ImGui::TextDisabled("Glow appears when wavefront reaches ship.");
    ImGui::Separator();
    ImGui::Spacing();

    static const char* PLANET_NAMES[] = {
        "Mercury","Venus","Earth","Mars","Jupiter","Saturn","Uranus","Neptune"
    };
    for (int i = 0; i < 8; ++i) {
        const BodyVisual* bv = findBodyVisual(PLANET_NAMES[i]);
        if (bv) ImGui::PushStyleColor(ImGuiCol_Button,
                     ImVec4(bv->color.r*0.7f, bv->color.g*0.7f, bv->color.b*0.7f, 1.f));
        if (ImGui::Button(PLANET_NAMES[i], {64.f, 0.f}))
            triggerFlash(PLANET_NAMES[i], sim_t, sys, ship);
        if (bv) ImGui::PopStyleColor();
        if ((i+1) % 4 != 0) ImGui::SameLine();
    }

    ImGui::Spacing();
    ImGui::Separator();

    bool  any      = false;
    float real_now = (float)glfwGetTime();
    for (const auto& f : m_flashes) {
        any = true;
        const BodyVisual* bv  = findBodyVisual(f.planet_name);
        glm::vec3         col = bv ? bv->color : glm::vec3(1.f);

        if (!f.arrived) {
            double remaining_min = (f.t_arrive - sim_t) / 60.0;
            ImGui::TextColored({col.r, col.g, col.b, 1.f}, "  %s", f.planet_name.c_str());
            ImGui::SameLine();
            if (remaining_min < 60.0)
                ImGui::Text("\xe2\x80\x94 arrives in %.1f sim-min", remaining_min);
            else
                ImGui::Text("\xe2\x80\x94 arrives in %.1f sim-hr", remaining_min / 60.0);
        } else {
            float age = real_now - f.real_arrive;
            if (age <= 4.0f) {
                ImGui::TextColored({0.3f, 1.f, 0.5f, 1.f},
                                   "  \xe2\x9c\x93 %s", f.planet_name.c_str());
                ImGui::SameLine();
                double delay_min = (f.t_arrive - f.t_emitted) / 60.0;
                if (delay_min < 60.0)
                    ImGui::Text("\xe2\x80\x94 %.1f sim-min delay", delay_min);
                else
                    ImGui::Text("\xe2\x80\x94 %.1f sim-hr delay",  delay_min / 60.0);
            }
        }
    }
    if (!any) ImGui::TextDisabled("  No active flashes.");

    ImGui::End();
}
