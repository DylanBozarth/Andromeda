#pragma once
#include "math/Vec3.hpp"
#include "math/route/RouteTypes.hpp"
#include <limits>
#include <vector>

// The complete history of one ship: where it was at every moment since it
// came into existence.  Light-lag needs this — an observer sees a ship where
// it was when the arriving light left it, which may be long before "now",
// and sees nothing at all if that moment is before the ship existed there.
//
// Built from consecutive segments, each running until the next begins:
//   • rails   — a two-body orbit about a body (exact at any time, cheap)
//   • samples — a recorded or pre-simulated flight path (solar frame),
//               interpolated with cubic Hermite splines on position/velocity
//
// Ground truth: only observation code (retarded()) should feed what the
// player sees.
class WorldLine {
public:
    static constexpr double ALWAYS = -std::numeric_limits<double>::infinity();

    // From t_begin on, orbit `parent` (Ephemeris index); r_rel/v_rel give the
    // orbit's state relative to the parent at t_ref.  Replaces any history
    // from t_begin onward.
    void setRails(double t_begin, int parent, const Vec3& r_rel, const Vec3& v_rel, double t_ref);

    // From samples.front().t on, follow this path.  Replaces any history from
    // that time onward.  Needs at least two samples in time order.
    void setSamples(const std::vector<TrajSample>& samples);

    // Drop history from t on: the ship stops existing then (e.g. destroyed),
    // although observers keep seeing it until the last light arrives.
    void endAt(double t);

    bool   empty() const { return m_segs.empty(); }
    double begin() const { return m_segs.empty() ? 0.0 : m_segs.front().t_begin; }
    double end()   const { return m_end; }
    bool   existsAt(double t) const { return !m_segs.empty() && t >= begin() && t < m_end; }

    // True state at t (solar frame).  False when the ship doesn't exist then.
    bool state(double t, Vec3& pos, Vec3& vel) const;

    // Body the ship is orbiting at t (rails segment), or -1 in free flight.
    int parentAt(double t) const;
    // Orbital period of the rails segment at t (0 if none or unbound).
    double periodAt(double t) const;

    // The moment the light now reaching `observer` at t_now left the ship:
    // solves t_emit + |x(t_emit) − observer| / c = t_now.  False when no
    // light from the ship has arrived yet (it didn't exist early enough), or
    // its history ended so long ago that its last light has already passed.
    bool retarded(const Vec3& observer, double t_now, double& t_emit) const;

private:
    struct Segment {
        double t_begin = 0.0;
        int    parent  = -1;          // rails when >= 0
        Vec3   r_ref, v_ref;          // rails: state relative to parent at t_ref
        double t_ref   = 0.0;
        std::vector<TrajSample> samples;   // samples segment
    };
    std::vector<Segment> m_segs;   // time order
    double m_end = std::numeric_limits<double>::infinity();

    const Segment* segmentAt(double t) const;
    void truncateFrom(double t);
};
