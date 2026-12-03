#pragma once
#include "GL.hpp"
#include "Shader.hpp"
#include "Mesh.hpp"
#include "Colors.hpp"
#include "Solar-system-builder/simulation/SolarSystem.hpp"
#include "Player-ship/spacecraft/Spacecraft.hpp"
#include "Player-ship/observation/LightCone.hpp"
#include "views/navigation-view/NavigationView.hpp"
#include "views/navigation-view/NavigationCamera.hpp"
#include "views/standard-view/StandardView.hpp"
#include "views/standard-view/StandardCamera.hpp"
#include "views/tactical-view/TacticalCamera.hpp"
#include "ships/ShipContact.hpp"
#include "math/route/RoutePlanner.hpp"
#include "math/route/RouteExecutor.hpp"
#include "npcs/NpcManager.hpp"
#include <glm/glm.hpp>
#include <vector>
#include <string>

enum class ViewMode  { Standard, Navigation, Tactical };
enum class OrbitType { None, LowPrograde, HighPrograde, LowRetrograde, HighRetrograde };

// Issued by SpaceRenderer when the player selects a travel or orbit option.
// main.cpp owns all physics so the renderer stays pure-visual.
struct TravelRequest {
    std::string target_name;
    Vec3        target_pos_m;      // body centre at time of issue (solar frame, metres)
    Vec3        origin_pos_m;      // ship position when issued
    Vec3        origin_vel_m;      // ship velocity when issued
    double      start_sim_t    = 0;
    double      duration_sim_s = 0; // 0 = instant; >0 reserved for timed transit
    OrbitType   orbit_type     = OrbitType::None;
    bool        active = false;
};

class SpaceRenderer {
public:
    // Call once after the GLFW context is current.
    void init(GLFWwindow* win, int width, int height);

    // Call when the framebuffer is resized.
    void resize(int width, int height);

    // Process keyboard + mouse input (call before render each frame).
    void processInput(GLFWwindow* win, const Spacecraft& ship);

    // Draw the full frame including the ImGui overlay.
    // ImGui frame lifecycle is handled internally.
    void render(double sim_t,
                const SolarSystem& sys,
                const Spacecraft& ship,
                const LightCone& observer,
                GLFWwindow* win);

    StandardCamera& camera() { return m_standard_cam; }

    // Emit a flash at planet_name's current position and record its arrival time.
    void triggerFlash(const std::string& planet_name, double sim_t,
                      const SolarSystem& sys, const Spacecraft& ship);

    // Travel API — polled by main.cpp after processInput each frame
    bool          hasPendingTravel() const { return m_pending_travel.active; }
    TravelRequest takePendingTravel() {
        TravelRequest t = m_pending_travel;
        m_pending_travel.active = false;
        return t;
    }

    // Route API — the route menu (src/UI/RouteMenu.cpp) hands main.cpp a plan
    // to fly; main.cpp owns the autopilot and lets the renderer read it.
    bool      hasPendingRoute() const { return m_has_pending_route; }
    RoutePlan takePendingRoute() { m_has_pending_route = false; return std::move(m_pending_route); }
    bool      takeAbortRequest() { bool a = m_abort_route; m_abort_route = false; return a; }
    void      setAutopilot(const RouteExecutor* ap) { m_autopilot = ap; }

    // Other ships the player can see (tactical view, light-lagged).
    void      setContacts(const std::vector<ShipContact>* c) { m_contacts = c; }

    // NPC economy manager (for the economy status panel)
    void      setNpcManager(const NpcManager* nm) { m_npcManager = nm; }


private:
    int    m_w = 0, m_h = 0;
    Shader m_bodyShader;
    Shader m_lineShader;

    Mesh m_sphere;
    Mesh m_cross;
    Mesh m_circle;     // unit orbit ring, scaled per planet in solar view
    Mesh m_ring_disc;  // annular disc for Saturn's rings

    StandardCamera m_standard_cam;  // follow/cockpit camera for standard view
    NavigationCamera m_nav_cam;     // orbital camera for navigation overview
    ViewMode m_view = ViewMode::Standard;

    // ── Tactical view (src/views/tactical-view/) ─────────────────────────────
    enum class TacFocus { Ship, Contact, Body };
    TacticalCamera                  m_tac_cam;
    TacFocus                        m_tac_focus_kind = TacFocus::Ship;
    int                             m_tac_focus_id   = -1;
    bool                            m_tac_show_truth = false;   // testing overlay: ground truth
    const std::vector<ShipContact>* m_contacts = nullptr;
    Vec3 tacticalFocusPoint(double sim_t, const SolarSystem& sys,
                            const Spacecraft& ship, const LightCone& observer) const;
    void renderImGuiTactical(double sim_t, const SolarSystem& sys,
                             const Spacecraft& ship, const LightCone& observer);

