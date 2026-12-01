#pragma once
#include "math/Constants.hpp"
#include <chrono>

// Tracks simulation time relative to the J2000 epoch.
// 1 real second = SIM_SPEED (1,440) sim seconds: 1 real minute = 1 sim day.
//
// Sim time is always in seconds since J2000 (Jan 1, 2000, 12:00 TT).
// Use simTime() wherever physics functions expect 't'.
//
// There are deliberately no player time controls (the game is meant to be
// multiplayer): the clock only ever runs at SIM_SPEED.  The one adjustment is
// internal — if a frame could not simulate everything that elapsed, the
// clock is pulled back so the game slows down rather than skipping time.
class SimClock {
    using Clock     = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    TimePoint m_base_real;   // real time at which m_base_sim was valid
    double    m_base_sim;    // sim time at m_base_real

    double sinceBase() const {
        return std::chrono::duration<double>(Clock::now() - m_base_real).count();
    }

public:
    // Start clock at given sim time (seconds since J2000)
    explicit SimClock(double initial_sim_time = 0.0)
        : m_base_real(Clock::now())
        , m_base_sim(initial_sim_time)
    {}

    // Current simulation time (seconds since J2000)
    double simTime() const {
        return m_base_sim + sinceBase() * Constants::SIM_SPEED;
    }

    // Re-anchor the clock so simTime() == t right now.
    void setSimTime(double t) {
        m_base_sim  = t;
        m_base_real = Clock::now();
    }

    // Convert a real-time duration to sim-time duration
    static constexpr double realToSim(double real_seconds) {
        return real_seconds * Constants::SIM_SPEED;
    }

    // Convert a sim-time duration to real-time duration
    static constexpr double simToReal(double sim_seconds) {
        return sim_seconds / Constants::SIM_SPEED;
    }

    // Light-travel time in REAL seconds between two sim-time-frame distances
    static constexpr double lightTravelReal(double distance_m) {
        return distance_m / Constants::C / Constants::SIM_SPEED;
    }
};
