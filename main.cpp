#include "Solar-system-builder/renderer/GL.hpp"   // must come before any other OpenGL header
#include "math/Constants.hpp"
#include "Solar-system-builder/simulation/SimClock.hpp"
#include "Solar-system-builder/simulation/SolarSystem.hpp"
#include "Player-ship/spacecraft/Spacecraft.hpp"
#include "Player-ship/observation/LightCone.hpp"
#include "math/route/RouteExecutor.hpp"
#include "math/route/ShipDynamics.hpp"
#include "math/route/Ephemeris.hpp"
#include "ships/ShipContact.hpp"
#include <cmath>
#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <iostream>
#include <algorithm>
#include <cstdio>

static void glfwErrorCB(int code, const char* desc) {
    std::fprintf(stderr, "GLFW error %d: %s\n", code, desc);
}

int main() {
    // ── GLFW + OpenGL context ─────────────────────────────────────────────────
    glfwSetErrorCallback(glfwErrorCB);
    if (!glfwInit()) {
        std::fputs("GLFW init failed\n", stderr);
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    glfwWindowHint(GLFW_SAMPLES, 4);  // 4× MSAA

    int   win_w = 1600, win_h = 900;
    GLFWwindow* win = glfwCreateWindow(win_w, win_h, "Andromeda", nullptr, nullptr);
    if (!win) {
        std::fputs("Failed to create GLFW window\n", stderr);
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);  // vsync

    // Framebuffer resize callback
    glfwSetFramebufferSizeCallback(win, [](GLFWwindow*, int w, int h) {
        glViewport(0, 0, w, h);
    });

    std::printf("OpenGL %s — GLSL %s\n",
        glGetString(GL_VERSION), glGetString(GL_SHADING_LANGUAGE_VERSION));

    // ── Simulation objects ────────────────────────────────────────────────────
    SolarSystem system;

    // Start at Jan 1 2025 00:00 UTC = J2000 + 9131.5 days = 788961600 s.
    static constexpr double T_JAN2025 = 788961600.0;
    SimClock clock(T_JAN2025);

    // Starts in a high circular Earth orbit (100,000 km from Earth's centre,
    // ~3.6 sim days ≈ 3.6 real minutes per lap) so Earth drifts slowly around
    // the ship-centred camera instead of whipping past as from low orbit.
    constexpr double START_ORBIT_R = 1.0e8;   // m
    StateVector earth_sv = system.getState("Earth", T_JAN2025);
    Vec3 ship_pos = earth_sv.position + Vec3{ START_ORBIT_R, 0.0, 0.0 };
    Vec3 ship_vel = earth_sv.velocity + Vec3{ 0.0, std::sqrt(Constants::GM_EARTH / START_ORBIT_R), 0.0 };

    Spacecraft ship("Unsinkable-2", ship_pos, ship_vel,
                    /*dry_mass*/  8000.0,
                    /*propellant*/42000.0);
    // Very-soft-SF torch, sized so trips stay short with the slow clock:
    // 25,000 km/s exhaust (Isp ≈ 2.55 million s), 3 MN (≈ 6 g fully fuelled,
    // much more nearly dry), 2°/s attitude slew (a flip takes ~90 s).
    // Total Δv ≈ 46,000 km/s (≈ 15% c).  Burn-flip-burn at full thrust:
    // Mars ≈ 1.5 real min, Jupiter ≈ 2.5, Neptune ≈ 6.5; peak speeds stay
    // under ~10% of c, where Newtonian physics is still a fair approximation.
    ship.setIsp(2.5e7 / 9.80665);
    ship.setMaxThrust(3.0e6);
    ship.setTurnRate(2.0 * Constants::DEG2RAD);
    ship.setAttitude(Vec3{0.0, 1.0, 0.0});   // prograde in its parking orbit

    // ── Renderer ──────────────────────────────────────────────────────────────
    SpaceRenderer renderer;
    renderer.init(win, win_w, win_h);

    // Autopilot: flies routes chosen in the navigation view's route planner.
    RouteExecutor autopilot;
    renderer.setAutopilot(&autopilot);

    // Other ships.  For now a single NPC in a 10,000 km, 30°-inclined orbit
    // around Earth; the tactical view shows it light-lagged.
    std::vector<ShipContact> contacts;
    contacts.push_back(ShipContact::circularOrbit("Kestrel", Ephemeris::instance().find("Earth"),
                                                  1.0e7, 30.0 * Constants::DEG2RAD, T_JAN2025));
    renderer.setContacts(&contacts);

    // Update framebuffer size on resize (renderer needs to track it)
    glfwSetWindowUserPointer(win, &renderer);
    // Note: scroll callback is registered inside SpaceRenderer::init().

    // Start the clock now that setup is done (window/texture loading takes a
    // few real seconds, which is months of sim time at full speed), and
    // integrate from the epoch the ship's initial state was computed for.
    clock.setSimTime(T_JAN2025);
    double last_sim_t = T_JAN2025;

    // ── Main loop ─────────────────────────────────────────────────────────────
    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();

        // Advance simulation.  At SIM_SPEED a frame spans about a sim minute;
        // ShipDynamics integrates in flight and rides parking orbits
        // analytically, stopping at every autopilot event.
        double now_sim_t = clock.simTime();
        // Never try to simulate more than 60 sim-days in one frame (≈ 3 real s).
        double target = std::min(now_sim_t, last_sim_t + 60.0 * 86400.0);
        DriveSpec drive{ ship.maxThrust(), ship.exhaustVelocity(), ship.turnRate(), ship.dryMass() };
        if (target > last_sim_t) {
            ShipState st{ ship.position(), ship.velocity(), ship.attitude(), ship.totalMass() };
            double reached = last_sim_t;
            for (int k = 0; k < 4 && reached < target; ++k) {   // pauses when the autopilot finishes
                double r = ShipDynamics::advance(st, reached, target, &autopilot, drive);
                if (r <= reached) break;
                reached = r;
            }
            ship.setState(st.pos, st.vel);
            ship.setAttitude(st.att);
            ship.setPropellant(st.mass - ship.dryMass());
            // Couldn't keep up (hitch or very heavy frame): slow the game
            // down rather than skip sim time the ship never flew through.
            if (reached < now_sim_t - 1.0) clock.setSimTime(reached);
            now_sim_t = reached;
        }
        last_sim_t = now_sim_t;

        // Observer is always at the ship (we see the universe from the ship)
        LightCone observer(ship.position());

        // Handle keyboard + mouse input
        renderer.processInput(win, ship);

        // ── Route commands from the route planner ─────────────────────────────
        if (renderer.takeAbortRequest()) autopilot.abort();
        if (renderer.hasPendingRoute())
            autopilot.engage(renderer.takePendingRoute(), now_sim_t,
                             { ship.maxThrust(), ship.exhaustVelocity(), ship.turnRate(), ship.dryMass() });

        // ── Travel commands from the solar map (debug teleport) ───────────────
        if (renderer.hasPendingTravel()) {
            autopilot.abort();
            TravelRequest tr = renderer.takePendingTravel();
            if (tr.active) {
                if (tr.orbit_type != OrbitType::None) {
                    // ── Circular orbit insertion ──────────────────────────────
                    // Find the target body's GM and radius from the physics layer.
                    double gm = 0.0, r_body = 0.0;
                    for (const auto& bs : system.getAllStates(now_sim_t)) {
                        if (std::string_view(bs.name) == tr.target_name) {
                            gm     = bs.GM;
                            r_body = bs.radius;
                            break;
                        }
                    }
                    if (gm > 0.0 && r_body > 0.0) {
                        // Low orbit: 10 % above the surface.  High orbit: 10× radius.
                        bool low = (tr.orbit_type == OrbitType::LowPrograde ||
                                    tr.orbit_type == OrbitType::LowRetrograde);
                        double r_orb = low ? r_body * 1.1 : r_body * 10.0;

                        StateVector sv = system.getState(tr.target_name, now_sim_t);

                        // Place the ship directly above the body along +X (ecliptic plane).
                        // Circular orbit velocity at that position in the XZ plane:
                        //   prograde  (CCW from north) → +Z direction
                        //   retrograde (CW)            → −Z direction
                        double v_circ = std::sqrt(gm / r_orb);
                        bool retro = (tr.orbit_type == OrbitType::LowRetrograde ||
                                      tr.orbit_type == OrbitType::HighRetrograde);
                        double vz = retro ? -v_circ : v_circ;

                        ship.teleport(sv.position + Vec3{r_orb, 0.0, 0.0},
                                      sv.velocity  + Vec3{0.0,   0.0, vz});
                    } else if (r_body > 0.0) {
                        // Body has a known radius but no GM (small irregular moon).
                        // Still place at scaled orbit distance; inherit the body's
                        // own velocity so the ship stays co-located with it.
                        bool low = (tr.orbit_type == OrbitType::LowPrograde ||
                                    tr.orbit_type == OrbitType::LowRetrograde);
                        double r_orb = low ? r_body * 1.1 : r_body * 10.0;
                        StateVector sv = system.getState(tr.target_name, now_sim_t);
                        ship.teleport(sv.position + Vec3{r_orb, 0.0, 0.0}, sv.velocity);
                    }
                } else if (tr.duration_sim_s <= 0.0) {
                    // Instant travel: proximity placement with no physics.
                    StateVector sv = system.getState(tr.target_name, now_sim_t);
                    double arrive_offset = (tr.target_name == "Sun") ? 1.0e10 : 1.0e8;
                    ship.teleport(sv.position + Vec3{arrive_offset, 0.0, 0.0}, sv.velocity);
                } else {
                    // Timed travel placeholder — fall back to instant for now.
                    StateVector sv = system.getState(tr.target_name, now_sim_t);
                    double arrive_offset = (tr.target_name == "Sun") ? 1.0e10 : 1.0e8;
                    ship.teleport(sv.position + Vec3{arrive_offset, 0.0, 0.0}, sv.velocity);
                }
            }
        }

        // Update framebuffer dimensions in case the window was resized
        int fb_w, fb_h;
        glfwGetFramebufferSize(win, &fb_w, &fb_h);
        renderer.resize(fb_w, fb_h);

        // Draw everything (3D scene + ImGui overlay)
        renderer.render(now_sim_t, system, ship, observer, win);

        glfwSwapBuffers(win);
    }

    // ── Cleanup ───────────────────────────────────────────────────────────────
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
