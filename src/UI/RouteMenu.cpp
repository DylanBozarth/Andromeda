// Route menu: the "Route Planner" window opened from the navigation view's
// right-click menus, the autopilot status panel, and the route polylines drawn
// over the navigation view.  All orbital mechanics live in src/math/route/;
// this file only turns requests into RouteRequests and plans into pixels.

#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "views/navigation-view/NavigationView.hpp"
#include "math/route/Ephemeris.hpp"
#include "math/Constants.hpp"
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr double DAY = 86400.0;

struct WaitChoice { const char* label; double seconds; };
constexpr WaitChoice WAIT_CHOICES[] = {
    { "As soon as possible",       1.0 * DAY },
    { "Within 30 days",           30.0 * DAY },
    { "Within 180 days",         180.0 * DAY },
    { "Best window (auto)",        0.0       },   // ≈ one synodic period
};
constexpr int N_WAIT = (int)(sizeof(WAIT_CHOICES) / sizeof(WAIT_CHOICES[0]));

const char* ARRIVAL_LABELS[] = { "Rendezvous", "Low orbit", "High orbit" };

// Tag colours, shared by the cards and the map lines.
const ImVec4 COL_FAST = { 1.00f, 0.58f, 0.25f, 1.f };
const ImVec4 COL_EFF  = { 0.40f, 0.88f, 0.50f, 1.f };
const ImVec4 COL_SAFE = { 0.40f, 0.76f, 1.00f, 1.f };
const ImVec4 COL_MISC = { 0.68f, 0.68f, 0.76f, 1.f };
const ImVec4 COL_DIM  = { 0.60f, 0.60f, 0.60f, 1.f };
const ImVec4 COL_WARN = { 1.00f, 0.75f, 0.30f, 1.f };
const ImVec4 COL_BAD  = { 1.00f, 0.40f, 0.40f, 1.f };
const ImVec4 COL_RT   = { 0.55f, 0.85f, 1.00f, 1.f };   // real-time waits

// "RT 14.7 s" with a tooltip explaining what RT means.
void rtText(double sim_s) {
    ImGui::SameLine(0.f, 6.f);
    ImGui::TextColored(COL_RT, "(%s)", formatRT(sim_s).c_str());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("RT = real time you'll actually wait.\n"
                          "The clock runs %.0f x faster than reality\n"
                          "(1 real minute = %.1f sim days).",
                          Constants::SIM_SPEED, Constants::SIM_SPEED * 60.0 / 86400.0);
}

ImVec4 routeColor(const RoutePlan& p) {
    if (p.tags & TAG_FASTEST)   return COL_FAST;
    if (p.tags & TAG_EFFICIENT) return COL_EFF;
    if (p.tags & TAG_SAFEST)    return COL_SAFE;
    return COL_MISC;
}

// Rendezvous (park alongside, no orbit) only differs from High Orbit for
// small bodies; for planets and big moons the planner treats them the same.
// Unknown names are assumed small.
bool allowsRendezvous(const std::string& target) {
    const Ephemeris& eph = Ephemeris::instance();
    int i = eph.find(target);
    return i < 0 || !eph.isMassive(i);
}

ImU32 toU32(ImVec4 c, float alpha) {
    return ImGui::ColorConvertFloat4ToU32({ c.x, c.y, c.z, alpha });
}

ArrivalSpec arrivalFrom(OrbitType ot) {
    switch (ot) {
        case OrbitType::LowPrograde:    return { ArrivalMode::LowOrbit,  false };
        case OrbitType::HighPrograde:   return { ArrivalMode::HighOrbit, false };
        case OrbitType::LowRetrograde:  return { ArrivalMode::LowOrbit,  true  };
        case OrbitType::HighRetrograde: return { ArrivalMode::HighOrbit, true  };
        case OrbitType::None:
        default:                        return { ArrivalMode::Rendezvous, false };
    }
}

OrbitType orbitTypeFrom(const ArrivalSpec& a) {
    switch (a.mode) {
        case ArrivalMode::LowOrbit:  return a.retrograde ? OrbitType::LowRetrograde  : OrbitType::LowPrograde;
        case ArrivalMode::HighOrbit: return a.retrograde ? OrbitType::HighRetrograde : OrbitType::HighPrograde;
        default:                     return OrbitType::None;
    }
}

