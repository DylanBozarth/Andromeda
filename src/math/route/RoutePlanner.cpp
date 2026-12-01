#include "RoutePlanner.hpp"
#include "RouteSimulator.hpp"
#include "Ephemeris.hpp"
#include "OrbitMath.hpp"
#include "math/Constants.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <chrono>
#include <future>
#include <thread>

namespace {

constexpr double DAY  = 86400.0;
constexpr double YEAR = 365.25 * DAY;
constexpr double INF  = std::numeric_limits<double>::infinity();

enum class Kind { Direct, Flyby, BeltBypass, OrbitChange };

struct Cand {
    Kind   kind  = Kind::Direct;
    int    fb    = -1;        // flyby body
    Vec3   W;                 // deep-space waypoint (rel central)
    double theta = 0.0;       // orbit-change arrival angle
    double t_dep = 0.0, tof1 = 0.0, tof2 = 0.0;
    double dv_dep = INF, dv_mid = 0.0, dv_arr = 0.0, dv = INF;
    double t_arr = 0.0;
    bool   ok() const { return std::isfinite(dv); }
};

// ── Planning context: frame, endpoints and Δv models ──────────────────────────

struct Planner {
    const Ephemeris&   eph = Ephemeris::instance();
    const RouteRequest& req;

    int    C = 0;             // planning frame body
    double muC = 0.0;
    Vec3   nC{0, 0, 1};       // prograde reference normal for this frame

    // Origin
    int    O = -1;            // child of C the ship must escape (-1 = free flight in C's frame)
    int    O_moon = -1;       // moon of O the ship is actually orbiting
    Vec3   ship_r0, ship_v0;  // ship state relative to C at t0
    double park_r = 0.0, park_v = 0.0;     // ship relative to O (or O_moon)
    double park_P = 0.0;                   // parking-orbit period (0 = not bound)
    Vec3   park_h{0, 0, 1};                // parking-orbit normal
    double moonO_a = 0.0, moonO_v = 0.0;   // O_moon's orbit about O

    // Target
    int    L = -1;            // actual destination
    int    A = -1;            // child of C used for the transfer leg (L or L's parent)
    bool   central_target = false;
    double r_orb = 0.0;
    bool   station_keep = false;

    double t0 = 0.0, t_dep_min = 0.0, t_dep_max = 0.0, tH = 0.0;
    double r_o = 0.0, r_t = 0.0;

    explicit Planner(const RouteRequest& r) : req(r) {}

    StateVector rel(int i, double t) const {
        StateVector s = eph.state(i, t), c = eph.state(C, t);
        return { s.position - c.position, s.velocity - c.velocity };
    }

    StateVector originState(double t) const {
        if (O >= 0) return rel(O, t);
        StateVector s;
        OrbitMath::propagateKepler(ship_r0, ship_v0, t - t0, muC, s.position, s.velocity);
        return s;
    }

    double orbitRadius(int body, ArrivalMode m) const {
        const auto& b = eph.body(body);
        bool massive = eph.isMassive(body);
        double r;
        switch (m) {
            case ArrivalMode::LowOrbit:   r = 1.1 * b.radius;  break;
            case ArrivalMode::HighOrbit:  r = 10.0 * b.radius; break;
            case ArrivalMode::Rendezvous:
            default: r = massive ? 10.0 * b.radius : std::max(5.0 * b.radius, 2.0e4); break;
        }
        if (massive && body != Ephemeris::SUN && r > 0.5 * b.soi) r = 0.5 * b.soi;
        return r;
    }

    double departDv(const Vec3& v1, double t) const {
        if (O < 0) return (v1 - originState(t).velocity).length();
        double vinf = (v1 - rel(O, t).velocity).length();
        if (O_moon >= 0) {
            double dvO = std::max(0.0, std::sqrt(vinf * vinf + 2.0 * eph.body(O).GM / moonO_a) - moonO_v);
            return OrbitMath::escapeDv(park_r, park_v, dvO, eph.body(O_moon).GM);
        }
        double mu = eph.body(O).GM;
        if (park_P <= 0.0 || vinf < 1.0) return OrbitMath::escapeDv(park_r, park_v, vinf, mu);

        // Escaping from a parking orbit: the burn can only be tangential if
        // the departure asymptote lies close enough to the orbit plane.  Its
        // declination forces a plane change at the burn (classic "DLA" limit).
        Vec3   s_hat = (v1 - rel(O, t).velocity) / vinf;
        double sdec  = std::abs(s_hat.dot(park_h));
        double e     = 1.0 + park_r * vinf * vinf / mu;
        double s_inf = std::sin(std::acos(-1.0 / e));
        double x     = s_inf > 1e-9 ? sdec / s_inf : 1.0;
        double cos_b = x >= 1.0 ? 0.0 : std::sqrt(1.0 - x * x);
        double vp    = std::sqrt(vinf * vinf + 2.0 * mu / park_r);
        return std::sqrt(std::max(0.0, vp * vp + park_v * park_v - 2.0 * vp * park_v * cos_b));
    }

    // Excess speed relative to the leaf body after arriving at A.
    double leafVinf(const Vec3& v2, double t) const {
        double vinf = (v2 - rel(A, t).velocity).length();
        if (L == A) return vinf;
        double muA = eph.body(A).GM;
        double aL  = (eph.position(L, t) - eph.position(A, t)).length();
        return std::max(0.0, std::sqrt(vinf * vinf + 2.0 * muA / aL) - std::sqrt(muA / aL));
    }

    double arriveDv(const Vec3& v2, double t) const {
        double vinf = leafVinf(v2, t);
        if (station_keep) return vinf;
        return OrbitMath::captureDv(vinf, r_orb, eph.body(L).GM);
    }

