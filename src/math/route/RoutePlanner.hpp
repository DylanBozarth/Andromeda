#pragma once
#include "RouteTypes.hpp"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// What the player asked for, plus a snapshot of the ship taken on the main
// thread (the planner never touches live game objects).
struct RouteRequest {
    std::string target;
    ArrivalSpec arrival;
    Vec3   ship_pos;
    Vec3   ship_vel;
    Vec3   ship_att{1, 0, 0};  // where the engine currently points
    double t_now      = 0.0;
    double ship_mass  = 0.0;   // kg, total (dry + propellant)
    DriveSpec drive;           // engine + dry mass
    double max_wait_s = 0.0;   // departure window length; 0 = automatic (≈ one synodic period)
    double min_lead_s = 0.0;   // earliest departure after t_now (sim s): the clock keeps
                               // running while the plan is computed and read
};

// Plans routes to the requested target:
//   1. Classifies where the ship and the target sit in the body hierarchy and
//      picks the frame to plan in (Sun for interplanetary, a planet for moon
//      hops, …).
//   2. Patched-conic search with a Lambert solver over departure date × time
//      of flight for: direct transfers, single gravity-assist transfers via
//      every suitable body, and (when the path crosses the main belt) an
//      out-of-plane deep-space-manoeuvre route that climbs over the belt.
//      With a high-thrust drive it also plans torch routes — burn, coast,
//      flip, burn — at several propellant budgets.  Anything the tank can't
//      cover is dropped.
//   3. Flies the most promising candidates through the N-body simulator with
//      the real autopilot and engine, measures propellant actually burned and
//      the hazard along the way, then tags the Fastest / Most efficient /
//      Safest.
//
// Blocking; call from a worker thread.  `progress` (0..1) and `cancel` may be
// null.
std::vector<RoutePlan> planRoutes(const RouteRequest& req, std::string& error,
                                  const std::atomic<bool>* cancel,
                                  std::atomic<float>* progress);

// Runs planRoutes on a background thread so the UI never stalls.
class RoutePlannerJob {
public:
    RoutePlannerJob() = default;
    ~RoutePlannerJob();
    RoutePlannerJob(const RoutePlannerJob&) = delete;
    RoutePlannerJob& operator=(const RoutePlannerJob&) = delete;

    void start(const RouteRequest& req);   // cancels any job in flight
    void cancel();

    bool  running()  const { return m_running.load(); }
    bool  finished() const { return m_finished.load(); }
    float progress() const { return m_progress.load(); }
    double lastDurationReal() const { return m_last_duration.load(); }   // s, wall clock

    // Valid once finished() is true.
    const RouteRequest&           request() const { return m_req; }
    const std::vector<RoutePlan>& routes()  const { return m_routes; }
    const std::string&            error()   const { return m_error; }

private:
    void join();

    std::thread            m_thread;
    std::atomic<bool>      m_cancel{false};
    std::atomic<bool>      m_running{false};
    std::atomic<bool>      m_finished{false};
    std::atomic<float>     m_progress{0.f};
    RouteRequest           m_req;
    std::vector<RoutePlan> m_routes;
    std::string            m_error;
    std::atomic<double>    m_last_duration{3.0};
};
