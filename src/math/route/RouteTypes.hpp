#pragma once
#include "math/Vec3.hpp"
#include "math/Constants.hpp"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

// Data model shared by the route planner, the headless route simulator, the
// autopilot and the route menu UI.  All positions/velocities are in the solar
// (J2000 ecliptic) frame unless a field says otherwise.

enum class ArrivalMode { Rendezvous, LowOrbit, HighOrbit };

struct ArrivalSpec {
    ArrivalMode mode       = ArrivalMode::HighOrbit;
    bool        retrograde = false;
};

enum class NodeKind { Depart, Flyby, DeepSpace, Arrive };

// One guidance event along a route.  Between events the autopilot coasts
// under full gravity and flies small trajectory-correction manoeuvres (TCMs)
// to keep hitting the next event's aim point on time.
struct RouteNode {
    NodeKind kind = NodeKind::Arrive;
    double   t    = 0.0;       // planned event time (periapsis time for Flyby/Arrive)
    int      body = -1;        // Ephemeris index. Depart: body escaped (-1 = free space).
                               // Flyby/Arrive: body encountered. DeepSpace: planning frame body.
    Vec3     aim;              // aim point relative to `body` at time t
    Vec3     v_rel;            // Depart: planned v∞ relative to body (or velocity rel frame if free)
                               // Flyby: planned velocity leaving periapsis, relative to body
    Vec3     normal{0, 0, 1};  // orbit normal the approach hyperbola should have
    double   r_target = 0.0;   // Arrive: final orbit radius / stand-off. Flyby: periapsis radius.
    double   dv_est   = 0.0;   // patched-conic Δv estimate for this event (m/s)
    bool     station_keep = false;  // Arrive: body has no usable gravity well — match velocity
    bool     retrograde   = false;  // Arrive: retrograde parking orbit
};

struct TrajSample {
    double t;
    Vec3   pos;
    Vec3   vel;
    float  thrust = 0.f;    // engine throttle during the step that ended here (0 = coasting)
};

// Torch braking is planned at this fraction of full thrust: the rest is
// control authority the guidance uses to correct errors on the way in.
constexpr double TORCH_DECEL_FRAC = 0.85;

// What the ship's engine can do.  Masses in kg, thrust in N, exhaust
// velocity in m/s (Isp × g0), turn rate in rad/s.
struct DriveSpec {
    double thrust      = 0.0;
    double exhaust_vel = 0.0;
    double turn_rate   = 0.0;
    double dry_mass    = 0.0;

    // Δv available from `mass` down to dry mass (Tsiolkovsky).
    double dvAvailable(double mass) const {
        return (exhaust_vel > 0.0 && mass > dry_mass && dry_mass > 0.0)
             ? exhaust_vel * std::log(mass / dry_mass) : 0.0;
    }
    // Seconds of full thrust to deliver dv starting at `mass`.
    double burnTime(double mass, double dv) const {
        if (thrust <= 0.0 || exhaust_vel <= 0.0) return 0.0;
        return mass * (1.0 - std::exp(-dv / exhaust_vel)) * exhaust_vel / thrust;
    }
    // Propellant burned to deliver dv starting at `mass`.
    double propellantFor(double mass, double dv) const {
        return exhaust_vel > 0.0 ? mass * (1.0 - std::exp(-dv / exhaust_vel)) : 0.0;
    }
};

// Risk is modelled, not measured: these are game-design estimates built from
// rough belt population figures and simple navigation-error statistics.
struct RouteHazard {
    double p_debris      = 0.0;   // un-catalogued belt debris strike
    double p_catalog     = 0.0;   // near-miss with a catalogued asteroid
    double p_planetary   = 0.0;   // low pass / impact with a planet or moon
    double p_environment = 0.0;   // radiation belts, close solar pass
    double p_total       = 0.0;
    double belt_days     = 0.0;   // time spent inside the main-belt torus
    double closest_ast_m = 1e30;
    std::string closest_ast;
    double closest_body_alt_m = 1e30;  // closest altitude over any planet/moon (excl. destination)
    std::string closest_body;
};

