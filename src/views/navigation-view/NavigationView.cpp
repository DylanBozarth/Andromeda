#include "NavigationView.hpp"
#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "Solar-system-builder/renderer/Colors.hpp"
#include "Solar-system-builder/data/MoonData.hpp"
#include "Solar-system-builder/belts/BeltData.hpp"
#include "math/Constants.hpp"
#include "math/route/Ephemeris.hpp"
#include "imgui.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <string_view>
#include <vector>
#include <algorithm>

// ── Helpers ───────────────────────────────────────────────────────────────────

// Map a moon's planet-centric position to illustrative system-view space.
// Uses log-scale compression so inner and outer moons are both legible.
// Preserves the full 3D direction (inclination maps to scene Y) so moons
// are not forced onto a flat plane.
// sim frame: X/Y ecliptic plane, Z ecliptic north → scene: X right, Y up, Z forward
glm::vec3 systemMoonPos(float a_moon_m, float a_max_m, Vec3 moon_local)
{
    float a_ref  = a_max_m * 0.008f;
    float denom  = std::log(1.f + a_max_m / a_ref);
    float num    = std::log(1.f + a_moon_m / a_ref);
    float illust = 3.f + 17.f * num / denom;
    double len = std::sqrt(moon_local.x*moon_local.x +
                           moon_local.y*moon_local.y +
                           moon_local.z*moon_local.z);
    if (len < 1.0) len = 1.0;
    return {
        illust * (float)(moon_local.x / len),   // ecliptic X → scene X
        illust * (float)(moon_local.z / len),   // ecliptic Z (north) → scene Y
        illust * (float)(moon_local.y / len)    // ecliptic Y → scene Z
    };
}

float systemMaxMoonA(std::string_view planet)
{
    float a_max_m = 1.f;
    for (const auto& m : MOONS)
        if (std::string_view(m.parent) == planet)
            a_max_m = std::max(a_max_m, (float)m.elements.a);
    return a_max_m;
}

// Visual radius for a moon body in system-view scene units.
// Ganymede (r=2.634e6 m) → 0.35; minimum 0.04 so tiny moons remain clickable.
static float moonVisRadius(double radius_m)
{
    return std::max(0.04f, std::min(0.35f, (float)(radius_m / 2.634e6) * 0.35f));
}

// ── Position helpers ──────────────────────────────────────────────────────────

glm::vec3 solarBodyPos(const char* name, glm::vec3 au_pos) {
    for (const auto& d : SOLAR_ILLUST) {
        if (std::string_view(d.name) == std::string_view(name)) {
            if (d.dist == 0.f) return {0.f, 0.f, 0.f};
            // Planets orbit in the ecliptic XY plane (Z ≈ 0).
            // atan2(y, x) gives the in-plane angle; result is in scene XZ (Y=up).
            float angle = std::atan2(au_pos.y, au_pos.x);
            return { d.dist * std::cos(angle), 0.f, d.dist * std::sin(angle) };
        }
    }
    return {-999.f, 0.f, 0.f};
}

glm::vec3 shipSolarPos(Vec3 ship_pos, const SolarSystem& sys, double sim_t) {
    float xAU = (float)(ship_pos.x / Constants::AU);
    float yAU = (float)(ship_pos.y / Constants::AU);
    float real_dist = std::sqrt(xAU*xAU + yAU*yAU);
    float angle     = std::atan2(yAU, xAU);

    std::vector<std::pair<float,float>> bp;
    bp.push_back({0.f, 0.f});
    for (const auto& d : SOLAR_ILLUST) {
        if (d.dist == 0.f) continue;
        try {
            Vec3  rp = sys.getPosition(d.name, sim_t);
            float ru = (float)(std::sqrt(
                (rp.x/Constants::AU)*(rp.x/Constants::AU) +
                (rp.y/Constants::AU)*(rp.y/Constants::AU)));
            bp.push_back({ru, d.dist});
        } catch (...) {}
    }
    std::sort(bp.begin(), bp.end(),
              [](const auto& a, const auto& b){ return a.first < b.first; });

    float illust = bp.back().second;
    for (size_t i = 0; i + 1 < bp.size(); ++i) {
        if (real_dist <= bp[i+1].first) {
            float denom = bp[i+1].first - bp[i].first;
            float t = denom > 1e-6f ? (real_dist - bp[i].first) / denom : 0.f;
            illust = bp[i].second + t * (bp[i+1].second - bp[i].second);
            break;
        }
    }
    return { illust * std::cos(angle), 0.f, illust * std::sin(angle) };
}