    Vec3 centralArrivalPoint(double t_dep, double theta) const {
        Vec3 u = originState(t_dep).position.normalized();
        Vec3 w = nC.cross(u).normalized();
        return (u * std::cos(theta) + w * std::sin(theta)) * r_orb;
    }
    Vec3 centralCircularVel(const Vec3& r2) const {
        Vec3 n = req.arrival.retrograde ? -nC : nC;
        return n.cross(r2.normalized()) * std::sqrt(muC / r2.length());
    }

    // ── Candidate evaluation (patched conics) ────────────────────────────────

    Cand evalDirect(double t_dep, double tof) const {
        Cand c; c.kind = Kind::Direct; c.t_dep = t_dep; c.tof1 = tof; c.t_arr = t_dep + tof;
        if (tof <= 0.0) return c;
        StateVector o = originState(t_dep), a = rel(A, t_dep + tof);
        Vec3 v1, v2;
        if (!OrbitMath::solveLambert(o.position, a.position, tof, muC, nC, v1, v2)) return c;
        c.dv_dep = departDv(v1, t_dep);
        c.dv_arr = arriveDv(v2, t_dep + tof);
        c.dv = c.dv_dep + c.dv_arr;
        return c;
    }

    Cand evalOrbitChange(double t_dep, double tof, double theta) const {
        Cand c; c.kind = Kind::OrbitChange; c.t_dep = t_dep; c.tof1 = tof; c.theta = theta;
        c.t_arr = t_dep + tof;
        StateVector o = originState(t_dep);
        Vec3 r2 = centralArrivalPoint(t_dep, theta);
        Vec3 v1, v2;
        if (!OrbitMath::solveLambert(o.position, r2, tof, muC, nC, v1, v2)) return c;
        c.dv_dep = departDv(v1, t_dep);
        c.dv_arr = station_keep ? v2.length() : (v2 - centralCircularVel(r2)).length();
        c.dv = c.dv_dep + c.dv_arr;
        return c;
    }

    Cand evalFlyby(int B, double t_dep, double tof1, double tof2) const {
        Cand c; c.kind = Kind::Flyby; c.fb = B; c.t_dep = t_dep; c.tof1 = tof1; c.tof2 = tof2;
        c.t_arr = t_dep + tof1 + tof2;
        if (tof1 <= 0.0 || tof2 <= 0.0) return c;
        double t_fb = t_dep + tof1;
        StateVector o = originState(t_dep), b = rel(B, t_fb), a = rel(A, c.t_arr);
        Vec3 v1, v2, w1, w2;
        if (!OrbitMath::solveLambert(o.position, b.position, tof1, muC, nC, v1, v2)) return c;
        if (!OrbitMath::solveLambert(b.position, a.position, tof2, muC, nC, w1, w2)) return c;
        double rp;
        c.dv_dep = departDv(v1, t_dep);
        c.dv_mid = OrbitMath::flybyDv(v2 - b.velocity, w1 - b.velocity, eph.body(B).GM,
                                      minFlybyRadius(B), rp);
        c.dv_arr = arriveDv(w2, c.t_arr);
        c.dv = c.dv_dep + c.dv_mid + c.dv_arr;
        return c;
    }

    Cand evalBypass(const Vec3& W, double t_dep, double tof1, double tof2) const {
        Cand c; c.kind = Kind::BeltBypass; c.W = W; c.t_dep = t_dep; c.tof1 = tof1; c.tof2 = tof2;
        c.t_arr = t_dep + tof1 + tof2;
        if (tof1 <= 0.0 || tof2 <= 0.0) return c;
        StateVector o = originState(t_dep), a = rel(A, c.t_arr);
        Vec3 v1, v2, w1, w2;
        if (!OrbitMath::solveLambert(o.position, W, tof1, muC, nC, v1, v2)) return c;
        if (!OrbitMath::solveLambert(W, a.position, tof2, muC, nC, w1, w2)) return c;
        c.dv_dep = departDv(v1, t_dep);
        c.dv_mid = (w1 - v2).length();
        c.dv_arr = arriveDv(w2, c.t_arr);
        c.dv = c.dv_dep + c.dv_mid + c.dv_arr;
        return c;
    }

    Cand reeval(const Cand& c) const {
        switch (c.kind) {
            case Kind::Direct:      return evalDirect(c.t_dep, c.tof1);
            case Kind::Flyby:       return evalFlyby(c.fb, c.t_dep, c.tof1, c.tof2);
            case Kind::BeltBypass:  return evalBypass(c.W, c.t_dep, c.tof1, c.tof2);
            case Kind::OrbitChange: return evalOrbitChange(c.t_dep, c.tof1, c.theta);
        }
        return c;
    }

    double minFlybyRadius(int B) const {
        const auto& b = eph.body(B);
        std::string_view n = b.name;
        if (n == "Jupiter") return 1.5 * b.radius;    // radiation belts
        if (n == "Saturn")  return 2.5 * b.radius;    // main rings reach ~2.3 R
        if (n == "Uranus")  return 2.1 * b.radius;    // ring system
        if (n == "Neptune") return 1.3 * b.radius;
        if (b.kind == EphemBody::Kind::Planet) return 1.05 * b.radius + 1.0e5;  // atmosphere margin
        return std::max(b.radius + 1.0e5, 1.05 * b.radius);   // moons: ≥100 km altitude
    }