std::string calendarDate(double sim_t) { return formatCalendarDate(sim_t); }

std::string withCommas(double v) {
    char raw[32];
    std::snprintf(raw, sizeof raw, "%.0f", v);
    std::string s = raw, out;
    int n = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i) {
        out.insert(out.begin(), s[(size_t)i]);
        if (std::isdigit((unsigned char)s[(size_t)i]) && ++n % 3 == 0 && i > 0 && std::isdigit((unsigned char)s[(size_t)i - 1]))
            out.insert(out.begin(), ',');
    }
    return out;
}

std::string distanceText(double m) {
    if (m >= 1e29) return "-";
    if (m < 0.0) return "surface";
    if (m < 0.05 * Constants::AU) return withCommas(m / 1000.0) + " km";
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f AU", m / Constants::AU);
    return buf;
}

std::string oddsText(double p) {
    if (p <= 1e-12) return "under 1 in a trillion";
    double n = 1.0 / p;
    char buf[48];
    if (n >= 1e9)      std::snprintf(buf, sizeof buf, "~1 in %.1f billion", n / 1e9);
    else if (n >= 1e6) std::snprintf(buf, sizeof buf, "~1 in %.1f million", n / 1e6);
    else if (n >= 2.0) std::snprintf(buf, sizeof buf, "~1 in %s", withCommas(n).c_str());
    else               std::snprintf(buf, sizeof buf, "%.0f%%", p * 100.0);
    return buf;
}

const char* riskLevel(double p, ImVec4& col) {
    if (p < 1e-8) { col = COL_EFF;  return "Very low"; }
    if (p < 1e-6) { col = COL_EFF;  return "Low"; }
    if (p < 1e-4) { col = COL_WARN; return "Moderate"; }
    col = COL_BAD;
    return "High";
}

const char* nodeLabel(const RouteNode& n) {
    switch (n.kind) {
        case NodeKind::Flyby:     return "flyby";
        case NodeKind::DeepSpace: return "deep-space burn";
        case NodeKind::Arrive:    return "arrival";
        default:                  return "departure";
    }
}

} // namespace

// ── Opening / planning ────────────────────────────────────────────────────────

void SpaceRenderer::openRoutePlanner(const std::string& target, OrbitType ot,
                                     double sim_t, const Spacecraft& ship)
{
    m_route_target  = target;
    m_route_arrival = arrivalFrom(ot);
    if (m_route_arrival.mode == ArrivalMode::Rendezvous && !allowsRendezvous(target))
        m_route_arrival.mode = ArrivalMode::HighOrbit;
    m_route_open    = true;
    startRoutePlanning(sim_t, ship);
}