// ── SpaceRenderer::toSolarScene ───────────────────────────────────────────────

glm::vec3 SpaceRenderer::toNavigationScene(Vec3 v) {
    static constexpr float REAL[] = { 0.f, 0.387f, 0.723f, 1.000f, 1.524f,
                                       5.204f, 9.582f, 19.190f, 30.070f };
    static constexpr float ILLU[] = { 0.f, 3.5f,   5.5f,   7.5f,  10.0f,
                                       14.0f,  19.0f,  25.0f,   31.0f  };
    constexpr int N = 9;

    float xAU = (float)(v.x / Constants::AU);
    float yAU = (float)(v.y / Constants::AU);
    float real_dist = std::sqrt(xAU*xAU + yAU*yAU);

    float illust = ILLU[N-1];
    for (int i = 0; i < N-1; ++i) {
        if (real_dist <= REAL[i+1]) {
            float t = (real_dist - REAL[i]) / (REAL[i+1] - REAL[i]);
            illust = ILLU[i] + t * (ILLU[i+1] - ILLU[i]);
            break;
        }
    }

    float angle = std::atan2(yAU, xAU);
    return { illust * std::cos(angle), 0.f, illust * std::sin(angle) };
}

// ── SpaceRenderer::renderSolarScene ──────────────────────────────────────────