    // Local pattern search on (t_dep, tof1[, tof2]) minimising Δv.
    Cand refine(Cand c, double step_dep, double step1, double step2) const {
        if (!c.ok()) return c;
        double s[3] = { step_dep, step1, step2 };
        int dims = (c.kind == Kind::Flyby || c.kind == Kind::BeltBypass) ? 3 : 2;
        for (int round = 0; round < 7; ++round) {
            bool improved = true;
            for (int guard = 0; improved && guard < 12; ++guard) {
                improved = false;
                for (int d = 0; d < dims; ++d) {
                    for (double sg : { -1.0, 1.0 }) {
                        Cand n = c;
                        if (d == 0) n.t_dep += sg * s[0];
                        if (d == 1) n.tof1  += sg * s[1];
                        if (d == 2) n.tof2  += sg * s[2];
                        if (n.t_dep < t_dep_min || n.t_dep > t_dep_max) continue;
                        n = reeval(n);
                        if (n.ok() && n.dv < c.dv - 1e-3) { c = n; improved = true; }
                    }
                }
            }
            for (double& x : s) x *= 0.5;
        }
        return c;
    }

    // ── Plan construction ────────────────────────────────────────────────────

    RouteNode arrivalNode(const Vec3& v2, double t_arr) const {
        RouteNode n;
        n.kind = NodeKind::Arrive;
        n.t    = t_arr;
        n.body = L;
        n.r_target     = r_orb;
        n.station_keep = station_keep;
        n.retrograde   = req.arrival.retrograde;
        double sgn = req.arrival.retrograde ? -1.0 : 1.0;

        Vec3 s_hat;
        double vinf;
        if (L == A) {
            Vec3 vin = v2 - rel(A, t_arr).velocity;
            vinf  = vin.length();
            s_hat = vin.normalized();
        } else {
            // Moon destination: assume we catch it from behind along its orbit.
            StateVector ls = eph.state(L, t_arr), as = eph.state(A, t_arr);
            s_hat = (ls.velocity - as.velocity).normalized();
            vinf  = leafVinf(v2, t_arr);
        }
        if (station_keep) {
            n.aim    = -s_hat * r_orb;
            n.normal = nC;
            n.dv_est = vinf;
            return n;
        }
        Vec3 nref  = eph.orbitNormal(L) * sgn;
        Vec3 n_hat = OrbitMath::perpendicularTowards(s_hat, nref);
        Vec3 rp, vp;
        OrbitMath::approachPeriapsis(s_hat, n_hat, r_orb, std::max(vinf, 1.0), eph.body(L).GM, rp, vp);
        n.aim    = rp;
        n.normal = n_hat;
        n.dv_est = OrbitMath::captureDv(vinf, r_orb, eph.body(L).GM);
        return n;
    }

    std::string originName() const {
        if (O_moon >= 0) return eph.body(O_moon).name;
        if (O >= 0)      return eph.body(O).name;
        if (C == Ephemeris::SUN) return "Deep space";
        return std::string(eph.body(C).name) + " orbit";
    }

    RoutePlan build(const Cand& c) const {
        RoutePlan p;
        p.target_name  = req.target;
        p.target       = L;
        p.central      = C;
        p.frame_normal = nC;
        p.arrival      = req.arrival;
        p.t_plan       = t0;
        p.t_depart     = c.t_dep;
        p.t_arrive     = c.t_arr;
        p.dv_est       = c.dv;

        StateVector o = originState(c.t_dep);
        RouteNode dep;
        dep.kind   = NodeKind::Depart;
        dep.t      = c.t_dep;
        dep.body   = O;
        dep.dv_est = c.dv_dep;

        auto originVel = [&](const Vec3& v1) {
            return O >= 0 ? v1 - rel(O, c.t_dep).velocity : v1;
        };

        std::string arrow = " > ";
        switch (c.kind) {
        case Kind::Direct: {
            Vec3 v1, v2;
            OrbitMath::solveLambert(o.position, rel(A, c.t_arr).position, c.tof1, muC, nC, v1, v2);
            dep.v_rel = originVel(v1);
            p.nodes = { dep, arrivalNode(v2, c.t_arr) };
            p.kind_label = "Direct transfer";
            p.path_label = originName() + arrow + req.target;
            break;
        }
        case Kind::OrbitChange: {
            Vec3 r2 = centralArrivalPoint(c.t_dep, c.theta), v1, v2;
            OrbitMath::solveLambert(o.position, r2, c.tof1, muC, nC, v1, v2);
            dep.v_rel = originVel(v1);
            RouteNode arr;
            arr.kind = NodeKind::Arrive;
            arr.t    = c.t_arr;
            arr.body = C;
            arr.aim  = r2;
            arr.normal = req.arrival.retrograde ? -nC : nC;
            arr.r_target = r_orb;
            arr.station_keep = station_keep;
            arr.retrograde   = req.arrival.retrograde;
            arr.dv_est = c.dv_arr;
            p.nodes = { dep, arr };
            p.kind_label = "Orbit transfer";
            p.path_label = originName() + arrow + req.target + " orbit";
            break;
        }
        case Kind::Flyby: {
            double t_fb = c.t_dep + c.tof1;
            StateVector b = rel(c.fb, t_fb);
            Vec3 v1, v2, w1, w2;
            OrbitMath::solveLambert(o.position, b.position, c.tof1, muC, nC, v1, v2);
            OrbitMath::solveLambert(b.position, rel(A, c.t_arr).position, c.tof2, muC, nC, w1, w2);
            dep.v_rel = originVel(v1);

            Vec3 vin = v2 - b.velocity, vout = w1 - b.velocity;
            double mu = eph.body(c.fb).GM, rp;
            double dv_fb = OrbitMath::flybyDv(vin, vout, mu, minFlybyRadius(c.fb), rp);
            Vec3 n_hat = vin.cross(vout).normalized();
            if (n_hat.lengthSquared() < 0.5) n_hat = OrbitMath::perpendicularTowards(vin, nC);
            Vec3 rp_vec, vp_in;
            OrbitMath::approachPeriapsis(vin.normalized(), n_hat, rp, vin.length(), mu, rp_vec, vp_in);

            RouteNode fb;
            fb.kind     = NodeKind::Flyby;
            fb.t        = t_fb;
            fb.body     = c.fb;
            fb.aim      = rp_vec;
            fb.v_rel    = vp_in.normalized() * std::sqrt(vout.lengthSquared() + 2.0 * mu / rp);
            fb.normal   = n_hat;
            fb.r_target = rp;
            fb.dv_est   = dv_fb;
            p.nodes = { dep, fb, arrivalNode(w2, c.t_arr) };
            p.kind_label = std::string(eph.body(c.fb).name) + " gravity assist";
            p.path_label = originName() + arrow + eph.body(c.fb).name + " (flyby)" + arrow + req.target;
            break;
        }
        case Kind::BeltBypass: {
            Vec3 v1, v2, w1, w2;
            OrbitMath::solveLambert(o.position, c.W, c.tof1, muC, nC, v1, v2);
            OrbitMath::solveLambert(c.W, rel(A, c.t_arr).position, c.tof2, muC, nC, w1, w2);
            dep.v_rel = originVel(v1);
            RouteNode dsm;
            dsm.kind   = NodeKind::DeepSpace;
            dsm.t      = c.t_dep + c.tof1;
            dsm.body   = C;
            dsm.aim    = c.W;
            dsm.v_rel  = w1;
            dsm.dv_est = c.dv_mid;
            p.nodes = { dep, dsm, arrivalNode(w2, c.t_arr) };
            p.kind_label = c.W.z >= 0 ? "Belt bypass (over the plane)" : "Belt bypass (under the plane)";
            p.path_label = originName() + arrow + "high-latitude burn" + arrow + req.target;
            break;
        }
        }
        if (p.nodes.size() >= 2) p.nodes.front().dv_est = c.dv_dep;
        return p;
    }

