#pragma once
#include "RouteTypes.hpp"
#include <string>

// What the autopilot wants from the engine this step.
struct ThrustCmd {
    Vec3   dir;             // desired thrust direction (unit); zero = no attitude request
    double throttle = 0.0;  // 0..1 of full thrust (0 with a dir = just turn to face it)
    double dv_limit = 0.0;  // stop delivering after this much Δv until asked again (m/s)
};

// Autopilot that flies a RoutePlan under full N-body gravity with a real
// engine: finite thrust, limited turn rate, propellant that runs out.
//
// It never moves the ship directly.  Each physics step the caller passes the
// ship's state and gets back a thrust command; the propagator (ShipDynamics)
// turns the ship, fires the engine and reports the Δv it actually delivered
// via onDelivered().
//
// Ballistic routes (Lambert transfers, gravity assists): the ship burns out
// of its parking orbit, coasts, and keeps on course with trajectory-correction
// burns (Lambert re-solves from the actual state in the frame of whichever
// sphere of influence it is in); a capture burn centred on periapsis puts it
// into orbit.  Gravity assists are real — the integrator bends the path.
//
// Torch routes: accelerate at full thrust toward the target (re-solved as
// the ship moves), coast if the plan includes a cruise, turn end-over-end,
// then decelerate under zero-effort-miss/velocity guidance — which flies an
// exact constant deceleration when on profile and corrects any drift — to
// arrive matched with the destination orbit.
//
// The same class drives the in-game ship and the planner's headless
// simulation, so a previewed route is the route the ship will actually fly.
class RouteExecutor {
public:
    enum class Phase { Idle, WaitingDeparture, Cruise, Arrived, Failed };

    void engage(const RoutePlan& plan, double t_now, const DriveSpec& drive);
    void abort();
    // The propagator hit a body's surface hard: the route is over.
    void crashed(const char* body) { if (active()) fail(std::string("Crashed into ") + body); }

    // Call once per physics step *before* integrating.
    ThrustCmd update(double t, const Vec3& pos, const Vec3& vel, double mass);

    // The propagator reports the thrust Δv (solar frame) it applied.
    void onDelivered(const Vec3& dv);

    // Earliest time at which update() must be called again so no event is
    // overshot (used by the variable-step integrators).
    double nextEventTime(double t) const;

    Phase              phase()      const { return m_phase; }
    bool               active()     const { return m_phase == Phase::WaitingDeparture || m_phase == Phase::Cruise; }
    const RoutePlan&   plan()       const { return m_plan; }
    int                nodeIndex()  const { return m_node; }
    double             dvUsed()     const { return m_dv_used; }
    int                tcmCount()   const { return m_tcm_count; }
    double             departedAt() const { return m_t_departed; }
    const std::string& failReason() const { return m_fail; }
    std::string        statusText(double t) const;
    const char*        maneuverText() const;   // "Accelerating", "Turning around", …

private:
    enum class Burn  { None, Impulse, Escape, Capture };
    enum class Torch { Accel, Brake, Coast, Flip, Decel };   // Brake = early braking burn before final approach

    RoutePlan   m_plan;
    DriveSpec   m_drive;
    Phase       m_phase = Phase::Idle;
    int         m_node  = 0;
    double      m_dv_used   = 0.0;
    int         m_tcm_count = 0;
    double      m_mass      = 0.0;
    double      m_t_departed = 0.0;
    std::string m_fail;

    // Engine burn in progress (ballistic routes)
    Burn   m_burn = Burn::None;
    Vec3   m_pending;                 // Δv still to deliver (Impulse) / current error (closed loop)
    double m_burn_started  = 0.0;
    double m_burn_expected = 0.0;     // expected duration, s (watchdog)
    int    m_escape_body   = -1;
    Vec3   m_escape_vinf;
    bool   m_escape_tangential = true;
    double m_escape_speed  = 0.0;     // > 0: burn prograde to this speed (rel. escape body)
    bool   m_torch_climbing = false;  // torch: still climbing out of the departure body's well
    double m_capture_lead  = 0.0;     // start capture this long before periapsis

    // Departure alignment
    bool   m_dep_window_open = false;
    double m_dep_burn_t      = -1.0;  // chosen burn start time
    double m_dep_period      = 0.0;   // alignment window length
    double m_dep_t1          = 0.0;   // planet-level burn moment
    int    m_dep_moon        = -2;    // moon the ship is parked at (-1 none, -2 unknown)
    int    m_dep_stage       = 0;     // 1 = choose moon-level burn, 2 = burn chosen
    Vec3   m_dep_vinf;                // v∞ wanted relative to the departure body
    Vec3   m_dep_w;                   // v∞ wanted relative to the moon (moon departures)

    // Cruise bookkeeping
    double m_leg_start = 0.0;
    double m_next_tcm  = 0.0;
    int    m_frame     = -1;   // body whose frame the last TCM used
    int    m_exclude   = -1;   // body just departed/flown by — no TCMs until we leave its SOI
    int    m_aim_fixed_for = -1;  // body whose SOI we last re-aimed the arrival in

    // Torch guidance
    Torch  m_tph = Torch::Accel;
    Vec3   m_A, m_B;              // accelerate / decelerate Δv vectors still to fly
    double m_t1 = 0.0, m_t2 = 0.0;
    Vec3   m_zem, m_zev;          // miss vectors from the last solve (decel guidance)
    double m_solve_t = 0.0;       // when they were computed
    double m_next_guid = 0.0;

    ThrustCmd command(double t, const Vec3& pos, const Vec3& vel);
    void depart(double t, const Vec3& pos, const Vec3& vel);
    void tcm(double t, const Vec3& pos, const Vec3& vel, int frame);
    void executeNode(double t, const Vec3& pos, const Vec3& vel);
    void startCapture(double t);
    void escapeStep(double t, const Vec3& pos, const Vec3& vel);
    void captureStep(double t, const Vec3& pos, const Vec3& vel);
    ThrustCmd torch(double t, const Vec3& pos, const Vec3& vel);
    void torchSolve(double t, const Vec3& pos, const Vec3& vel);
    void queueImpulse(const Vec3& dv);
    void fail(const std::string& why) { m_phase = Phase::Failed; m_fail = why; m_burn = Burn::None; }
    int  frameFor(const Vec3& pos, double t) const;
    void startLeg(double t);
};