void SpaceRenderer::renderNavigationScene(double sim_t,
                                      const SolarSystem& sys,
                                      const Spacecraft& ship,
                                      const LightCone& observer,
                                      const glm::mat4& view,
                                      const glm::mat4& proj,
                                      glm::vec3 cam,
                                      glm::vec3 sun_scene)
{
    // ── Drill-down dispatch ───────────────────────────────────────────────────
    if (!m_nav_drill.empty()) {
        // Asteroid belt drill-down
        if (m_nav_drill == "Asteroid Belt") {
            renderBeltDrillScene(sim_t, sys, view, proj, cam, sun_scene);
            m_nav_moon_cache.clear();
            return;
        }

        // ── Planet system drill-down scene ────────────────────────────────────
        // Find the largest semi-major axis for log-scale compression
        float a_max_m = systemMaxMoonA(m_nav_drill);

        // Planet sphere at scene origin
        for (const auto& vis : BODY_VISUALS) {
            if (std::string_view(vis.name) != m_nav_drill) continue;
            BodyVisual pv = vis;
            pv.visual_radius = 1.3f;
            GLuint tex = findTexture(vis.name);
            drawBody(pv, {0.f, 0.f, 0.f}, view, proj, sun_scene, cam,
                     /*emissive=*/true, 1.f, tex);
            break;
        }

        // Planet position in solar frame for relative moon positions
        Vec3 planet_pos;
        try { planet_pos = sys.getPosition(m_nav_drill.c_str(), sim_t); }
        catch (...) { m_nav_moon_cache.clear(); return; }

        // ── Collect moon positions ────────────────────────────────────────────
        struct TempMoon { const CelestialBody* moon; float illust_r; glm::vec3 pos; float vis_r; };
        std::vector<TempMoon> temp;
        for (const auto& m : MOONS) {
            if (std::string_view(m.parent) != m_nav_drill) continue;
            Vec3 moon_solar;
            try { moon_solar = sys.getPosition(m.name, sim_t); }
            catch (...) { continue; }
            glm::vec3 p = systemMoonPos((float)m.elements.a, a_max_m, moon_solar - planet_pos);
            temp.push_back({ &m, glm::length(p), p, moonVisRadius(m.radius) });
        }

        // ── Repulsion: push overlapping moons apart, then reproject to shell ─
        const float MIN_SEP = 0.8f;
        for (int iter = 0; iter < 20; ++iter) {
            for (std::size_t i = 0; i < temp.size(); ++i) {
                for (std::size_t j = i + 1; j < temp.size(); ++j) {
                    glm::vec3 d = temp[j].pos - temp[i].pos;
                    float dist  = glm::length(d);
                    if (dist < MIN_SEP && dist > 1e-5f) {
                        float push = (MIN_SEP - dist) * 0.5f;
                        glm::vec3 dir = d / dist;
                        temp[i].pos -= dir * push;
                        temp[j].pos += dir * push;
                    }
                }
            }
            // Reproject each moon back onto its orbital shell
            for (auto& t : temp) {
                float cur_r = glm::length(t.pos);
                if (cur_r > 1e-5f)
                    t.pos = t.pos * (t.illust_r / cur_r);
            }
        }

        // ── Render moon spheres and populate cache for ImGui ─────────────────
        m_nav_moon_cache.clear();
        for (const auto& t : temp) {
            glm::vec3 color = {0.80f, 0.80f, 0.85f};
            for (const auto& mv : MOON_VISUALS)
                if (std::string_view(mv.name) == std::string_view(t.moon->name))
                    { color = mv.color; break; }
            BodyVisual mv_draw = {t.moon->name, color, t.vis_r};
            drawBody(mv_draw, t.pos, view, proj, sun_scene, cam, /*emissive=*/true);
            m_nav_moon_cache.push_back({t.moon->name, t.pos, t.vis_r});
        }

        // Ship marker
        try {
            Vec3 ship_local = ship.position() - planet_pos;
            float a_ship = (float)ship_local.length();
            glm::vec3 ship_scene = systemMoonPos(a_ship, a_max_m, ship_local);
            BodyVisual sv = {"ship", {1.0f, 0.08f, 0.55f}, 0.08f};
            drawBody(sv, ship_scene, view, proj, sun_scene, cam, true);
        } catch (...) {}

        return;  // skip normal navigation overview rendering
    }

    // ── Solar overview scene ──────────────────────────────────────────────────
    // Bodies at illustrative positions with inflated radii
    for (const auto& vis : BODY_VISUALS) {
        glm::vec3 obs_pos;
        try {
            Vec3 p = observer.observePosition(vis.name, sim_t, sys);
            obs_pos = toAU(p);
        } catch (...) {
            if (std::string_view(vis.name) == "Sun") obs_pos = sun_scene;
            else continue;
        }
        obs_pos.z = 0.f;  // zero ecliptic Z; angle uses X and Y
        obs_pos = solarBodyPos(vis.name, obs_pos);

        BodyVisual draw_vis = vis;
        for (const auto& d : SOLAR_ILLUST) {
            if (std::string_view(d.name) == std::string_view(vis.name)) {
                draw_vis.visual_radius = d.radius;
                break;
            }
        }

        // Solar view: emissive textured spheres — no Lambertian shading so the
        // appearance is static regardless of camera angle or sun position.
        bool   is_sun = (std::string_view(draw_vis.name) == "Sun");
        GLuint tex    = is_sun ? 0 : findTexture(draw_vis.name);
        drawBody(draw_vis, obs_pos, view, proj, sun_scene, cam,
                 /*emissive=*/true, 1.0f, tex, 0.f, false, 0, 0.f);
    }

    // Ship — 3D dot sphere + cross marker at illustrative position
    glm::vec3 ship_scene = shipSolarPos(ship.position(), sys, sim_t);
    BodyVisual ship_vis = {"ship", {1.0f, 0.08f, 0.55f}, 0.55f};
    drawBody(ship_vis, ship_scene, view, proj, sun_scene, cam, true);

    glm::mat4 model = glm::scale(
        glm::translate(glm::mat4(1.f), ship_scene), glm::vec3(10.0f));
    m_lineShader.use();
    m_lineShader.setMat4("u_vp", proj * view * model);
    m_lineShader.setFloat("u_far", m_nav_cam.far_plane);
    m_lineShader.setVec4("u_color", {1.0f, 0.08f, 0.55f, 1.0f});
    m_cross.draw();

    // Belt asteroids in the nav overview
    renderBeltNavigation(sim_t, sys, view, proj, cam, sun_scene);

    m_nav_moon_cache.clear();
}