    // ── Torch routes (continuous thrust) ─────────────────────────────────────

    // Orbit (or stand-off) state to arrive in, relative to the destination,
    // on the side facing the incoming ship (u = direction of travel).
    void torchArrival(const Vec3& u, Vec3& aim, Vec3& v_rel, Vec3& n) const {
        double sgn = req.arrival.retrograde ? -1.0 : 1.0;
        n = (central_target ? nC : (L == Ephemeris::SUN ? Vec3{0, 0, 1} : eph.orbitNormal(L))) * sgn;
        if (station_keep) { aim = -u * r_orb; v_rel = {}; return; }
        // Arrive beside the body, already moving along the orbit: the point
        // where circular velocity n × r̂ points the way the ship is going.
        // (Aiming at the point under the ship would mean dropping straight
        // down and turning sideways at the bottom — through the surface.)
        Vec3 u_p = u - n * u.dot(n);
        Vec3 aim_hat = u_p.length() > 1e-6 ? u_p.normalized().cross(n).normalized()
                                           : OrbitMath::perpendicularTowards(n, -u);
        aim   = aim_hat * r_orb;
        v_rel = n.cross(aim_hat) * std::sqrt(eph.body(L).GM / r_orb);
    }

    // Burn–coast–flip–burn from the origin at t_dep, arriving after T.
    // Field-free burns on top of a two-body coast about the planning body.
    bool torchEval(double t_dep, double T, double& dv, double& t1, double& t2) const {
        const DriveSpec& d = req.drive;
        StateVector o = originState(t_dep);
        Vec3 rd, vd;
        OrbitMath::propagateKepler(o.position, o.velocity, T, muC, rd, vd);
        StateVector Ls = central_target ? StateVector{} : rel(L, t_dep + T);
        Vec3 u = (Ls.position - o.position).normalized();
        Vec3 aim, v_rel, n;
        torchArrival(u, aim, v_rel, n);
        Vec3 A, B;
        bool ok = OrbitMath::solveBurnCoastBurn(Ls.position + aim - rd, Ls.velocity + v_rel - vd, T,
                                                req.ship_mass, d.thrust, d.exhaust_vel, A, B, t1, t2,
                                                TORCH_DECEL_FRAC);
        dv = A.length() + B.length();
        return ok;
    }

    RoutePlan buildTorch(double t_dep, double T, double dv, double t1, double t2) const {
        RoutePlan p;
        p.target_name  = req.target;
        p.target       = L;
        p.central      = C;
        p.frame_normal = nC;
        p.arrival      = req.arrival;
        p.t_plan       = t0;
        p.t_depart     = t_dep;
        p.t_arrive     = t_dep + T;
        p.dv_est       = dv;
        p.torch        = true;

        StateVector o  = originState(t_dep);
        StateVector Ls = central_target ? StateVector{} : rel(L, t_dep + T);
        Vec3 aim, v_rel, n;
        torchArrival((Ls.position - o.position).normalized(), aim, v_rel, n);

        RouteNode dep;
        dep.kind   = NodeKind::Depart;
        dep.t      = t_dep;
        dep.body   = -1;
        dep.dv_est = dv;
        RouteNode arr;
        arr.kind     = NodeKind::Arrive;
        arr.t        = t_dep + T;
        arr.body     = L;
        arr.aim      = aim;
        arr.v_rel    = v_rel;
        arr.normal   = n;
        arr.r_target = r_orb;
        arr.station_keep = station_keep;
        arr.retrograde   = req.arrival.retrograde;
        p.nodes = { dep, arr };

        double coast = (T - t1 - t2) / T;
        p.kind_label = coast > 0.1 ? "Torch: burn, coast, flip, burn" : "Torch: burn, flip, burn";
        p.path_label = originName() + " > " + req.target;
        return p;
    }
};

bool sameRoute(const Cand& a, const Cand& b, double window) {
    if (a.kind != b.kind || a.fb != b.fb) return false;
    double tol = std::max(0.02 * window, 0.03 * (a.t_arr - a.t_dep));
    return std::abs(a.t_dep - b.t_dep) < tol && std::abs(a.t_arr - b.t_arr) < tol;
}

} // namespace