bool SpaceRenderer::routeMenuItems(const std::string& target, double sim_t,
                                   const Spacecraft& ship)
{
    OrbitType chosen = OrbitType::None;
    bool picked = false;
    auto item = [&](const char* label, OrbitType ot, const char* tip) {
        if (ImGui::MenuItem(label)) { chosen = ot; picked = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    };

    ImGui::SeparatorText("Plan route");
    if (allowsRendezvous(target))
        item("Rendezvous", OrbitType::None,
             "Park alongside and match its motion. No orbit:\n"
             "it's too small for one to be useful.");
    item("Low Orbit",  OrbitType::LowPrograde,  "Circular orbit just above the surface.");
    item("High Orbit", OrbitType::HighPrograde, "Circular orbit about 10 radii out.");
    item("Low Orbit (Retrograde)",  OrbitType::LowRetrograde,
         "Low orbit, flown against the body's rotation.");
    item("High Orbit (Retrograde)", OrbitType::HighRetrograde,
         "High orbit, flown against the body's rotation.");

    if (picked) openRoutePlanner(target, chosen, sim_t, ship);
    return picked;
}

void SpaceRenderer::startRoutePlanning(double sim_t, const Spacecraft& ship) {
    RouteRequest req;
    req.target     = m_route_target;
    req.arrival    = m_route_arrival;
    req.ship_pos   = ship.position();
    req.ship_vel   = ship.velocity();
    req.t_now      = sim_t;
    req.ship_att   = ship.attitude();
    req.ship_mass  = ship.totalMass();
    req.drive      = { ship.maxThrust(), ship.exhaustVelocity(), ship.turnRate(), ship.dryMass() };
    req.max_wait_s = WAIT_CHOICES[std::clamp(m_route_wait, 0, N_WAIT - 1)].seconds;
    // Time keeps running while the plan is computed and read: depart no
    // sooner than the last planning time (with slack) plus a few real seconds
    // to choose and click Engage.
    req.min_lead_s = (1.5 * m_route_job.lastDurationReal() + 8.0) * Constants::SIM_SPEED;
    m_route_selected = -1;
    m_route_job.start(req);
}

// ── Window ────────────────────────────────────────────────────────────────────

void SpaceRenderer::renderImGuiRouteMenu(double sim_t, const SolarSystem& /*sys*/,
                                         const Spacecraft& ship)
{
    // ── Autopilot panel ──────────────────────────────────────────────────────
    if (m_autopilot && m_autopilot->phase() != RouteExecutor::Phase::Idle) {
        const RouteExecutor& ap = *m_autopilot;
        m_status_text = ap.statusText(sim_t);

        // DisplaySize is in ImGui points (m_h is framebuffer pixels — 2x on Retina).
        ImGui::SetNextWindowPos({ 10.f, ImGui::GetIO().DisplaySize.y - 45.f }, ImGuiCond_Always, { 0.f, 1.f });
        ImGui::SetNextWindowBgAlpha(0.78f);
        ImGui::Begin("##autopilot", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoNav);
        const RoutePlan& p = ap.plan();
        ImGui::TextColored(routeColor(p), "AUTOPILOT");
        ImGui::SameLine();
        ImGui::TextColored(COL_DIM, "%s", p.kind_label.c_str());
        ImGui::Text("%s", p.path_label.c_str());
        ImVec4 sc = ap.phase() == RouteExecutor::Phase::Failed ? COL_BAD : ImVec4{ 0.5f, 0.9f, 1.f, 1.f };
        ImGui::TextColored(sc, "%s", ap.statusText(sim_t).c_str());
        if (ap.active()) {
            ImGui::Text("ETA %s  (%s)", calendarDate(p.t_arrive).c_str(),
                        formatDuration(p.t_arrive - sim_t).c_str());
            rtText(p.t_arrive - sim_t);
        }
        {
            StateVector fr = Ephemeris::instance().state(p.central, sim_t);
            double speed = (ship.velocity() - fr.velocity).length();
            ImGui::Text("%s  \xC2\xB7  %.1f km/s vs %s (%.3f%% c)", ap.maneuverText(), speed / 1000.0,
                        Ephemeris::instance().body(p.central).name, 100.0 * speed / Constants::C);
        }
        ImGui::Text("Propellant %s kg left", withCommas(ship.propellantMass()).c_str());
        ImGui::SameLine();
        ImGui::TextColored(COL_DIM, "\xC2\xB7  delta-v used %.2f km/s", ap.dvUsed() / 1000.0);
        if (ap.active()) {
            if (ImGui::Button("Abort autopilot")) m_abort_route = true;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Stop flying the route. The ship keeps coasting on its current trajectory.");
        } else {
            if (ImGui::Button("Dismiss")) m_abort_route = true;
        }
        ImGui::End();
    }

    if (!m_route_open) return;

    // ── Route planner window ─────────────────────────────────────────────────
    ImGui::SetNextWindowPos({ 10.f, 140.f }, ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints({ 470.f, 0.f }, { 470.f, ImGui::GetIO().DisplaySize.y - 160.f });
    ImGui::SetNextWindowBgAlpha(0.88f);
    if (!ImGui::Begin("Route Planner", &m_route_open,
                      ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::End();
        return;
    }

    ImGui::TextColored(COL_DIM, "DESTINATION");
    ImGui::SameLine();
    ImGui::TextColored({ 0.3f, 1.f, 0.5f, 1.f }, "%s", m_route_target.c_str());

    bool replan = false;
    const bool rdv_ok = allowsRendezvous(m_route_target);
    const int  mode   = (int)m_route_arrival.mode;
    ImGui::SetNextItemWidth(150.f);
    if (ImGui::BeginCombo("Arrival", ARRIVAL_LABELS[mode])) {
        for (int i = rdv_ok ? 0 : 1; i < 3; ++i)
            if (ImGui::Selectable(ARRIVAL_LABELS[i], i == mode) && i != mode) {
                m_route_arrival.mode = (ArrivalMode)i;
                if (m_route_arrival.mode == ArrivalMode::Rendezvous) m_route_arrival.retrograde = false;
                replan = true;
            }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    // Retrograde is a direction of orbit; a rendezvous has none.
    ImGui::BeginDisabled(m_route_arrival.mode == ArrivalMode::Rendezvous);
    if (ImGui::Checkbox("Retrograde", &m_route_arrival.retrograde)) replan = true;
    ImGui::EndDisabled();

    ImGui::SetNextItemWidth(190.f);
    if (ImGui::BeginCombo("Departure", WAIT_CHOICES[m_route_wait].label)) {
        for (int i = 0; i < N_WAIT; ++i)
            if (ImGui::Selectable(WAIT_CHOICES[i].label, i == m_route_wait)) { m_route_wait = i; replan = true; }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("How long the ship may wait for a better launch window.\n"
                          "\"Best window\" searches about one synodic period ahead.");
    ImGui::SameLine();
    if (ImGui::Button("Recalculate")) replan = true;
    if (replan) startRoutePlanning(sim_t, ship);

    ImGui::Separator();

    if (m_route_job.running()) {
        char label[64];
        std::snprintf(label, sizeof label, "Computing routes... %d%%", (int)(m_route_job.progress() * 100.f));
        ImGui::ProgressBar(m_route_job.progress(), { 440.f, 0.f }, label);
        ImGui::TextColored(COL_DIM, "Searching transfer windows, gravity assists and torch burns,\n"
                                    "then flying the best candidates through full N-body gravity.\n"
                                    "The clock keeps running: routes depart a few real seconds out.");
        if (ImGui::Button("Cancel")) m_route_job.cancel();
        ImGui::End();
        return;
    }
    if (!m_route_job.finished()) {
        ImGui::TextColored(COL_DIM, "Cancelled.");
        ImGui::End();
        return;
    }

    const auto& routes = m_route_job.routes();
    if (!m_route_job.error().empty())
        ImGui::TextColored(COL_WARN, "%s", m_route_job.error().c_str());

    // Default selection: the first tagged route that actually flew.
    if (m_route_selected < 0 || m_route_selected >= (int)routes.size()) {
        m_route_selected = -1;
        for (int i = 0; i < (int)routes.size(); ++i)
            if (routes[(size_t)i].sim_ok) { m_route_selected = i; break; }
    }

    auto missed = [&](const RoutePlan& p) { return p.t_depart < sim_t; };

    auto card = [&](int i) {
        const RoutePlan& p = routes[(size_t)i];
        bool selected = (i == m_route_selected);
        ImVec4 col = routeColor(p);
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Border, selected ? col : ImVec4{ 0.35f, 0.35f, 0.40f, 0.6f });
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, selected ? 2.f : 1.f);
        ImGui::BeginChild("card", { 450.f, 0.f }, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

        // Tags + kind
        bool first = true;
        auto tag = [&](unsigned bit, const char* name, ImVec4 c) {
            if (!(p.tags & bit)) return;
            if (!first) { ImGui::SameLine(0.f, 4.f); ImGui::TextColored(COL_DIM, "\xC2\xB7"); ImGui::SameLine(0.f, 4.f); }
            ImGui::TextColored(c, "%s", name);
            first = false;
        };
        tag(TAG_FASTEST,   "FASTEST",        COL_FAST);
        tag(TAG_EFFICIENT, "MOST EFFICIENT", COL_EFF);
        tag(TAG_SAFEST,    "SAFEST",         COL_SAFE);
        if (first) ImGui::TextColored(COL_MISC, "ALTERNATIVE");
        ImGui::SameLine();
        ImGui::TextColored(COL_DIM, "  %s", p.kind_label.c_str());

        ImGui::Text("%s", p.path_label.c_str());

        if (!p.sim_ok) {
            ImGui::TextColored(COL_BAD, "Failed in simulation: %s", p.sim_note.c_str());
        } else {
            double dep_in = p.t_depart - sim_t;
            double trip   = p.t_arrive - p.t_depart;
            ImGui::Text("Trip time %s", formatDuration(trip).c_str());
            rtText(trip);
            ImGui::SameLine();
            ImGui::TextColored(COL_DIM, "\xC2\xB7  arrives %s", calendarDate(p.t_arrive).c_str());
            if (missed(p)) {
                ImGui::TextColored(COL_BAD, "Departure missed %s ago", formatDuration(-dep_in).c_str());
                rtText(-dep_in);
                ImGui::SameLine();
                ImGui::TextColored(COL_DIM, "\xC2\xB7  recalculate");
            } else if (dep_in > 3600.0) {
                ImGui::Text("Departs in %s", formatDuration(dep_in).c_str());
                rtText(dep_in);
                ImGui::SameLine();
                ImGui::TextColored(COL_DIM, "\xC2\xB7  total wait");
                rtText(p.t_arrive - sim_t);
            } else {
                ImGui::Text("Departs now");
            }

            double tank = std::max(1.0, ship.propellantMass());
            ImGui::Text("Propellant %s kg (%.0f%% of tank)", withCommas(p.prop_est_kg).c_str(),
                        100.0 * p.prop_est_kg / tank);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::Text("Burned in the simulated flight (rocket equation, %.0f km/s exhaust).",
                            ship.exhaustVelocity() / 1000.0);
                ImGui::Text("delta-v flown:    %.2f km/s", p.dv_sim / 1000.0);
                ImGui::Text("delta-v planned:  %.2f km/s", p.dv_est / 1000.0);
                if (!p.torch) {
                    for (const auto& n : p.nodes) {
                        const char* who = n.body >= 0 ? Ephemeris::instance().body(n.body).name : "";
                        ImGui::Text("   %-16s %-10s %.2f km/s", nodeLabel(n), who, n.dv_est / 1000.0);
                    }
                    ImGui::TextColored(COL_DIM, "   plus %d course-correction burns", p.tcm_count);
                }
                ImGui::Text("Engine on for %s", formatDuration(p.burn_time).c_str());
                ImGui::EndTooltip();
            }
            ImGui::SameLine();
            ImGui::TextColored(COL_DIM, "\xC2\xB7  %s kg left", withCommas(std::max(0.0, p.prop_left_kg)).c_str());
            ImGui::Text("Peak speed %.0f km/s (%.2f%% of c)", p.peak_speed / 1000.0,
                        100.0 * p.peak_speed / Constants::C);
            ImGui::SameLine();
            ImGui::TextColored(COL_DIM, "\xC2\xB7  engine on %s", formatDuration(p.burn_time).c_str());

            ImVec4 rc;
            const char* lvl = riskLevel(p.hazard.p_total, rc);
            ImGui::Text("Risk");
            ImGui::SameLine();
            ImGui::TextColored(rc, "%s", lvl);
            ImGui::SameLine();
            ImGui::TextColored(COL_DIM, "(%s)  \xC2\xB7  %.0f d in the belt",
                               oddsText(p.hazard.p_total).c_str(), p.hazard.belt_days);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::Text("Belt debris strike:      %s", oddsText(p.hazard.p_debris).c_str());
                ImGui::Text("Catalogued asteroids:    %s", oddsText(p.hazard.p_catalog).c_str());
                ImGui::Text("Planet / moon passes:    %s", oddsText(p.hazard.p_planetary).c_str());
                ImGui::Text("Radiation / solar heat:  %s", oddsText(p.hazard.p_environment).c_str());
                ImGui::Separator();
                if (!p.hazard.closest_ast.empty())
                    ImGui::Text("Closest asteroid: %s at %s", p.hazard.closest_ast.c_str(),
                                distanceText(p.hazard.closest_ast_m).c_str());
                if (!p.hazard.closest_body.empty())
                    ImGui::Text("Closest pass: %s, %s altitude", p.hazard.closest_body.c_str(),
                                distanceText(p.hazard.closest_body_alt_m).c_str());
                ImGui::TextColored(COL_DIM, "Modelled estimate (belt population, navigation error),\nnot measured data.");
                ImGui::EndTooltip();
            }
        }

        ImGui::EndChild();
        if (ImGui::IsItemClicked()) m_route_selected = i;
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        ImGui::PopID();
    };

    int n_alt = 0;
    for (int i = 0; i < (int)routes.size(); ++i) {
        if (routes[(size_t)i].tags) card(i);
        else if (routes[(size_t)i].sim_ok) ++n_alt;
    }
    if (n_alt > 0) {
        char hdr[48];
        std::snprintf(hdr, sizeof hdr, "Other routes (%d)", n_alt);
        if (ImGui::TreeNode(hdr)) {
            for (int i = 0; i < (int)routes.size(); ++i)
                if (!routes[(size_t)i].tags && routes[(size_t)i].sim_ok) card(i);
            ImGui::TreePop();
        }
    }

    ImGui::Separator();
    bool can_fly = m_route_selected >= 0 && routes[(size_t)m_route_selected].sim_ok &&
                   !missed(routes[(size_t)m_route_selected]);
    ImGui::BeginDisabled(!can_fly);
    if (ImGui::Button("Engage autopilot")) {
        m_pending_route     = routes[(size_t)m_route_selected];
        m_has_pending_route = true;
        m_route_open        = false;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Close")) m_route_open = false;
    ImGui::SameLine(0.f, 30.f);
    if (ImGui::SmallButton("Teleport (debug)")) {
        try {
            // Old instant-travel path, kept for testing scenarios quickly.
            Vec3 dest = Ephemeris::instance().position(Ephemeris::instance().find(m_route_target), sim_t);
            OrbitType ot = orbitTypeFrom(m_route_arrival);
            m_pending_travel = { m_route_target, dest, ship.position(), ship.velocity(),
                                 sim_t, 0.0, ot, true };
            m_status_text = makeStatusText(m_route_target, ot);
            m_abort_route = true;
            m_route_open  = false;
        } catch (...) {}
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Skip the flight and jump there instantly (testing only).");

    ImGui::End();
}

// ── Map overlay ───────────────────────────────────────────────────────────────

void SpaceRenderer::renderRouteOverlay(double sim_t, const SolarSystem& sys, const glm::mat4& vp)
{
    if (m_nav_drill == "Asteroid Belt") return;   // compressed ring view: no meaningful mapping

    struct Draw { const RoutePlan* plan; ImVec4 col; float thick; float alpha; bool selected; bool active; };
    std::vector<Draw> draws;

    bool planning = m_route_open && m_route_job.finished();
    if (planning) {
        const auto& routes = m_route_job.routes();
        for (int i = 0; i < (int)routes.size(); ++i) {
            const RoutePlan& p = routes[(size_t)i];
            if (!p.sim_ok || p.path.size() < 2) continue;
            bool sel = (i == m_route_selected);
            if (!sel) draws.push_back({ &p, routeColor(p), 1.2f, 0.35f, false, false });
        }
        if (m_route_selected >= 0 && m_route_selected < (int)routes.size() &&
            routes[(size_t)m_route_selected].sim_ok)
            draws.push_back({ &routes[(size_t)m_route_selected],
                              routeColor(routes[(size_t)m_route_selected]), 2.5f, 0.95f, true, false });
    }
    if (m_autopilot && m_autopilot->phase() != RouteExecutor::Phase::Idle &&
        m_autopilot->plan().path.size() >= 2)
        draws.push_back({ &m_autopilot->plan(), { 1.0f, 0.25f, 0.65f, 1.f }, 2.5f, 0.95f, true, true });
    if (draws.empty()) return;

    ImVec2 dsz = ImGui::GetIO().DisplaySize;
    auto*  dl  = ImGui::GetBackgroundDrawList();
    const auto& eph = Ephemeris::instance();

    auto project = [&](glm::vec3 scene, ImVec2& out) -> bool {
        glm::vec4 clip = vp * glm::vec4(scene, 1.f);
        if (clip.w <= 1e-6f) return false;
        glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (std::abs(ndc.x) > 3.f || std::abs(ndc.y) > 3.f) return false;
        out = { (ndc.x * 0.5f + 0.5f) * dsz.x, (1.f - (ndc.y * 0.5f + 0.5f)) * dsz.y };
        return true;
    };

    // Solar-frame position at time t → navigation scene, for the active view.
    bool   system_view = !m_nav_drill.empty();
    int    planet_idx  = system_view ? eph.find(m_nav_drill) : -1;
    float  a_max       = system_view ? systemMaxMoonA(m_nav_drill) : 0.f;
    double soi         = planet_idx >= 0 ? eph.body(planet_idx).soi : 0.0;
    if (system_view && planet_idx < 0) return;

    auto toScene = [&](const Vec3& p, double t, glm::vec3& out) -> bool {
        if (!system_view) {
            out = toNavigationScene(p);
            double rxy = std::sqrt(p.x * p.x + p.y * p.y);
            if (rxy > 1.0) out.y = (float)(p.z / rxy) * glm::length(out);   // keep true elevation angle
            return true;
        }
        Vec3 local = p - eph.position(planet_idx, t);
        double r = local.length();
        if (r > 1.2 * soi) return false;
        out = systemMoonPos((float)r, a_max, local);
        return true;
    };

    for (const auto& d : draws) {
        const auto& path = d.plan->path;
        std::vector<ImVec2> seg;
        auto flush = [&](ImU32 col, float thick) {
            if (seg.size() >= 2) dl->AddPolyline(seg.data(), (int)seg.size(), col, ImDrawFlags_None, thick);
            seg.clear();
        };
        // Segments change style where the engine starts/stops (burns are
        // drawn thicker and brighter than coasting) and, for the active
        // route, at "now" (the flown part is dimmer).
        bool flown   = d.active;
        bool burning = false;
        auto style = [&](bool fl, bool burn, ImU32& col, float& th) {
            float a = fl ? 0.35f : d.alpha;
            if (burn) { col = toU32({ std::min(1.f, d.col.x * 0.6f + 0.4f), std::min(1.f, d.col.y * 0.6f + 0.4f),
                                      std::min(1.f, d.col.z * 0.6f + 0.4f), 1.f }, std::min(1.f, a + 0.1f));
                        th = d.thick + 2.0f; }
            else      { col = toU32(d.col, a); th = d.thick; }
        };
        ImU32 col; float th;
        for (const auto& s : path) {
            bool now_flown = d.active && s.t <= sim_t;
            bool now_burn  = s.thrust > 0.f;
            if (flown != now_flown || burning != now_burn) {
                ImVec2 last = seg.empty() ? ImVec2{} : seg.back();
                bool had = !seg.empty();
                style(flown, burning, col, th);
                flush(col, th);
                if (had) seg.push_back(last);
                flown = now_flown;
                burning = now_burn;
            }
            glm::vec3 sc;
            ImVec2 px;
            if (toScene(s.pos, s.t, sc) && project(sc, px)) seg.push_back(px);
            else { style(flown, burning, col, th); flush(col, th); }
        }
        style(flown, burning, col, th);
        flush(col, th);

        if (!d.selected) continue;

        // Event markers along the selected/active route.
        auto sampleAt = [&](double t) -> const TrajSample& {
            auto it = std::lower_bound(path.begin(), path.end(), t,
                                       [](const TrajSample& a, double tt) { return a.t < tt; });
            if (it == path.end()) return path.back();
            return *it;
        };
        for (const auto& n : d.plan->nodes) {
            const TrajSample& s = sampleAt(n.t);
            glm::vec3 sc;
            ImVec2 px;
            if (!toScene(s.pos, s.t, sc) || !project(sc, px)) continue;
            ImU32 c = toU32(d.col, 1.f);
            dl->AddCircleFilled(px, 3.5f, c);
            std::string label;
            if (n.kind == NodeKind::Flyby)          label = std::string(eph.body(n.body).name) + " flyby";
            else if (n.kind == NodeKind::DeepSpace) label = "burn";
            else if (n.kind == NodeKind::Depart)    label = "depart " + calendarDate(n.t);
            else                                    label = "arrive " + calendarDate(d.plan->t_arrive);
            // Departure label goes below the point so it doesn't sit on the planet's name.
            float dy = (n.kind == NodeKind::Depart) ? 8.f : -7.f;
            dl->AddText({ px.x + 7.f, px.y + dy + 1.f }, IM_COL32(0, 0, 0, 150), label.c_str());
            dl->AddText({ px.x + 6.f, px.y + dy }, c, label.c_str());
        }

        // Where the destination will be when we get there (overview only).
        if (!system_view && d.plan->target >= 0) {
            try {
                Vec3 tp = sys.getPosition(d.plan->target_name, d.plan->t_arrive);
                glm::vec3 sc;
                ImVec2 px;
                if (toScene(tp, d.plan->t_arrive, sc) && project(sc, px))
                    dl->AddCircle(px, 9.f, toU32(d.col, 0.8f), 0, 1.5f);
            } catch (...) {}
        }
    }
}