enum RouteTag : unsigned {
    TAG_FASTEST   = 1u << 0,
    TAG_EFFICIENT = 1u << 1,
    TAG_SAFEST    = 1u << 2,
};

struct RoutePlan {
    std::string target_name;
    int         target  = -1;      // Ephemeris index of the destination
    int         central = 0;       // body whose frame the transfer is planned in
    Vec3        frame_normal{0, 0, 1};
    ArrivalSpec arrival;

    std::string kind_label;        // "Direct transfer", "Venus gravity assist", …
    std::string path_label;        // "Earth > Venus > Mars"
    std::vector<RouteNode> nodes;

    double t_plan   = 0.0;
    double t_depart = 0.0;
    double t_arrive = 0.0;
    double dv_est   = 0.0;         // patched-conic total (m/s)

    // Headless N-body verification (same autopilot the ship flies).
    bool   simulated = false;
    bool   sim_ok    = false;
    std::string sim_note;
    double dv_sim    = 0.0;        // includes every course correction (m/s)
    int    tcm_count = 0;
    std::vector<TrajSample> path;  // decimated for drawing
    RouteHazard hazard;

    // Torch routes: continuous-thrust burn → (coast) → flip → burn, flown by
    // closed-loop guidance rather than impulsive manoeuvre nodes.
    bool   torch = false;

    double prop_est_kg  = 0.0;     // propellant the simulated flight burned
    double prop_left_kg = 0.0;     // propellant left on arrival
    double peak_speed   = 0.0;     // m/s, relative to the planning frame body
    double burn_time    = 0.0;     // total engine-on time, s
    unsigned tags = 0;

    double dv() const { return simulated && sim_ok ? dv_sim : dv_est; }
};

// "3.2 d", "5 h 12 m", "41 m" — compact sim-time durations for UI/status text.
inline std::string formatDuration(double s) {
    char buf[48];
    if (s < 0) s = 0;
    if (s >= 2.0 * 365.25 * 86400.0)  std::snprintf(buf, sizeof buf, "%.1f yr", s / (365.25 * 86400.0));
    else if (s >= 2.0 * 86400.0)      std::snprintf(buf, sizeof buf, "%.1f d", s / 86400.0);
    else if (s >= 3600.0)             std::snprintf(buf, sizeof buf, "%d h %02d m", (int)(s / 3600.0), (int)(s / 60.0) % 60);
    else                              std::snprintf(buf, sizeof buf, "%d m", (int)(s / 60.0));
    return buf;
}

// "RT 14.7 s" — the real time a player waits for a stretch of sim time, at
// the game's clock speed (Constants::SIM_SPEED).
inline std::string formatRT(double sim_s) {
    double r = sim_s / Constants::SIM_SPEED;
    char buf[48];
    if (r < 0) r = 0;
    if (r < 0.1)          std::snprintf(buf, sizeof buf, "RT <0.1 s");
    else if (r < 60.0)    std::snprintf(buf, sizeof buf, "RT %.1f s", r);
    else if (r < 3600.0)  std::snprintf(buf, sizeof buf, "RT %d m %02d s", (int)(r / 60.0), (int)r % 60);
    else                  std::snprintf(buf, sizeof buf, "RT %d h %02d m", (int)(r / 3600.0), (int)(r / 60.0) % 60);
    return buf;
}

// Sim time (s since J2000) → "2025-08-17" (proleptic Gregorian, UTC).
inline std::string formatCalendarDate(double sim_t) {
    long long unix_s = (long long)std::floor(sim_t + Constants::J2000_UNIX);
    long long z = (unix_s >= 0 ? unix_s / 86400 : (unix_s - 86399) / 86400) + 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    long long doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y   = yoe + era * 400;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp  = (5 * doy + 2) / 153;
    long long d   = doy - (153 * mp + 2) / 5 + 1;
    long long m   = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) ++y;
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04lld-%02lld-%02lld", y, m, d);
    return buf;
}