// ── Entry point ───────────────────────────────────────────────────────────────

std::vector<RoutePlan> planRoutes(const RouteRequest& req, std::string& error,
                                  const std::atomic<bool>* cancel,
                                  std::atomic<float>* progress)
{
    auto cancelled = [&] { return cancel && cancel->load(); };
    auto report    = [&](float f) { if (progress) progress->store(f); };

    Planner P(req);
    const auto& eph = P.eph;
    P.t0 = req.t_now;

    P.L = eph.find(req.target);
    if (P.L < 0) { error = "Unknown destination: " + req.target; return {}; }

    // ── Where are we, where are we going? ────────────────────────────────────
    auto ship_chain = eph.dominantChain(req.ship_pos, P.t0);
    auto tgt_chain  = eph.chain(P.L);
    size_t common = 0;
    while (common < ship_chain.size() && common < tgt_chain.size() &&
           ship_chain[common] == tgt_chain[common]) ++common;
    P.C   = ship_chain[common - 1];
    P.muC = eph.body(P.C).GM;

    StateVector cs = eph.state(P.C, P.t0);
    P.ship_r0 = req.ship_pos - cs.position;
    P.ship_v0 = req.ship_vel - cs.velocity;

    if (ship_chain.size() > common) {
        P.O = ship_chain[common];
        int park_body = P.O;
        if (ship_chain.size() > common + 1) {
            P.O_moon  = ship_chain[common + 1];
            park_body = P.O_moon;
            StateVector ms = eph.state(P.O_moon, P.t0), os = eph.state(P.O, P.t0);
            P.moonO_a = (ms.position - os.position).length();
            P.moonO_v = (ms.velocity - os.velocity).length();
        }
        StateVector ps = eph.state(park_body, P.t0);
        Vec3 r = req.ship_pos - ps.position, v = req.ship_vel - ps.velocity;
        P.park_r = r.length();
        P.park_v = v.length();
        double mu = eph.body(park_body).GM;
        double energy = 0.5 * P.park_v * P.park_v - mu / P.park_r;
        Vec3 h = r.cross(v);
        if (energy < 0.0 && P.park_v > 1.0 && h.length() / (P.park_r * P.park_v) > 0.3) {
            double a = -mu / (2.0 * energy);
            P.park_P = Constants::TWO_PI * std::sqrt(a * a * a / mu);
            P.park_h = h.normalized();
        }
    }

    P.central_target = (P.L == P.C);
    if (!P.central_target) P.A = tgt_chain[common];
    P.station_keep = !eph.isMassive(P.L);
    P.r_orb = P.orbitRadius(P.L, req.arrival.mode);

    if (P.central_target && !eph.isMassive(P.C)) { error = "Nothing to orbit there."; return {}; }
    if (!P.central_target && P.station_keep &&
        (req.ship_pos - eph.position(P.L, P.t0)).length() < 20.0 * P.r_orb + 1.0e7) {
        error = "Already alongside " + req.target + ".";
        return {};
    }

    // Prograde reference for the planning frame.
    if (P.C == Ephemeris::SUN)  P.nC = {0, 0, 1};
    else if (P.A >= 0)          P.nC = eph.orbitNormal(P.A);
    else if (P.O >= 0)          P.nC = eph.orbitNormal(P.O);
    else {
        Vec3 h = P.ship_r0.cross(P.ship_v0);
        P.nC = h.length() > 1.0 ? h.normalized() : Vec3{0, 0, 1};
    }

    // ── Search windows ───────────────────────────────────────────────────────
    P.r_o = P.originState(P.t0).position.length();
    P.r_t = P.central_target ? P.r_orb : P.rel(P.A, P.t0).position.length();
    P.tH  = OrbitMath::hohmannTime(P.r_o, P.r_t, P.muC);
    // Mean orbital periods (semi-major axes, not today's distances — Earth at
    // perihelion would otherwise shorten the synodic period noticeably).
    auto meanRadius = [&](int body, double fallback) {
        return (body >= 0 && eph.body(body).el && eph.body(body).parent == P.C) ? eph.body(body).el->a : fallback;
    };
    double a_o = meanRadius(P.O, P.r_o);
    double a_t = P.central_target ? P.r_t : meanRadius(P.A, P.r_t);
    double P_o = Constants::TWO_PI * std::sqrt(a_o * a_o * a_o / P.muC);
    double P_t = Constants::TWO_PI * std::sqrt(a_t * a_t * a_t / P.muC);
    double syn_rate = std::abs(1.0 / P_o - 1.0 / P_t);
    double synodic  = syn_rate > 1e-15 ? 1.0 / syn_rate : 2.2 * YEAR;

    double prep = 600.0;
    if (P.park_P > 0.0) prep = std::max(prep, std::min(P.park_P, 0.05 * P.tH));
    P.t_dep_min = P.t0 + std::max(prep, req.min_lead_s);
    double wait = req.max_wait_s > 0.0
                ? req.max_wait_s
                : std::clamp(P.central_target ? P_o : 1.2 * synodic, 0.05 * P.tH + 3600.0, 2.6 * YEAR);
    P.t_dep_max = P.t_dep_min + wait;

    std::vector<Cand> all;
    all.reserve(20000);

    // ── Direct / orbit-change grid ───────────────────────────────────────────
    const int N_dep = wait < 2.0 * DAY ? 8 : 64;
    const int N_tof = 48;
    const double tof_lo = 0.2 * P.tH, tof_hi = 1.8 * P.tH;
    auto lerp = [](double a, double b, int i, int n) { return n <= 1 ? a : a + (b - a) * i / (n - 1); };

    for (int i = 0; i < N_dep && !cancelled(); ++i) {
        double td = lerp(P.t_dep_min, P.t_dep_max, i, N_dep);
        for (int j = 0; j < N_tof; ++j) {
            double tof = lerp(tof_lo, tof_hi, j, N_tof);
            if (P.central_target) {
                for (int k = 0; k < 9; ++k) {
                    Cand c = P.evalOrbitChange(td, tof, (60.0 + 30.0 * k) * Constants::DEG2RAD);
                    if (c.ok()) all.push_back(c);
                }
            } else {
                Cand c = P.evalDirect(td, tof);
                if (c.ok()) all.push_back(c);
            }
        }
        report(0.10f * (i + 1) / N_dep);
    }
    if (cancelled()) return {};
    if (all.empty()) { error = "No transfer found in the search window."; return {}; }

    double step_dep = (P.t_dep_max - P.t_dep_min) / std::max(1, N_dep - 1);
    double step_tof = (tof_hi - tof_lo) / (N_tof - 1);
    auto bestOf = [](const std::vector<Cand>& v, auto pred) {
        const Cand* b = nullptr;
        for (const auto& c : v) if (pred(c) && (!b || c.dv < b->dv)) b = &c;
        return b;
    };
    const Cand* best_direct = bestOf(all, [](const Cand&) { return true; });
    Cand best_direct_ref = P.refine(*best_direct, step_dep, step_tof, 0.0);

    // ── Single gravity assists ───────────────────────────────────────────────
    std::vector<Cand> fb_best;   // refined best per flyby body
    if (!P.central_target) {
        std::vector<int> flyby_bodies;
        double gm_min = (P.C == Ephemeris::SUN) ? 1e13 : 1e11;
        double r_lo = std::min(P.r_o, P.r_t), r_hi = std::max(P.r_o, P.r_t);
        for (int b : eph.children(P.C)) {
            if (b == P.O || b == P.A || !eph.isMassive(b) || eph.body(b).GM < gm_min) continue;
            double rb = P.rel(b, P.t0).position.length();
            if (rb < 0.35 * r_lo || rb > 1.7 * r_hi) continue;
            flyby_bodies.push_back(b);
        }
        const int Nd = 28, N1 = 14, N2 = 14;
        for (size_t bi = 0; bi < flyby_bodies.size() && !cancelled(); ++bi) {
            int B = flyby_bodies[bi];
            double rb  = P.rel(B, P.t0).position.length();
            double th1 = OrbitMath::hohmannTime(P.r_o, rb, P.muC);
            double th2 = OrbitMath::hohmannTime(rb, P.r_t, P.muC);
            std::vector<Cand> local;
            for (int i = 0; i < Nd; ++i) {
                double td = lerp(P.t_dep_min, P.t_dep_max, i, Nd);
                for (int j = 0; j < N1; ++j) {
                    double t1 = lerp(0.25 * th1, 1.6 * th1, j, N1);
                    for (int k = 0; k < N2; ++k) {
                        double t2 = lerp(0.25 * th2, 1.6 * th2, k, N2);
                        Cand c = P.evalFlyby(B, td, t1, t2);
                        if (c.ok()) local.push_back(c);
                    }
                }
                if (cancelled()) return {};
            }
            if (!local.empty()) {
                const Cand* b = bestOf(local, [](const Cand&) { return true; });
                fb_best.push_back(P.refine(*b, (P.t_dep_max - P.t_dep_min) / (Nd - 1),
                                           1.35 * th1 / (N1 - 1), 1.35 * th2 / (N2 - 1)));
                all.insert(all.end(), local.begin(), local.end());
            }
            report(0.10f + 0.20f * (float)(bi + 1) / (float)flyby_bodies.size());
        }
    }

    // ── Belt bypass (out-of-plane deep-space manoeuvre) ──────────────────────
    std::vector<Cand> bypass_best;
    if (P.C == Ephemeris::SUN && !P.central_target) {
        double r_lo = std::min(P.r_o, P.r_t) / Constants::AU;
        double r_hi = std::max(P.r_o, P.r_t) / Constants::AU;
        if (r_lo < 2.0 && r_hi > 2.0) {
            double r_w = (r_hi > 3.6 ? 2.75 : 1.9) * Constants::AU;
            // Where does the best direct arc cross r_w?
            StateVector o = P.originState(best_direct_ref.t_dep);
            Vec3 v1, v2, X = o.position;
            Vec3 a_pos = P.rel(P.A, best_direct_ref.t_arr).position;
            if (OrbitMath::solveLambert(o.position, a_pos, best_direct_ref.tof1, P.muC, P.nC, v1, v2)) {
                for (int s = 1; s <= 128; ++s) {
                    Vec3 r, v;
                    OrbitMath::propagateKepler(o.position, v1, best_direct_ref.tof1 * s / 128.0, P.muC, r, v);
                    X = r;
                    if (r.length() >= r_w) break;
                }
            }
            Vec3 dir_xy = Vec3{X.x, X.y, 0.0}.normalized();
            double H = 0.12 * r_w;
            double T = best_direct_ref.tof1;
            for (double hs : { 1.5, 2.5 }) {
                for (double sg : { 1.0, -1.0 }) {
                    Vec3 W = dir_xy * r_w + Vec3{0, 0, sg * hs * H};
                    std::vector<Cand> local;
                    double td_lo = std::max(P.t_dep_min, best_direct_ref.t_dep - 0.12 * wait);
                    double td_hi = std::min(P.t_dep_max, best_direct_ref.t_dep + 0.12 * wait);
                    for (int i = 0; i < 12; ++i) {
                        double td = lerp(td_lo, td_hi, i, 12);
                        for (int j = 0; j < 10; ++j) {
                            double t1 = lerp(0.2 * T, 0.8 * T, j, 10);
                            for (int k = 0; k < 10; ++k) {
                                double t2 = lerp(0.3 * T, 1.2 * T, k, 10);
                                Cand c = P.evalBypass(W, td, t1, t2);
                                if (c.ok()) local.push_back(c);
                            }
                        }
                        if (cancelled()) return {};
                    }
                    if (!local.empty()) {
                        const Cand* b = bestOf(local, [](const Cand&) { return true; });
                        bypass_best.push_back(P.refine(*b, (td_hi - td_lo) / 11.0, 0.6 * T / 9.0, 0.9 * T / 9.0));
                        all.insert(all.end(), local.begin(), local.end());
                    }
                }
            }
        }
    }
    report(0.35f);

    // ── Pick ballistic finalists ─────────────────────────────────────────────
    const DriveSpec& drive = req.drive;
    double dv_avail = drive.dvAvailable(req.ship_mass);
    auto affordable = [&](double dv) { return dv_avail <= 0.0 || dv <= 0.97 * dv_avail; };

    double best_dv = INF;
    for (const auto& c : all) best_dv = std::min(best_dv, c.dv);
    for (const auto& c : fb_best) best_dv = std::min(best_dv, c.dv);
    best_dv = std::min(best_dv, best_direct_ref.dv);
    double cap = std::max(1.75 * best_dv, best_dv + 6000.0);

    std::vector<Cand> finalists;
    double window = P.t_dep_max - P.t_dep_min;
    // Ballistic options slower than twice a Hohmann transfer are dropped
    // (bar the most efficient direct one): with a torch drive nobody flies a
    // century-long gravity-assist tour, and those are the slowest to simulate.
    double max_tof = 2.0 * P.tH;
    auto add = [&](const Cand& c) {
        if (!c.ok() || !affordable(c.dv)) return;
        if (!finalists.empty() && c.t_arr - c.t_dep > max_tof) return;
        for (const auto& f : finalists) if (sameRoute(f, c, window)) return;
        finalists.push_back(c);
    };
    add(best_direct_ref);
    {   // fastest ballistic under the cap, and a "brisk" middle ground
        const Cand* fast = nullptr; const Cand* brisk = nullptr;
        double mid_cap = best_dv + 0.5 * (cap - best_dv);
        for (const auto& c : all) {
            if (c.dv <= cap && (!fast || c.t_arr < fast->t_arr)) fast = &c;
            if (c.dv <= mid_cap && (!brisk || c.t_arr < brisk->t_arr)) brisk = &c;
        }
        if (fast)  add(*fast);
        if (brisk) add(*brisk);
    }
    std::sort(fb_best.begin(), fb_best.end(), [](const Cand& a, const Cand& b) { return a.dv < b.dv; });
    for (size_t i = 0; i < fb_best.size() && i < 2; ++i)
        if (fb_best[i].dv <= cap) add(fb_best[i]);
    std::sort(bypass_best.begin(), bypass_best.end(), [](const Cand& a, const Cand& b) { return a.dv < b.dv; });
    for (size_t i = 0; i < bypass_best.size() && i < 2; ++i) add(bypass_best[i]);
    if (finalists.size() > 7) finalists.resize(7);

    std::vector<RoutePlan> to_fly;
    for (const auto& c : finalists) to_fly.push_back(P.build(c));

    // ── Torch routes: shortest flight for several propellant budgets ─────────
    if (drive.thrust > 0.0 && drive.exhaust_vel > 0.0 && dv_avail > 0.0 && !P.central_target) {
        double flip  = drive.turn_rate > 0.0 ? Constants::PI / drive.turn_rate : 0.0;
        double t_dep = P.t0 + std::max({ 600.0, flip + 60.0, req.min_lead_s });
        double a0    = drive.thrust / req.ship_mass;
        double d0    = (P.rel(P.L, t_dep).position - P.originState(t_dep).position).length();
        double Tb    = 2.0 * std::sqrt(d0 / a0);                       // field-free brachistochrone
        double T_hi  = std::max(4.0 * Tb, std::min(P.tH, 3.0 * YEAR));
        const int N  = 80;
        std::vector<double> Ts, dvs;
        for (int i = 0; i < N && !cancelled(); ++i) {
            double T = 0.5 * Tb * std::pow(T_hi / (0.5 * Tb), (double)i / (N - 1));
            double dv, t1, t2;
            bool ok = P.torchEval(t_dep, T, dv, t1, t2);
            Ts.push_back(T);
            dvs.push_back(ok ? dv : INF);
        }
        std::vector<double> picked;
        for (double frac : { 0.85, 0.45, 0.2, 0.08 }) {
            double budget = frac * dv_avail;
            int k = -1;
            for (int i = 0; i < N; ++i) if (dvs[(size_t)i] <= budget) { k = i; break; }
            if (k < 0) continue;
            // Refine the shortest feasible flight time between grid points.
            double lo = k > 0 ? Ts[(size_t)k - 1] : 0.5 * Ts[0], hi = Ts[(size_t)k];
            for (int it = 0; it < 12; ++it) {
                double mid = 0.5 * (lo + hi), dv, t1, t2;
                if (P.torchEval(t_dep, mid, dv, t1, t2) && dv <= budget) hi = mid; else lo = mid;
            }
            bool dup = false;
            for (double q : picked) if (std::abs(q - hi) < 0.03 * hi) dup = true;
            if (dup) continue;
            picked.push_back(hi);
            double dv, t1, t2;
            P.torchEval(t_dep, hi, dv, t1, t2);
            to_fly.push_back(P.buildTorch(t_dep, hi, dv, t1, t2));
        }
    }
    report(0.4f);

    // ── Fly every finalist through the N-body simulator ──────────────────────
    // Each candidate flies (and is assessed) independently, so they run in
    // parallel: the wait is the slowest single route rather than the sum.
    ShipState start{ req.ship_pos, req.ship_vel, req.ship_att, req.ship_mass };
    std::atomic<int> n_done{0};
    auto flyOne = [&](RoutePlan plan) {
        SimOutcome sim = simulateRoute(plan, start, P.t0, drive, cancel);
        plan.simulated = true;
        plan.sim_ok    = sim.ok;
        plan.sim_note  = sim.note;
        plan.dv_sim    = sim.dv;
        plan.tcm_count = sim.tcm_count;
        plan.prop_est_kg  = sim.prop_used;
        plan.prop_left_kg = sim.mass_end - drive.dry_mass;
        plan.burn_time    = sim.burn_time;
        if (sim.ok) { plan.t_arrive = sim.t_arrive; plan.t_depart = sim.t_depart; }
        plan.hazard = assessHazard(plan, sim.samples, sim.ok ? sim.t_arrive : plan.t_arrive);
        // Drawn path starts at the departure burn — not the wait in parking orbit.
        {
            std::vector<TrajSample> flight;
            for (const auto& x : sim.samples)
                if (x.t >= plan.t_depart - 60.0 || &x == &sim.samples.back()) flight.push_back(x);
            plan.path = decimateSamples(flight, 3000);
        }
        for (const auto& x : plan.path) {
            if (x.t > plan.t_arrive) break;
            double sp = (x.vel - eph.state(P.C, x.t).velocity).length();
            plan.peak_speed = std::max(plan.peak_speed, sp);
        }
        report(0.4f + 0.6f * (float)(++n_done) / (float)to_fly.size());
        return plan;
    };
    std::vector<std::future<RoutePlan>> jobs;
    for (auto& plan : to_fly)
        jobs.push_back(std::async(std::launch::async, flyOne, std::move(plan)));
    std::vector<RoutePlan> plans;
    for (auto& j : jobs) plans.push_back(j.get());
    if (cancelled()) return {};

    // ── Tag Fastest / Most efficient / Safest among routes that flew ─────────
    RoutePlan *eff = nullptr, *fast = nullptr, *safe = nullptr;
    for (auto& p : plans) {
        if (!p.sim_ok) continue;
        if (!eff  || p.prop_est_kg < eff->prop_est_kg) eff = &p;
        if (!fast || p.t_arrive < fast->t_arrive)      fast = &p;
        bool safer = !safe || p.hazard.p_total < 0.95 * safe->hazard.p_total ||
                     (p.hazard.p_total <= 1.05 * safe->hazard.p_total && p.prop_est_kg < safe->prop_est_kg);
        if (safer) safe = &p;
    }
    if (eff)  eff->tags  |= TAG_EFFICIENT;
    if (fast) fast->tags |= TAG_FASTEST;
    if (safe) safe->tags |= TAG_SAFEST;
    if (!eff) error = "Every candidate route failed in simulation.";

    auto rank = [](const RoutePlan& p) {
        if (p.tags & TAG_FASTEST)   return 0;
        if (p.tags & TAG_EFFICIENT) return 1;
        if (p.tags & TAG_SAFEST)    return 2;
        return p.sim_ok ? 3 : 4;
    };
    std::stable_sort(plans.begin(), plans.end(), [&](const RoutePlan& a, const RoutePlan& b) {
        int ra = rank(a), rb = rank(b);
        if (ra != rb) return ra < rb;
        return a.prop_est_kg < b.prop_est_kg;
    });
    report(1.0f);
    return plans;
}

// ── Background job ────────────────────────────────────────────────────────────

RoutePlannerJob::~RoutePlannerJob() {
    cancel();
    join();
}

void RoutePlannerJob::join() {
    if (m_thread.joinable()) m_thread.join();
}

void RoutePlannerJob::cancel() {
    m_cancel.store(true);
}

void RoutePlannerJob::start(const RouteRequest& req) {
    cancel();
    join();
    m_req = req;
    m_routes.clear();
    m_error.clear();
    m_cancel.store(false);
    m_finished.store(false);
    m_progress.store(0.f);
    m_running.store(true);
    m_thread = std::thread([this] {
        auto started = std::chrono::steady_clock::now();
        std::string err;
        auto routes = planRoutes(m_req, err, &m_cancel, &m_progress);
        if (!m_cancel.load()) {
            m_routes = std::move(routes);
            m_error  = std::move(err);
            m_last_duration.store(std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
            m_finished.store(true);
        }
        m_running.store(false);
    });
}