    // Double-precision rendering origin set at the top of render() each frame.
    // Standard view: set to ship.position() so all scene offsets are computed
    // in double before casting to float, eliminating the jitter caused by
    // casting kilometre-precision positions in a solar-AU coordinate frame.
    Vec3 m_scene_origin = Vec3{0.0, 0.0, 0.0};

    // Mouse state
    glm::dvec2 m_lastMouse{0, 0};
    bool       m_rightDown  = false;  // previous frame's orbit button state

    // Active flash events (light-delay test tool)
    std::vector<FlashEvent> m_flashes;

    // Planet textures — loaded once in init()
    struct TexEntry { std::string name; GLuint id = 0; };
    std::vector<TexEntry> m_textures;

    // Travel system — renderer populates, main.cpp consumes
    TravelRequest m_pending_travel;
    std::string   m_ctx_planet;    // planet identified by last right-click
    std::string   m_nav_drill;     // empty = nav overview; non-empty = planet system view

    // Spread moon positions computed in renderNavigationScene, consumed by renderImGuiNavigation.
    struct NavMoonEntry { const char* name; glm::vec3 scene_pos; float vis_r; };
    std::vector<NavMoonEntry> m_nav_moon_cache;

    // Belt asteroid positions computed in renderBeltNavigation, consumed by renderImGuiNavigation.
    struct BeltEntry { const char* name; glm::vec3 scene_pos; float vis_r; };
    std::vector<BeltEntry> m_belt_cache;
    std::string            m_ctx_belt;    // asteroid under last right-click (nav overview)
    std::string            m_status_text; // "Low Orbit — Ceres" etc., updated on each command

    // ── Route planning (src/UI/RouteMenu.cpp) ─────────────────────────────────
    RoutePlannerJob      m_route_job;
    bool                 m_route_open      = false;
    std::string          m_route_target;
    ArrivalSpec          m_route_arrival;
    int                  m_route_wait      = 3;      // index into the departure-window choices
    int                  m_route_selected  = -1;     // index into m_route_job.routes()
    RoutePlan            m_pending_route;
    bool                 m_has_pending_route = false;
    bool                 m_abort_route       = false;
    const RouteExecutor* m_autopilot = nullptr;

    // NPC economy
    const NpcManager* m_npcManager = nullptr;

    // Open the route menu for a destination and start planning.
    void openRoutePlanner(const std::string& target, OrbitType ot,
                          double sim_t, const Spacecraft& ship);
    void startRoutePlanning(double sim_t, const Spacecraft& ship);
    // The "Plan route" section of a right-click menu: one item per arrival
    // type that makes sense for `target`.  Returns true if one was chosen
    // (the caller should then close its popup).
    bool routeMenuItems(const std::string& target, double sim_t, const Spacecraft& ship);

    // ── occlusion ────────────────────────────────────────────────────────────
    // Sphere occluder for the standard view: populated each frame from the
    // planet pass, then tested before drawing or click-targeting a moon or
    // asteroid.  Using true physical radii (AU) so the hidden zone matches the
    // rendered body exactly.
    struct OccluderSphere { glm::vec3 pos; float radius; };

    // Returns true when the line from |cam| to |body| passes through any sphere
    // in |occs| that is strictly closer to the camera than |body| is.
    static bool occludedBy(glm::vec3 cam, glm::vec3 body,
                            const std::vector<OccluderSphere>& occs) {
        glm::vec3 to_b   = body - cam;
        float     dist_b = glm::length(to_b);
        if (dist_b < 1e-12f) return false;
        glm::vec3 d = to_b / dist_b;
        for (const auto& o : occs) {
            glm::vec3 to_o   = o.pos - cam;
            float     dist_o = glm::length(to_o);
            if (dist_o >= dist_b) continue;          // occluder farther than body
            float t_ca = glm::dot(to_o, d);
            if (t_ca < 0.f)   continue;              // occluder behind camera
            float d2 = glm::dot(to_o, to_o) - t_ca * t_ca;
            if (d2 <= o.radius * o.radius) return true;
        }
        return false;
    }

    // Planet occluder spheres rebuilt at the start of every standard-view frame.
    // Moons and asteroids are skipped when their line of sight crosses one of these.
    std::vector<OccluderSphere> m_std_occluders;

    // Returns a human-readable status string for the given orbit command.
    // Caller supplies the target body name and the orbit type just issued.
    static std::string makeStatusText(const std::string& target, OrbitType ot) {
        switch (ot) {
            case OrbitType::LowPrograde:    return "Low Orbit \xE2\x80\x94 " + target;
            case OrbitType::HighPrograde:   return "High Orbit \xE2\x80\x94 " + target;
            case OrbitType::LowRetrograde:  return "Low Orbit (Retrograde) \xE2\x80\x94 " + target;
            case OrbitType::HighRetrograde: return "High Orbit (Retrograde) \xE2\x80\x94 " + target;
            default:                        return "Transiting to " + target;
        }
    }

