// Tactical view: the solar system at true scale, built for watching ships.
//
// Planets and moons are blue dots at their *observed* (light-delayed)
// positions, sized to their real radii with a minimum dot size.  The player's
// own ship is shown where it is.  Other ships are shown up to three times:
//   • last known position (triangle) — where the light now reaching us left
//     them, with the track seen before that,
//   • predicted position (square) — dead-reckoned from that sighting,
//     assuming the ship kept coasting on its course; it drifts further from
//     the sighting as the light-lag grows, and is wrong if the ship has
//     burned since,
//   • current true position (circle) — ground truth the crew could not
//     actually know (testing overlay, off by default).

#include "Solar-system-builder/renderer/SpaceRenderer.hpp"
#include "Solar-system-builder/data/PlanetaryData.hpp"
#include "Solar-system-builder/data/MoonData.hpp"
#include "math/route/Ephemeris.hpp"
#include "math/route/RouteTypes.hpp"
#include "math/Constants.hpp"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

const ImU32 COL_PLANET  = IM_COL32( 70, 140, 255, 255);
const ImU32 COL_MOON    = IM_COL32(120, 170, 255, 230);
const ImU32 COL_SUN     = IM_COL32(255, 220, 120, 255);
const ImU32 COL_SELF    = IM_COL32(255,  30, 150, 255);
const ImU32 COL_SEEN    = IM_COL32(255, 160,  60, 255);
const ImU32 COL_TRUTH   = IM_COL32(255,  80,  80, 200);
const ImU32 COL_PRED    = IM_COL32(255, 215, 120, 235);
const ImU32 COL_LABEL   = IM_COL32(200, 215, 240, 230);
const ImU32 COL_SHADOW  = IM_COL32(  0,   0,   0, 170);

std::string rangeText(double m) {
    char buf[48];
    if (m >= 0.05 * Constants::AU) std::snprintf(buf, sizeof buf, "%.3f AU", m / Constants::AU);
    else if (m >= 1.0e4)           std::snprintf(buf, sizeof buf, "%.0f km", m / 1000.0);
    else                           std::snprintf(buf, sizeof buf, "%.1f km", m / 1000.0);
    return buf;
}

std::string delayText(double s) {
    char buf[48];
    if (s < 1.0)         std::snprintf(buf, sizeof buf, "%.0f ms", s * 1000.0);
    else if (s < 120.0)  std::snprintf(buf, sizeof buf, "%.1f s", s);
    else if (s < 7200.0) std::snprintf(buf, sizeof buf, "%.1f min", s / 60.0);
    else                 std::snprintf(buf, sizeof buf, "%.2f h", s / 3600.0);
    return buf;
}

void label(ImDrawList* dl, ImVec2 p, ImU32 col, const char* text) {
    dl->AddText({ p.x + 9.f, p.y - 6.f }, COL_SHADOW, text);
    dl->AddText({ p.x + 8.f, p.y - 7.f }, col, text);
}

// Ship labels sit just below-right of the marker so they don't collide with
// the planet label when a ship is parked at a planet.
void shipLabel(ImDrawList* dl, ImVec2 p, ImU32 col, const char* text) {
    label(dl, { p.x, p.y + 15.f }, col, text);
}

void diamond(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool filled) {
    ImVec2 pts[4] = { { c.x, c.y - r }, { c.x + r, c.y }, { c.x, c.y + r }, { c.x - r, c.y } };
    if (filled) dl->AddConvexPolyFilled(pts, 4, col);
    else        dl->AddPolyline(pts, 4, col, ImDrawFlags_Closed, 1.5f);
}

void triangle(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddTriangleFilled({ c.x, c.y - r }, { c.x + 0.87f * r, c.y + 0.5f * r },
                          { c.x - 0.87f * r, c.y + 0.5f * r }, col);
}

void square(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect({ c.x - r, c.y - r }, { c.x + r, c.y + r }, col, 0.f, 0, 1.8f);
}

void dashedLine(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col) {
    float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
    if (len < 1.f) return;
    int n = std::max(1, (int)(len / 8.f));
    for (int i = 0; i < n; i += 2) {
        float t0 = (float)i / n, t1 = std::min(1.f, (float)(i + 1) / n);
        dl->AddLine({ a.x + dx * t0, a.y + dy * t0 }, { a.x + dx * t1, a.y + dy * t1 }, col, 1.2f);
    }
}

} // namespace