// ── SpaceRenderer::renderImGuiSolar ──────────────────────────────────────────

void SpaceRenderer::renderImGuiNavigation(double sim_t,
                                      const SolarSystem& sys,
                                      const Spacecraft& ship,
                                      const LightCone& observer)
{
    float     aspect = (m_h > 0) ? (float)m_w / (float)m_h : 1.f;
    glm::mat4 vp     = m_nav_cam.projMatrix(aspect) * m_nav_cam.viewMatrix();
    ImVec2    dsz    = ImGui::GetIO().DisplaySize;
    auto*     dl     = ImGui::GetForegroundDrawList();

    // Planned / active routes drawn under the labels and menus.
    renderRouteOverlay(sim_t, sys, vp);

    struct BodyScreen { const char* name; float sx, sy, screen_r; };

    // Helper: project a scene-space point, returning false if behind camera or off screen
    auto project = [&](glm::vec3 scene, float min_r, BodyScreen& out) -> bool {
        glm::vec4 clip = vp * glm::vec4(scene, 1.f);
        if (clip.w <= 0.f) return false;
        glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.x < -2.f || ndc.x > 2.f || ndc.y < -2.f || ndc.y > 2.f) return false;
        out.sx = (ndc.x * 0.5f + 0.5f) * dsz.x;
        out.sy = (1.f - (ndc.y * 0.5f + 0.5f)) * dsz.y;
        out.screen_r = min_r;
        return true;
    };

    // Other ships, drawn only where their light says they were: nothing at
    // all until the first light from them has had time to reach us.
    const Ephemeris& eph = Ephemeris::instance();
    auto drawContact = [&](const ShipContact& c, const ShipContact::Sighting& seen,
                           glm::vec3 scene, bool beside_body) {
        BodyScreen b;
        if (!project(scene, 10.f, b)) return;
        ImVec2 p{ b.sx, b.sy };
        if (beside_body) { p.x += 12.f; p.y -= 12.f; }    // don't sit on the planet's dot
        const ImU32 col = IM_COL32(255, 160, 60, 235);
        float s = 6.f;
        dl->AddTriangleFilled({ p.x, p.y - s }, { p.x - s * 0.87f, p.y + s * 0.5f },
                              { p.x + s * 0.87f, p.y + s * 0.5f }, col);
        std::string txt = c.name() + "  seen " + formatDuration(seen.delay) + " ago";
        dl->AddText({ p.x + 9.f, p.y - 7.f }, IM_COL32(0, 0, 0, 160), txt.c_str());
        dl->AddText({ p.x + 8.f, p.y - 8.f }, col, txt.c_str());
    };

    // ── Drill-down dispatch ───────────────────────────────────────────────────
    if (!m_nav_drill.empty()) {
        // ── Asteroid belt drill-down ───────────────────────────────────────────
        if (m_nav_drill == "Asteroid Belt") {
            ImGui::SetNextWindowPos({10.f, 100.f});
            ImGui::SetNextWindowBgAlpha(0.78f);
            ImGui::Begin("##beltnav", nullptr,
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoNav);
            ImGui::TextColored({0.9f, 0.75f, 0.5f, 1.f}, "Asteroid Belt");
            ImGui::SameLine(0.f, 12.f);
            if (ImGui::Button("<- Back")) {
                m_nav_drill.clear();
                m_nav_cam.target   = {0.f, 0.f, 0.f};
                m_nav_cam.distance  = 40.f;
                m_nav_cam.elevation = 80.f;
            }
            ImGui::End();

            // Notable bodies always labelled in drill-down
            static constexpr std::string_view NOTABLE[] = {
                "Ceres", "Vesta", "Pallas", "Hygiea", "Interamnia",
                "52 Europa", "Davida", "Patientia", "Aurora", "Euphrosyne"
            };

            std::vector<BodyScreen> belt_bodies;
            for (const auto& entry : m_belt_cache) {
                BodyScreen b; b.name = entry.name;
                if (!project(entry.scene_pos, std::max(10.f, entry.vis_r * 50.f), b)) continue;
                glm::vec4 ec = vp * glm::vec4(
                    entry.scene_pos.x + entry.vis_r, entry.scene_pos.y, entry.scene_pos.z, 1.f);
                if (ec.w > 0.f) {
                    float esx = (ec.x / ec.w * 0.5f + 0.5f) * dsz.x;
                    b.screen_r = std::max(b.screen_r, std::abs(esx - b.sx));
                }
                belt_bodies.push_back(b);

                bool notable = false;
                for (const auto& n : NOTABLE)
                    if (n == std::string_view(entry.name)) { notable = true; break; }
                if (notable && b.sx > -50.f && b.sx < dsz.x + 50.f &&
                               b.sy > -50.f && b.sy < dsz.y + 50.f) {
                    dl->AddText({b.sx + 7.f, b.sy - 6.f}, IM_COL32(0, 0, 0, 120), b.name);
                    dl->AddText({b.sx + 6.f, b.sy - 7.f}, IM_COL32(190, 180, 155, 190), b.name);
                }
            }

            // Right-click travel menu
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)
                && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)
                && !ImGui::IsAnyItemHovered()) {
                ImVec2 mp = ImGui::GetIO().MousePos;
                m_ctx_belt.clear();
                float best = 1e9f;
                for (const auto& b : belt_bodies) {
                    float dx = mp.x - b.sx, dy = mp.y - b.sy;
                    float d  = std::sqrt(dx*dx + dy*dy);
                    if (d < b.screen_r && d < best) { best = d; m_ctx_belt = b.name; }
                }
                if (!m_ctx_belt.empty()) ImGui::OpenPopup("##belt_drill_ctx");
            }

            if (ImGui::BeginPopup("##belt_drill_ctx")) {
                ImGui::TextColored({0.9f, 0.75f, 0.5f, 1.f}, "%s", m_ctx_belt.c_str());
                if (routeMenuItems(m_ctx_belt, sim_t, ship)) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            return;  // skip planet system view
        }

        // ── Planet system view ─────────────────────────────────────────────────
        // ← Back navigation panel
        ImGui::SetNextWindowPos({10.f, 100.f});
        ImGui::SetNextWindowBgAlpha(0.78f);
        ImGui::Begin("##sysnav", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoNav);
        ImGui::TextColored({0.9f, 0.7f, 0.2f, 1.f},
                           "%s System", m_nav_drill.c_str());
        ImGui::SameLine(0.f, 12.f);
        if (ImGui::Button("<- Back")) {
            m_nav_drill.clear();
            m_nav_cam.target   = {0.f, 0.f, 0.f};
            m_nav_cam.distance  = 40.f;
            m_nav_cam.elevation = 80.f;
        }
        ImGui::End();

        // Known ships inside this planet's sphere of influence, placed like
        // the moons (log-scaled distance from the planet as it was then).
        if (m_contacts) {
            int P = eph.find(m_nav_drill);
            float a_max = systemMaxMoonA(m_nav_drill);
            for (const auto& c : *m_contacts) {
                auto seen = c.observedFrom(ship.position(), sim_t);
                if (!seen || P < 0) continue;
                Vec3 local = seen->pos - eph.position(P, seen->t_emit);
                if (local.length() > eph.body(P).soi) continue;
                drawContact(c, *seen, systemMoonPos((float)local.length(), a_max, local), false);
            }
        }

        // Collect all bodies in system view for hit detection + labels
        std::vector<BodyScreen> sys_bodies;

        // Planet at origin
        {
            BodyScreen b; b.name = m_nav_drill.c_str();
            if (project({0.f, 0.f, 0.f}, 50.f, b))
                sys_bodies.push_back(b);
        }

        // Moons from cached spread positions (computed in renderNavigationScene)
        for (const auto& entry : m_nav_moon_cache) {
            BodyScreen b; b.name = entry.name;
            if (!project(entry.scene_pos, std::max(12.f, entry.vis_r * 60.f), b)) continue;
            glm::vec4 ec = vp * glm::vec4(
                entry.scene_pos.x + entry.vis_r, entry.scene_pos.y, entry.scene_pos.z, 1.f);
            if (ec.w > 0.f) {
                float esx = (ec.x / ec.w * 0.5f + 0.5f) * dsz.x;
                b.screen_r = std::max(b.screen_r, std::abs(esx - b.sx));
            }
            sys_bodies.push_back(b);
        }

        // Labels — planet brighter; every moon labelled
        for (const auto& b : sys_bodies) {
            if (b.sx < -50.f || b.sx > dsz.x + 50.f) continue;
            if (b.sy < -50.f || b.sy > dsz.y + 50.f) continue;

            bool is_planet = (std::string_view(b.name) == m_nav_drill);
            if (is_planet) {
                dl->AddText({b.sx + 9.f, b.sy - 7.f}, IM_COL32(0, 0, 0, 160), b.name);
                dl->AddText({b.sx + 8.f, b.sy - 8.f}, IM_COL32(190, 215, 255, 220), b.name);
            } else {
                dl->AddText({b.sx + 7.f, b.sy - 6.f}, IM_COL32(0, 0, 0, 120), b.name);
                dl->AddText({b.sx + 6.f, b.sy - 7.f}, IM_COL32(200, 210, 230, 190), b.name);
            }
        }

        // Right-click context menu for any body in system view
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)
            && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)
            && !ImGui::IsAnyItemHovered()) {
            ImVec2 mp = ImGui::GetIO().MousePos;
            m_ctx_planet.clear();
            float best = 1e9f;
            for (const auto& b : sys_bodies) {
                float dx = mp.x - b.sx, dy = mp.y - b.sy;
                float d  = std::sqrt(dx*dx + dy*dy);
                if (d < b.screen_r && d < best) { best = d; m_ctx_planet = b.name; }
            }
            if (!m_ctx_planet.empty()) ImGui::OpenPopup("##solar_ctx");
        }

        if (ImGui::BeginPopup("##solar_ctx")) {
            ImGui::TextColored({0.3f, 1.f, 0.5f, 1.f}, "%s", m_ctx_planet.c_str());
            if (routeMenuItems(m_ctx_planet, sim_t, ship)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        return;  // skip solar overview ImGui
    }

    // ── Solar overview ImGui ──────────────────────────────────────────────────
    std::vector<BodyScreen> on_screen;

    for (const auto& vis : BODY_VISUALS) {
        try {
            Vec3 rp = observer.observePosition(vis.name, sim_t, sys);
            glm::vec3 au = toAU(rp);
            au.z = 0.f;
            glm::vec3 illust = solarBodyPos(vis.name, au);
            if (illust.x < -900.f) continue;

            float illust_r = 1.0f;
            for (const auto& d : SOLAR_ILLUST)
                if (std::string_view(d.name) == std::string_view(vis.name))
                    { illust_r = d.radius; break; }

            BodyScreen b; b.name = vis.name;
            if (!project(illust, 30.f, b)) continue;

            for (int axis = 0; axis < 3; ++axis) {
                glm::vec3 offset(0.f);
                offset[axis] = illust_r;
                glm::vec4 ec = vp * glm::vec4(illust + offset, 1.f);
                if (ec.w > 0.f) {
                    float esx = (ec.x / ec.w * 0.5f + 0.5f) * dsz.x;
                    float esy = (1.f - (ec.y / ec.w * 0.5f + 0.5f)) * dsz.y;
                    float r   = std::sqrt((esx - b.sx)*(esx - b.sx) + (esy - b.sy)*(esy - b.sy));
                    b.screen_r = std::max(b.screen_r, r);
                }
            }
            on_screen.push_back(b);
        } catch (...) {}
    }

    // Planet labels
    for (const auto& b : on_screen) {
        if (std::string_view(b.name) == "Sun") continue;
        if (b.sx < -50.f || b.sx > dsz.x + 50.f) continue;
        if (b.sy < -50.f || b.sy > dsz.y + 50.f) continue;
        dl->AddText({b.sx + 9.f, b.sy - 7.f}, IM_COL32(0, 0, 0, 160), b.name);
        dl->AddText({b.sx + 8.f, b.sy - 8.f}, IM_COL32(190, 215, 255, 220), b.name);
    }

    // Belt asteroids — project from cache, label the five largest
    struct BeltScreen { const char* name; float sx, sy, screen_r; };
    std::vector<BeltScreen> belt_screen;
    for (const auto& entry : m_belt_cache) {
        glm::vec4 clip = vp * glm::vec4(entry.scene_pos, 1.f);
        if (clip.w <= 0.f) continue;
        glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.x < -2.f || ndc.x > 2.f || ndc.y < -2.f || ndc.y > 2.f) continue;
        float sx = (ndc.x * 0.5f + 0.5f) * dsz.x;
        float sy = (1.f - (ndc.y * 0.5f + 0.5f)) * dsz.y;
        float sr = std::max(10.f, entry.vis_r * 50.f);
        belt_screen.push_back({ entry.name, sx, sy, sr });

        bool big = (std::string_view(entry.name) == "Ceres"      ||
                    std::string_view(entry.name) == "Vesta"       ||
                    std::string_view(entry.name) == "Pallas"      ||
                    std::string_view(entry.name) == "Hygiea"      ||
                    std::string_view(entry.name) == "Interamnia");
        if (big && sx > -50.f && sx < dsz.x + 50.f && sy > -50.f && sy < dsz.y + 50.f) {
            dl->AddText({sx + 7.f, sy - 6.f}, IM_COL32(0, 0, 0, 100), entry.name);
            dl->AddText({sx + 6.f, sy - 7.f}, IM_COL32(190, 180, 155, 180), entry.name);
        }
    }

    // "Asteroid Belt" region label in nav overview
    {
        glm::vec3 belt_pos = { 11.5f, 0.f, 0.f };
        glm::vec4 belt_clip = vp * glm::vec4(belt_pos, 1.f);
        if (belt_clip.w > 0.f) {
            glm::vec3 ndc = glm::vec3(belt_clip) / belt_clip.w;
            float bsx = (ndc.x * 0.5f + 0.5f) * dsz.x;
            float bsy = (1.f - (ndc.y * 0.5f + 0.5f)) * dsz.y;
            if (bsx > -150.f && bsx < dsz.x + 150.f && bsy > -30.f && bsy < dsz.y + 30.f) {
                dl->AddText({bsx + 1.f, bsy - 11.f}, IM_COL32(0, 0, 0, 100), "Asteroid Belt");
                dl->AddText({bsx,       bsy - 12.f}, IM_COL32(190, 170, 130, 160), "Asteroid Belt");
            }
        }
    }

    // Left-click on a planet → drill into its moon system;
    // left-click on any asteroid → open the belt drill-down
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)
        && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)
        && !ImGui::IsAnyItemHovered()) {
        ImVec2 mp = ImGui::GetIO().MousePos;
        float  best = 1e9f;
        std::string hit;
        bool hit_is_belt = false;
        for (const auto& b : on_screen) {
            if (std::string_view(b.name) == "Sun") continue;
            float dx = mp.x - b.sx, dy = mp.y - b.sy;
            float d  = std::sqrt(dx*dx + dy*dy);
            if (d < b.screen_r && d < best) { best = d; hit = b.name; hit_is_belt = false; }
        }
        for (const auto& b : belt_screen) {
            float dx = mp.x - b.sx, dy = mp.y - b.sy;
            float d  = std::sqrt(dx*dx + dy*dy);
            if (d < b.screen_r && d < best) { best = d; hit = b.name; hit_is_belt = true; }
        }
        if (!hit.empty()) {
            m_nav_drill    = hit_is_belt ? "Asteroid Belt" : hit;
            m_nav_cam.target   = {0.f, 0.f, 0.f};
            m_nav_cam.distance  = hit_is_belt ? 28.f : 25.f;
            m_nav_cam.elevation = 75.f;
        }
    }

    // Known ships.  One orbiting a planet or moon is drawn beside that
    // planet (itself where it's seen); one in flight at its own position.
    if (m_contacts) {
        for (const auto& c : *m_contacts) {
            auto seen = c.observedFrom(ship.position(), sim_t);
            if (!seen) continue;
            int anchor = seen->parent;
            while (anchor >= 0 && eph.body(anchor).kind == EphemBody::Kind::Moon) anchor = eph.body(anchor).parent;
            glm::vec3 scene;
            bool beside = false;
            if (anchor > 0 && eph.body(anchor).kind == EphemBody::Kind::Planet) {
                glm::vec3 au = toAU(observer.observePosition(eph.body(anchor).name, sim_t, sys));
                au.z = 0.f;
                scene  = solarBodyPos(eph.body(anchor).name, au);
                beside = scene.x > -900.f;
            }
            if (!beside) scene = shipSolarPos(seen->pos, sys, sim_t);
            drawContact(c, *seen, scene, beside);
        }
    }

    // Right-click: check planets first, then asteroids — open the appropriate popup
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)
        && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)
        && !ImGui::IsAnyItemHovered()) {
        ImVec2 mp = ImGui::GetIO().MousePos;
        m_ctx_planet.clear();
        m_ctx_belt.clear();
        float best = 1e9f;
        for (const auto& b : on_screen) {
            float dx = mp.x - b.sx, dy = mp.y - b.sy;
            float d  = std::sqrt(dx*dx + dy*dy);
            if (d < b.screen_r && d < best) { best = d; m_ctx_planet = b.name; }
        }
        for (const auto& b : belt_screen) {
            float dx = mp.x - b.sx, dy = mp.y - b.sy;
            float d  = std::sqrt(dx*dx + dy*dy);
            if (d < b.screen_r && d < best) {
                best = d;
                m_ctx_planet.clear();
                m_ctx_belt = b.name;
            }
        }
        if (!m_ctx_belt.empty())
            ImGui::OpenPopup("##belt_ctx");
        else
            ImGui::OpenPopup("##solar_ctx");
    }

    if (ImGui::BeginPopup("##solar_ctx")) {
        if (!m_ctx_planet.empty()) {
            ImGui::TextColored({0.3f, 1.f, 0.5f, 1.f}, "%s", m_ctx_planet.c_str());
            ImGui::Separator();
            if (ImGui::MenuItem("Open System")) {
                m_nav_drill = m_ctx_planet;
                m_nav_cam.target   = {0.f, 0.f, 0.f};
                m_nav_cam.distance  = 25.f;
                m_nav_cam.elevation = 75.f;
                ImGui::CloseCurrentPopup();
            }
            if (routeMenuItems(m_ctx_planet, sim_t, ship)) ImGui::CloseCurrentPopup();
        } else {
            ImGui::TextColored({0.6f, 0.6f, 0.6f, 1.f}, "Open system...");
            ImGui::Separator();
            for (const auto& vis : BODY_VISUALS) {
                if (std::string_view(vis.name) == "Sun") continue;
                if (ImGui::MenuItem(vis.name)) {
                    m_nav_drill = vis.name;
                    m_nav_cam.target   = {0.f, 0.f, 0.f};
                    m_nav_cam.distance  = 25.f;
                    m_nav_cam.elevation = 75.f;
                }
            }
        }
        ImGui::EndPopup();
    }

    if (ImGui::BeginPopup("##belt_ctx")) {
        ImGui::TextColored({0.9f, 0.75f, 0.5f, 1.f}, "%s", m_ctx_belt.c_str());
        if (routeMenuItems(m_ctx_belt, sim_t, ship)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