    // ── helpers ──────────────────────────────────────────────────────────────
    // metres → true scene AU (Standard view), absolute — loses float precision
    // at solar-system distances.  Use toAU_rel for anything rendered on screen.
    static glm::vec3 toAU(Vec3 v) {
        return {(float)(v.x/Constants::AU),
                (float)(v.y/Constants::AU),
                (float)(v.z/Constants::AU)};
    }

    // metres → scene AU, relative to a double-precision origin.
    // All solar-frame subtraction happens in double before the float cast,
    // so the ~100 km precision loss from casting absolute positions is avoided.
    static glm::vec3 toAU_rel(Vec3 v, Vec3 origin) {
        return {(float)((v.x - origin.x) / Constants::AU),
                (float)((v.y - origin.y) / Constants::AU),
                (float)((v.z - origin.z) / Constants::AU)};
    }

    // metres → solar-view illustrative scene coords.
    // Preserves orbital angle; maps true AU distance through a piecewise-
    // linear table that spreads planets evenly for readability.
    // Add an entry here when adding new bodies to the illustrative layout.
    static glm::vec3 toNavigationScene(Vec3 v);

    // Map a real position to scene space for the active view.
    // Add a branch here for every new ViewMode so all callers stay consistent.
    glm::vec3 toScene(Vec3 v) const {
        switch (m_view) {
            case ViewMode::Navigation: return toNavigationScene(v);
            case ViewMode::Standard: // fall through
            default:                 return toAU(v);
        }
    }

    GLuint loadTexture(const char* path);
    GLuint findTexture(std::string_view name) const;

    void drawBody(const BodyVisual& vis, glm::vec3 scene_pos,
                  const glm::mat4& view, const glm::mat4& proj,
                  glm::vec3 sun_scene, glm::vec3 cam_pos, bool emissive,
                  float alpha = 1.0f, GLuint tex_id = 0,
                  float tex_offset_u = 0.f, bool use_tex_alpha = false,
                  GLuint overlay_tex_id = 0, float overlay_offset_u = 0.f);

    void drawRing(glm::vec3 scene_pos, const glm::mat4& view, const glm::mat4& proj,
                  glm::vec3 sun_scene, glm::vec3 cam_pos,
                  GLuint tex_id, float tex_offset_u = 0.f);

    void renderImGui(double sim_t, const SolarSystem& sys,
                     const Spacecraft& ship, const LightCone& observer,
                     double now);

    // View-specific scene rendering — defined in src/views/navigation-view/ and
    // src/views/standard-view/ respectively.
    void renderNavigationScene(double sim_t, const SolarSystem& sys,
                               const Spacecraft& ship, const LightCone& observer,
                               const glm::mat4& view, const glm::mat4& proj,
                               glm::vec3 cam, glm::vec3 sun_scene);

    void renderStandardScene(double sim_t, const SolarSystem& sys,
                              const Spacecraft& ship, const LightCone& observer,
                              const glm::mat4& view, const glm::mat4& proj,
                              glm::vec3 cam, glm::vec3 sun_scene);

    // View-specific ImGui overlays — defined in the same view files.
    void renderImGuiNavigation(double sim_t, const SolarSystem& sys,
                               const Spacecraft& ship, const LightCone& observer);

    void renderImGuiStandard(double sim_t, const SolarSystem& sys,
                              const Spacecraft& ship, const LightCone& observer,
                              double now);

    // UI panels — defined in src/UI/
    void renderImGuiClock(double sim_t);
    void renderImGuiShipStatus(double sim_t, const SolarSystem& sys,
                                const Spacecraft& ship, const LightCone& observer);
    void renderImGuiHelp();
    void renderImGuiFlashTester(double sim_t, const SolarSystem& sys,
                                 const Spacecraft& ship);
    void renderImGuiViewSwitcher(double sim_t, const SolarSystem& sys,
                                  const Spacecraft& ship);
    void renderImGuiRouteMenu(double sim_t, const SolarSystem& sys,
                              const Spacecraft& ship);
    void renderImGuiEconomy(double sim_t);
    // Route polylines over the navigation view (overview + planet system view).
    void renderRouteOverlay(double sim_t, const SolarSystem& sys, const glm::mat4& vp);

    // Belt rendering — defined in src/views/belts/BeltView.cpp.
    void renderBeltStandard(double sim_t, const SolarSystem& sys,
                             const LightCone& observer,
                             const glm::mat4& view, const glm::mat4& proj,
                             glm::vec3 cam, glm::vec3 sun_scene,
                             const std::vector<OccluderSphere>& occluders);

    void renderBeltNavigation(double sim_t, const SolarSystem& sys,
                               const glm::mat4& view, const glm::mat4& proj,
                               glm::vec3 cam, glm::vec3 sun_scene);

    // Belt drill-down top-down ring view — defined in BeltView.cpp.
    void renderBeltDrillScene(double sim_t, const SolarSystem& sys,
                               const glm::mat4& view, const glm::mat4& proj,
                               glm::vec3 cam, glm::vec3 sun_scene);

    // triggerFlash is public so renderImGui can call it (renderImGui is non-const)
};
