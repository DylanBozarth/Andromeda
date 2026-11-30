#include "BeltData.hpp"
#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "Solar-system-builder/renderer/Colors.hpp"
#include "math/Constants.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>

// ── local helper ─────────────────────────────────────────────────────────────
// Maps a solar-frame position to belt drill-down illustrative space.
// True orbital angle is preserved; radial distance is compressed linearly:
//   2.0 AU → 5 scene units, 3.5 AU → 18 scene units
static glm::vec3 beltDrillPos(Vec3 p) {
    double x_AU = p.x / Constants::AU;
    double y_AU = p.y / Constants::AU;
    double r_AU = std::sqrt(x_AU*x_AU + y_AU*y_AU);
    float angle = std::atan2((float)y_AU, (float)x_AU);
    float t = (float)std::max(0.0, std::min(1.0, (r_AU - 2.0) / 1.5));
    float r  = 5.f + t * 13.f;
    return { r * std::cos(angle), 0.f, r * std::sin(angle) };
}

// ── SpaceRenderer::renderBeltStandard ────────────────────────────────────────
// Renders all asteroid belt objects in the standard (true-scale) view.
// Each asteroid gets a minimum 3-pixel visual radius so they're always visible
// when in the same region, matching the treatment of small moons.

void SpaceRenderer::renderBeltStandard(double sim_t,
                                        const SolarSystem& sys,
                                        const LightCone& observer,
                                        const glm::mat4& view,
                                        const glm::mat4& proj,
                                        glm::vec3 cam,
                                        glm::vec3 sun_scene,
                                        const std::vector<OccluderSphere>& occluders)
{
    auto aboveHalfPixel = [&](glm::vec3 center, float r_au) -> bool {
        glm::vec4 cc = proj * view * glm::vec4(center, 1.f);
        if (cc.w <= 0.f) return false;
        glm::vec4 ec = proj * view * glm::vec4(center + glm::vec3(r_au, 0.f, 0.f), 1.f);
        if (ec.w <= 0.f) return false;
        float dx = (ec.x/ec.w - cc.x/cc.w) * 0.5f * (float)m_w;
        float dy = (ec.y/ec.w - cc.y/cc.w) * 0.5f * (float)m_h;
        return (dx*dx + dy*dy) >= 0.25f;
    };

    for (std::size_t i = 0; i < ASTEROIDS.size(); ++i) {
        const auto& ast = ASTEROIDS[i];
        glm::vec3 obs_pos;
        try {
            Vec3 p = observer.observePosition(ast.name, sim_t, sys);
            obs_pos = toAU_rel(p, m_scene_origin);
        } catch (...) {
            try {
                Vec3 p = sys.getPosition(ast.name, sim_t);
                obs_pos = toAU_rel(p, m_scene_origin);
            } catch (...) { continue; }
        }

        BodyVisual vis = { ast.name, asteroidColor(i), (float)(ast.radius / Constants::AU) };
        if (!aboveHalfPixel(obs_pos, vis.visual_radius)) continue;
        if (occludedBy(cam, obs_pos, occluders)) continue;
        drawBody(vis, obs_pos, view, proj, sun_scene, cam, /*emissive=*/true);
    }
}

// ── SpaceRenderer::renderBeltNavigation ──────────────────────────────────────
// Renders all asteroid belt objects in the navigation (illustrative) overview.
// Uses the same toNavigationScene() mapping as planets — their true orbital
// positions map correctly into the compressed illustrative space, forming a
// visible band between the Mars and Jupiter illustrative positions.
// Populates m_belt_cache for ImGui hit-detection reuse this frame.

void SpaceRenderer::renderBeltNavigation(double sim_t,
                                          const SolarSystem& sys,
                                          const glm::mat4& view,
                                          const glm::mat4& proj,
                                          glm::vec3 cam,
                                          glm::vec3 sun_scene)
{
    m_belt_cache.clear();

    for (std::size_t i = 0; i < ASTEROIDS.size(); ++i) {
        const auto& ast = ASTEROIDS[i];
        Vec3 p;
        try { p = sys.getPosition(ast.name, sim_t); }
        catch (...) { continue; }

        glm::vec3 scene_pos = toNavigationScene(p);
        float vis_r = asteroidNavRadius(ast.radius);

        BodyVisual vis = { ast.name, asteroidColor(i), vis_r };
        drawBody(vis, scene_pos, view, proj, sun_scene, cam, /*emissive=*/true);
        m_belt_cache.push_back({ ast.name, scene_pos, vis_r });
    }
}

// ── SpaceRenderer::renderBeltDrillScene ──────────────────────────────────────
// Belt drill-down: Sun at centre, all belt asteroids at their true orbital
// angles but radially compressed so the ring fills the view.
// Populates m_belt_cache for ImGui hit-detection (same cache, different coords).

void SpaceRenderer::renderBeltDrillScene(double sim_t,
                                          const SolarSystem& sys,
                                          const glm::mat4& view,
                                          const glm::mat4& proj,
                                          glm::vec3 cam,
                                          glm::vec3 sun_scene)
{
    // Sun at scene origin
    BodyVisual sun_vis = { "Sun", {1.f, 0.95f, 0.7f}, 0.3f };
    drawBody(sun_vis, {0.f, 0.f, 0.f}, view, proj, {0.f,0.f,0.f}, cam, /*emissive=*/true);

    m_belt_cache.clear();
    for (std::size_t i = 0; i < ASTEROIDS.size(); ++i) {
        const auto& ast = ASTEROIDS[i];
        Vec3 p;
        try { p = sys.getPosition(ast.name, sim_t); }
        catch (...) { continue; }

        // Skip centaurs and anything outside the main-belt range
        double r_AU = std::sqrt((p.x/Constants::AU)*(p.x/Constants::AU) +
                                (p.y/Constants::AU)*(p.y/Constants::AU));
        if (r_AU < 1.8 || r_AU > 4.5) continue;

        glm::vec3 scene_pos = beltDrillPos(p);
        float vis_r = asteroidNavRadius(ast.radius);

        BodyVisual vis = { ast.name, asteroidColor(i), vis_r };
        drawBody(vis, scene_pos, view, proj, sun_scene, cam, /*emissive=*/true);
        m_belt_cache.push_back({ ast.name, scene_pos, vis_r });
    }
}
