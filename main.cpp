#include "Solar-system-builder/renderer/GL.hpp"   // must come before any other OpenGL header
#include "math/Constants.hpp"
#include "Solar-system-builder/simulation/SimClock.hpp"
#include "Solar-system-builder/simulation/SolarSystem.hpp"
#include "Player-ship/spacecraft/Spacecraft.hpp"
#include "Player-ship/observation/LightCone.hpp"
#include "math/route/RouteExecutor.hpp"
#include "math/route/ShipDynamics.hpp"
#include "math/route/Ephemeris.hpp"
#include "math/route/RoutePlanner.hpp"
#include "ships/ShipContact.hpp"
#include "npcs/NpcManager.hpp"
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
    // ~36 real minutes per lap at 144× sim speed) so Earth drifts around
    // the ship-centred camera at a watchable pace instead of whipping past.
    constexpr double START_ORBIT_R = 1.0e8;   // m
    StateVector earth_sv = system.getState("Earth", T_JAN2025);
    Vec3 ship_pos = earth_sv.position + Vec3{ START_ORBIT_R, 0.0, 0.0 };
    Vec3 ship_vel = earth_sv.velocity + Vec3{ 0.0, std::sqrt(Constants::GM_EARTH / START_ORBIT_R), 0.0 };

    Spacecraft ship("Unsinkable-2", ship_pos, ship_vel,
                    /*dry_mass*/  8000.0,
                    /*propellant*/42000.0);
    // Very-soft-SF torch, sized so trips stay reasonable at 144× sim speed:
    // 25,000 km/s exhaust (Isp ≈ 2.55 million s), 3 MN (≈ 6 g fully fuelled,
    // much more nearly dry), 2°/s attitude slew (a flip takes ~90 s).
    // Total Δv ≈ 46,000 km/s (≈ 15% c).  Burn-flip-burn at full thrust:
    // Mars ≈ 15 real min, Jupiter ≈ 25, Neptune ≈ 35; peak speeds stay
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

    // Other ships.  Each has a full history (WorldLine); the player only
    // ever sees them through light-lag, and not at all until their light
    // has had time to arrive.
    const auto& eph = Ephemeris::instance();
    std::vector<ShipContact> contacts;
    //  Kestrel: has always been in a 10,000 km, 30°-inclined Earth orbit.
    contacts.push_back(ShipContact::circularOrbit("Kestrel", eph.find("Earth"),
                                                  1.0e7, 30.0 * Constants::DEG2RAD, T_JAN2025));
    //  Corsair: appears in a 100,000 km Neptune orbit one sim day into the
    //  game.  Neptune is ~4 light-hours out, so from Earth it shows up about
    //  4 sim hours after that (≈ 1 min 10 s real time after starting).
    contacts.push_back(ShipContact::circularOrbit("Corsair", eph.find("Neptune"),
                                                  1.0e8, 10.0 * Constants::DEG2RAD, T_JAN2025,
                                                  /*since*/ T_JAN2025 + 86400.0));
    //  Heron: appears in a high Saturn orbit 12 sim hours in (~80 light-
    //  minutes away: seen ≈ 33 s real time after starting), leaves for
    //  Jupiter 2 sim hours later on a torch flight.  Its departure, and
    //  everything after, reaches the player only at the speed of light.
    const double HERON_SINCE = T_JAN2025 + 12.0 * 3600.0;
    contacts.push_back(ShipContact::circularOrbit("Heron", eph.find("Saturn"),
                                                  2.0e6, 0.0, T_JAN2025, HERON_SINCE));
    const size_t HERON = contacts.size() - 1;
    RoutePlannerJob heron_job;
    bool heron_planned = false;
    // ── NPC Economy ───────────────────────────────────────────────────────────
    NpcManager npcManager;
    npcManager.init(system, T_JAN2025);

    // Combined contacts: hardcoded NPCs + NPC economy supply ships
    std::vector<ShipContact> combinedContacts;
    combinedContacts.reserve(contacts.size() + 6);

    renderer.setContacts(&combinedContacts);
    renderer.setNpcManager(&npcManager);

    // Update framebuffer size on resize (renderer needs to track it)
    glfwSetWindowUserPointer(win, &renderer);
    // Note: scroll callback is registered inside SpaceRenderer::init().

    // Start the clock now that setup is done (window/texture loading takes a
    // few real seconds, which is months of sim time at full speed), and
    // integrate from the epoch the ship's initial state was computed for.
    clock.setSimTime(T_JAN2025);
    double last_sim_t = T_JAN2025;

    {   // Heron's flight plan (background thread; it departs 14 sim hours in).
        RouteRequest req;
        req.target  = "Jupiter";
        req.arrival = { ArrivalMode::HighOrbit, false };
        contacts[HERON].history().state(HERON_SINCE, req.ship_pos, req.ship_vel);
        req.t_now      = HERON_SINCE;
        req.ship_mass  = 50000.0;
        req.drive      = { 4.9e5, 1.0e7, 2.0 * Constants::DEG2RAD, 8000.0 };   // a 1 g torch
        req.min_lead_s = 2.0 * 3600.0;
        heron_job.start(req);
    }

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
        double frame_dt = now_sim_t - last_sim_t;  // sim seconds this frame
        last_sim_t = now_sim_t;

        // Heron: once its plan is ready, its history follows the simulated
        // flight, then the orbit it ends in.  (Only spliced into the future,
        // so nothing the player may already have seen changes.)
        if (!heron_planned && heron_job.finished()) {
            heron_planned = true;
            const RoutePlan* pick = nullptr;
            for (const auto& p : heron_job.routes())
                if (p.sim_ok && p.path.size() >= 2 && p.t_depart > now_sim_t + 600.0 &&
                    (!pick || p.t_arrive < pick->t_arrive)) pick = &p;
            if (pick) {
                WorldLine& h = contacts[HERON].history();
                h.setSamples(pick->path);
                const TrajSample& last = pick->path.back();
                int jup = eph.find("Jupiter");
                StateVector js = eph.state(jup, last.t);
                h.setRails(last.t, jup, last.pos - js.position, last.vel - js.velocity, last.t);
            }
        }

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

        // ── NPC Economy tick ────────────────────────────────────────────────────
        {
            if (frame_dt > 0.0) {
                npcManager.tick(frame_dt, now_sim_t, system);
            }

            // Merge hardcoded contacts + NPC supply ships into combined vector
            combinedContacts.clear();
            for (const auto& c : contacts) {
                combinedContacts.push_back(c);
            }
            // Add NPC supply ships (they inherit from ShipContact)
            for (const auto& ship : npcManager.supplyShips()) {
                combinedContacts.push_back(*ship);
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