// ── Focus helpers ─────────────────────────────────────────────────────────────

Vec3 SpaceRenderer::tacticalFocusPoint(double sim_t, const SolarSystem& sys,
                                       const Spacecraft& ship, const LightCone& observer) const
{
    switch (m_tac_focus_kind) {
    case TacFocus::Contact:
        if (m_contacts && m_tac_focus_id >= 0 && m_tac_focus_id < (int)m_contacts->size())
            if (auto seen = (*m_contacts)[(size_t)m_tac_focus_id].observedFrom(ship.position(), sim_t))
                return seen->pos;
        break;
    case TacFocus::Body:
        if (m_tac_focus_id >= 0) {
            const char* n = Ephemeris::instance().body(m_tac_focus_id).name;
            try { return observer.observePosition(n, sim_t, sys); } catch (...) {}
        }
        break;
    case TacFocus::Ship:
        break;
    }
    return ship.position();
}

// ── Overlay + panel ───────────────────────────────────────────────────────────

void SpaceRenderer::renderImGuiTactical(double sim_t, const SolarSystem& sys,
                                        const Spacecraft& ship, const LightCone& observer)
{
    const auto& eph = Ephemeris::instance();
    ImVec2 dsz = ImGui::GetIO().DisplaySize;
    auto*  dl  = ImGui::GetBackgroundDrawList();

    m_tac_cam.focus = tacticalFocusPoint(sim_t, sys, ship, observer);
    glm::mat4 vp   = m_tac_cam.viewProj(dsz.y > 0 ? dsz.x / dsz.y : 1.f);
    Vec3 cam_pos   = m_tac_cam.position();
    double f_px    = 0.5 * dsz.y / std::tan(0.5 * glm::radians(m_tac_cam.fov));

    auto project = [&](const Vec3& p, ImVec2& out) -> bool {
        glm::vec4 clip = vp * glm::vec4(m_tac_cam.sceneOf(p), 1.f);
        if (clip.w <= 1e-7f) return false;
        glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (std::abs(ndc.x) > 1.5f || std::abs(ndc.y) > 1.5f) return false;
        out = { (ndc.x * 0.5f + 0.5f) * dsz.x, (1.f - (ndc.y * 0.5f + 0.5f)) * dsz.y };
        return true;
    };
    auto pixelRadius = [&](const Vec3& p, double radius_m) {
        double d = (p - cam_pos).length();
        return d > 0.0 ? (float)(radius_m / d * f_px) : 0.f;
    };

    struct Pick { ImVec2 px; TacFocus kind; int id; };
    std::vector<Pick> picks;

    // ── Sun, planets, moons (light-delayed, true scale) ──────────────────────
    {
        ImVec2 px;
        Vec3 sun{};
        if (project(sun, px)) {
            dl->AddCircleFilled(px, std::max(4.f, pixelRadius(sun, Constants::R_SUN)), COL_SUN);
            label(dl, px, COL_LABEL, "Sun");
            picks.push_back({ px, TacFocus::Body, Ephemeris::SUN });
        }
    }
    std::vector<std::pair<int, ImVec2>> planet_px;
    for (const auto& p : PLANETS) {
        int idx = eph.find(p.name);
        Vec3 pos;
        try { pos = observer.observePosition(p.name, sim_t, sys); } catch (...) { continue; }
        ImVec2 px;
        if (!project(pos, px)) continue;
        float r = std::max(3.5f, pixelRadius(pos, p.radius));
        dl->AddCircleFilled(px, r, COL_PLANET);
        label(dl, { px.x + r - 3.f, px.y }, COL_LABEL, p.name);
        planet_px.push_back({ idx, px });
        picks.push_back({ px, TacFocus::Body, idx });
    }
    for (const auto& m : MOONS) {
        int idx = eph.find(m.name);
        Vec3 pos;
        try { pos = observer.observePosition(m.name, sim_t, sys); } catch (...) { continue; }
        ImVec2 px;
        if (!project(pos, px)) continue;
        float r = std::max(2.f, pixelRadius(pos, m.radius));
        // Moons collapse into their planet's dot until zoomed in.
        float sep = 1e9f;
        for (const auto& [pi, ppx] : planet_px)
            if (eph.body(pi).name == std::string_view(m.parent))
                sep = std::hypot(px.x - ppx.x, px.y - ppx.y);
        if (sep < 4.f) continue;
        dl->AddCircleFilled(px, r, COL_MOON);
        if (sep > 45.f && (r > 3.f || m.GM > 1e11)) label(dl, { px.x + r - 3.f, px.y }, COL_LABEL, m.name);
        picks.push_back({ px, TacFocus::Body, idx });
    }

    // ── Other ships: last known (light-delayed) and true positions ───────────
    if (m_contacts) {
        for (int ci = 0; ci < (int)m_contacts->size(); ++ci) {
            const ShipContact& c = (*m_contacts)[(size_t)ci];
            auto seen_opt = c.observedFrom(ship.position(), sim_t);
            if (!seen_opt) {
                // No light from it has reached us yet: the crew doesn't know
                // it's there.  Only the testing overlay may show it.
                ImVec2 true_px;
                if (m_tac_show_truth && c.existsAt(sim_t) && project(c.positionAt(sim_t), true_px)) {
                    dl->AddCircle(true_px, 6.f, COL_TRUTH, 0, 1.5f);
                    shipLabel(dl, true_px, COL_TRUTH, (c.name() + " (true, now - not yet seen)").c_str());
                }
                continue;
            }
            const auto& seen = *seen_opt;

            // Track seen so far.  In orbit: the half orbit leading up to the
            // last sighting, drawn around the parent body as it was then (in
            // the Sun's frame the parent's own motion would smear it into a
            // straight streak).  In flight: the last half day of its path.
            const WorldLine& hist = c.history();
            std::vector<ImVec2> trail;
            if (seen.parent >= 0) {
                double P = hist.periodAt(seen.t_emit) > 0.0 ? hist.periodAt(seen.t_emit) : 86400.0;
                Vec3 parent_then = eph.position(seen.parent, seen.t_emit);
                for (int k = 48; k >= 0; --k) {
                    double tk = seen.t_emit - 0.5 * P * k / 48.0;
                    if (tk < hist.begin() || hist.parentAt(tk) != seen.parent) continue;
                    ImVec2 px;
                    if (project(parent_then + (c.positionAt(tk) - eph.position(seen.parent, tk)), px))
                        trail.push_back(px);
                }
            } else {
                for (int k = 48; k >= 0; --k) {
                    double tk = seen.t_emit - 0.5 * 86400.0 * k / 48.0;
                    if (tk < hist.begin()) continue;
                    ImVec2 px;
                    if (project(c.positionAt(tk), px)) trail.push_back(px);
                }
            }
            if (trail.size() >= 2) dl->AddPolyline(trail.data(), (int)trail.size(), IM_COL32(255, 160, 60, 90), ImDrawFlags_None, 1.2f);

            ImVec2 seen_px, true_px;
            bool seen_ok = project(seen.pos, seen_px);
            bool true_ok = m_tac_show_truth && c.existsAt(sim_t) && project(c.positionAt(sim_t), true_px);
            // At this zoom the two may be the same pixel: then one label says it all.
            bool apart = seen_ok && true_ok &&
                         std::hypot(seen_px.x - true_px.x, seen_px.y - true_px.y) > 14.f;
            if (apart) dashedLine(dl, seen_px, true_px, COL_TRUTH);
            // The planet is drawn where it's *seen* too; show where it truly
            // is now, so the true ship position has its true reference.
            ImVec2 parent_true_px, parent_seen_px;
            int par = seen.parent;
            if (m_tac_show_truth && par >= 0 && project(eph.position(par, sim_t), parent_true_px)) {
                bool p_apart = !project(observer.observePosition(eph.body(par).name, sim_t, sys), parent_seen_px) ||
                               std::hypot(parent_true_px.x - parent_seen_px.x, parent_true_px.y - parent_seen_px.y) > 14.f;
                if (p_apart) {
                    float r = std::max(3.5f, pixelRadius(eph.position(par, sim_t), eph.body(par).radius));
                    dl->AddCircle(parent_true_px, r, IM_COL32(70, 140, 255, 140), 0, 1.5f);
                    label(dl, { parent_true_px.x + r - 3.f, parent_true_px.y },
                          IM_COL32(120, 160, 230, 170), (std::string(eph.body(par).name) + " (true, now)").c_str());
                }
            }
            if (true_ok) {
                dl->AddCircle(true_px, 6.f, COL_TRUTH, 0, 1.5f);
                if (apart) shipLabel(dl, true_px, COL_TRUTH, (c.name() + " (true, now)").c_str());
            }

            // Predicted position: the sighting coasted forward to now along
            // the course it was on.  Dotted path from the sighting to the
            // square, which runs further ahead the longer the light-lag.
            {
                auto pred = ShipContact::predict(seen, sim_t);
                ImVec2 pred_px;
                if (project(pred.pos, pred_px)) {
                    std::vector<ImVec2> path;
                    for (int k = 0; k <= 32; ++k) {
                        double tk = seen.t_emit + (sim_t - seen.t_emit) * k / 32.0;
                        ImVec2 px;
                        if (project(ShipContact::predict(seen, tk).pos, px)) path.push_back(px);
                    }
                    for (size_t k = 1; k < path.size(); k += 2)
                        dl->AddLine(path[k - 1], path[k], COL_PRED, 1.2f);
                    square(dl, pred_px, 5.5f, COL_PRED);
                    bool pred_apart = !seen_ok || std::hypot(pred_px.x - seen_px.x, pred_px.y - seen_px.y) > 14.f;
                    if (pred_apart) shipLabel(dl, pred_px, COL_PRED, (c.name() + " (predicted, now)").c_str());
                    picks.push_back({ pred_px, TacFocus::Contact, ci });
                }
            }
            if (seen_ok) {
                triangle(dl, seen_px, 7.f, COL_SEEN);
                std::string t = c.name() + "  last seen " + delayText(seen.delay) + " ago";
                shipLabel(dl, seen_px, COL_SEEN, t.c_str());
                picks.push_back({ seen_px, TacFocus::Contact, ci });
            }
        }
    }

    // ── Own ship (known exactly, no lag) ─────────────────────────────────────
    {
        ImVec2 px;
        if (project(ship.position(), px)) {
            diamond(dl, px, 7.f, COL_SELF, true);
            shipLabel(dl, px, COL_SELF, (ship.name() + " (you)").c_str());
            picks.push_back({ px, TacFocus::Ship, -1 });
        }
    }

    // ── Scale bar ────────────────────────────────────────────────────────────
    {
        double m_per_px = (m_tac_cam.position() - m_tac_cam.focus).length() / f_px;
        double target   = 160.0 * m_per_px;
        double mag      = std::pow(10.0, std::floor(std::log10(target)));
        double nice     = (target / mag >= 5.0) ? 5.0 * mag : (target / mag >= 2.0) ? 2.0 * mag : mag;
        float  len      = (float)(nice / m_per_px);
        ImVec2 a{ dsz.x * 0.5f - len * 0.5f, dsz.y - 40.f }, b{ a.x + len, a.y };
        dl->AddLine(a, b, COL_LABEL, 1.5f);
        dl->AddLine({ a.x, a.y - 5.f }, { a.x, a.y + 5.f }, COL_LABEL, 1.5f);
        dl->AddLine({ b.x, b.y - 5.f }, { b.x, b.y + 5.f }, COL_LABEL, 1.5f);
        std::string t = rangeText(nice) + "  (true scale)";
        dl->AddText({ a.x + len * 0.5f - ImGui::CalcTextSize(t.c_str()).x * 0.5f, a.y - 20.f }, COL_LABEL, t.c_str());
    }

    // Double-click a dot to centre on it.
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) {
        ImVec2 mp = ImGui::GetIO().MousePos;
        float best = 14.f;
        for (const auto& pk : picks) {
            float d = std::hypot(mp.x - pk.px.x, mp.y - pk.px.y);
            if (d < best) { best = d; m_tac_focus_kind = pk.kind; m_tac_focus_id = pk.id; }
        }
    }

    // ── Panel ────────────────────────────────────────────────────────────────
    ImGui::SetNextWindowPos({ 10.f, 140.f }, ImGuiCond_Appearing);
    ImGui::SetNextWindowBgAlpha(0.85f);
    ImGui::Begin("Tactical", nullptr,
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);

    ImGui::TextColored({ 0.55f, 0.75f, 1.f, 1.f }, "TACTICAL  \xC2\xB7  true scale");
    ImGui::TextDisabled("Drag: rotate   Scroll: zoom   Double-click: centre");
    ImGui::Separator();

    ImGui::Text("Centre on:");
    ImGui::SameLine();
    if (ImGui::SmallButton("My ship")) { m_tac_focus_kind = TacFocus::Ship; m_tac_focus_id = -1; }
    if (m_contacts)
        for (int ci = 0; ci < (int)m_contacts->size(); ++ci) {
            if (!(*m_contacts)[(size_t)ci].observedFrom(ship.position(), sim_t)) continue;   // unknown to us
            ImGui::SameLine();
            ImGui::PushID(ci);
            if (ImGui::SmallButton((*m_contacts)[(size_t)ci].name().c_str())) {
                m_tac_focus_kind = TacFocus::Contact; m_tac_focus_id = ci;
            }
            ImGui::PopID();
        }
    ImGui::SameLine();
    if (ImGui::SmallButton("Earth")) { m_tac_focus_kind = TacFocus::Body; m_tac_focus_id = eph.find("Earth"); }
    ImGui::SameLine();
    if (ImGui::SmallButton("Sun"))   { m_tac_focus_kind = TacFocus::Body; m_tac_focus_id = Ephemeris::SUN; }
    ImGui::Checkbox("Show true current positions", &m_tac_show_truth);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Ground truth the crew can't actually know yet.\n"
                          "Shown for testing so light-lag is visible.");
    ImGui::Text("Camera range: %s", rangeText(m_tac_cam.range).c_str());

    ImGui::Separator();
    ImGui::TextColored({ 1.f, 0.12f, 0.6f, 1.f }, "%s (you)", ship.name().c_str());
    ImGui::Text("  Speed vs Sun %.2f km/s", ship.velocity().length() / 1000.0);

    if (m_contacts) {
        int unseen = 0;
        for (const auto& c : *m_contacts) {
            auto seen_opt = c.observedFrom(ship.position(), sim_t);
            if (!seen_opt) { if (c.existsAt(sim_t)) ++unseen; continue; }
            const auto& seen = *seen_opt;
            Vec3 truth = c.existsAt(sim_t) ? c.positionAt(sim_t) : seen.pos;
            ImGui::Separator();
            ImGui::TextColored({ 1.f, 0.63f, 0.24f, 1.f }, "%s", c.name().c_str());
            ImGui::SameLine();
            if (seen.parent >= 0) ImGui::TextDisabled("(%s orbit)", eph.body(seen.parent).name);
            else                  ImGui::TextDisabled("(in flight, %.0f km/s)", seen.vel.length() / 1000.0);
            ImGui::Text("  Range (last known)  %s", rangeText((seen.pos - ship.position()).length()).c_str());
            ImGui::Text("  Light lag           %s", delayText(seen.delay).c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", formatRT(seen.delay).c_str());
            ImGui::Text("  Seen at             %s", formatCalendarDate(seen.t_emit).c_str());
            auto pred = ShipContact::predict(seen, sim_t);
            ImGui::Text("  Range (predicted)   %s", rangeText((pred.pos - ship.position()).length()).c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Dead reckoning: the last sighting carried forward,\n"
                                  "assuming it kept coasting on the same course.\n"
                                  "Wrong if it has burned since the light left.");
            if (m_tac_show_truth && c.existsAt(sim_t)) {
                ImGui::Text("  Prediction error    %s", rangeText((truth - pred.pos).length()).c_str());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Distance between the predicted and the true current position.");
            }
            if (m_tac_show_truth) {
                ImGui::Text("  Moved since seen    %s", rangeText((truth - seen.pos).length()).c_str());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Distance between the last known and the true current position.");
            }
        }
        if (m_tac_show_truth && unseen > 0) {
            ImGui::Separator();
            ImGui::TextColored({ 0.35f, 0.75f, 1.f, 1.f }, "%d ship%s out there not seen yet", unseen, unseen == 1 ? "" : "s");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Testing info: their light hasn't reached you.");
        }
    }
    ImGui::End();
}
