#pragma once
#include "RouteTypes.hpp"
#include <atomic>
#include <string>
#include <vector>

#include "ShipDynamics.hpp"

// Headless flight of a RoutePlan: the same RouteExecutor autopilot and the
// same ShipDynamics propagator the ship uses in-game (N-body gravity, finite
// thrust, attitude slews, propellant drain).  This is what turns a
// patched-conic estimate into a trajectory the ship can actually fly (course
// corrections, real gravity-assist bends, Δv and propellant actually spent).
struct SimOutcome {
    bool   ok        = false;
    std::string note;
    double dv        = 0.0;
    double prop_used = 0.0;   // kg
    double mass_end  = 0.0;   // kg
    double burn_time = 0.0;   // s of engine-on time
    int    tcm_count = 0;
    double t_depart  = 0.0;   // when the departure burn actually fired
    double t_arrive  = 0.0;
    std::vector<TrajSample> samples;   // every integrator step
};

SimOutcome simulateRoute(const RoutePlan& plan, const ShipState& start, double t0,
                         const DriveSpec& drive,
                         const std::atomic<bool>* cancel = nullptr);

// Risk estimate along a flown trajectory (see RouteHazard).
RouteHazard assessHazard(const RoutePlan& plan,
                         const std::vector<TrajSample>& samples,
                         double t_arrive);

// Thin a sample list to at most max_n points (first and last kept).
std::vector<TrajSample> decimateSamples(const std::vector<TrajSample>& s, size_t max_n);
