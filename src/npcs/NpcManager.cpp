#include "npcs/NpcManager.hpp"
#include "npcs/NpcBase.hpp"
#include "npcs/NpcSupply.hpp"
#include "npcs/NpcSupplyShip.hpp"
#include "math/Constants.hpp"
#include "math/route/Ephemeris.hpp"
#include "Solar-system-builder/physics/KeplerSolver.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <sstream>
#include <cstdio>

// ── Simplified trajectory planner for NPC supply ships ──────────────────────
// Unlike the player's RoutePlanner (which does Lambert solves, gravity assists,
// and N-body verification), supply ships use a simple burn-coast-flip-burn
// torch transfer.  Good enough for autonomous logistics.

namespace {

// Generate a simple torch transfer trajectory between two bodies.
// The ship departs from a circular parking orbit around `fromBody`,
// burns continuously to intercept `toBody`, flips, and brakes into orbit.
// Returns a vector of TrajSample points (solar frame) that can be fed
// directly into WorldLine::setSamples().
std::vector<TrajSample> planNpcTransfer(
    const Ephemeris& eph, int fromBody, int toBody, double t_depart)
{
    std::vector<TrajSample> samples;

    // Departure body state
    StateVector from_sv = eph.state(fromBody, t_depart);
    // Destination body state (estimate arrival ~2-3 days later for nearby,
    // up to a week for distant)
    double dist = (from_sv.position - eph.position(toBody, t_depart)).length();
    // Torch transfer time: at 0.5g avg accel, t ≈ sqrt(2*d/a)
    double avg_accel = 200.0;  // m/s² — modest torch
    double transfer_time = std::max(86400.0, std::sqrt(2.0 * dist / avg_accel));
    // Cap at 30 days
    transfer_time = std::min(transfer_time, 30.0 * 86400.0);
    double t_arrive = t_depart + transfer_time;

    StateVector to_sv = eph.state(toBody, t_arrive);

    // Depart from circular parking orbit (10% above surface) around fromBody
    double from_r = std::max(from_sv.radius * 1.1, 1.0e6);
    Vec3 from_orbit_pos = from_sv.position + Vec3{from_r, 0.0, 0.0};
    double from_v_circ = std::sqrt(std::max(1e8, from_sv.GM) / from_r);
    Vec3 from_orbit_vel = from_sv.velocity + Vec3{0.0, from_v_circ, 0.0};

    // Arrive at circular parking orbit around toBody
    double to_r = std::max(to_sv.radius * 1.1, 1.0e6);
    Vec3 to_orbit_pos = to_sv.position + Vec3{to_r, 0.0, 0.0};
    double to_v_circ = std::sqrt(std::max(1e8, to_sv.GM) / to_r);
    Vec3 to_orbit_vel = to_sv.velocity + Vec3{0.0, to_v_circ, 0.0};

    // Midpoint (coast phase)
    double t_mid = (t_depart + t_arrive) * 0.5;
    Vec3 mid_pos = (from_orbit_pos + to_orbit_pos) * 0.5;
    Vec3 mid_vel = (to_orbit_pos - from_orbit_pos) / (transfer_time * 0.5);

    // Number of samples: enough for smooth interpolation
    int n_samples = std::max(20, (int)(transfer_time / 3600.0)); // ~2 per hour
    double burn_frac = 0.3; // 30% of time burning each way

    for (int i = 0; i <= n_samples; ++i) {
        double frac = (double)i / n_samples;
        double t = t_depart + transfer_time * frac;
        TrajSample s;
        s.t = t;

        if (frac <= burn_frac) {
            // First burn phase: accelerating toward destination
            double u = frac / burn_frac; // 0..1 within burn
            u = u * u; // quadratic profile for constant accel
            s.pos = from_orbit_pos + (mid_pos - from_orbit_pos) * u;
            s.vel = from_orbit_vel + (mid_vel - from_orbit_vel) * u;
            s.thrust = 1.0f;
        } else if (frac <= 1.0 - burn_frac) {
            // Coast phase
            double u = (frac - burn_frac) / (1.0 - 2.0 * burn_frac); // 0..1 within coast
            s.pos = mid_pos + (to_orbit_pos - mid_pos) * u;
            s.vel = mid_vel + (to_orbit_vel - mid_vel) * u;
            s.thrust = 0.0f;
        } else {
            // Second burn phase: braking into orbit
            double u = (frac - (1.0 - burn_frac)) / burn_frac; // 0..1 within burn
            u = u * u;
            s.pos = mid_pos + (to_orbit_pos - mid_pos) + (to_orbit_pos - (mid_pos + (to_orbit_pos - mid_pos))) * u;
            s.vel = mid_vel + (to_orbit_vel - mid_vel) + (to_orbit_vel - (mid_vel + (to_orbit_vel - mid_vel))) * u;
            s.thrust = 1.0f;
        }
        samples.push_back(s);
    }

    return samples;
}

// Create a circular orbit WorldLine segment around a body
std::vector<TrajSample> planNpcOrbit(
    const Ephemeris& eph, int bodyIdx, double t_start, double duration)
{
    std::vector<TrajSample> samples;
    StateVector sv = eph.state(bodyIdx, t_start);
    double r = std::max(sv.radius * 1.1, 1.0e6);
    double v_circ = std::sqrt(std::max(1e8, sv.GM) / r);

    // Orbital period
    double period = 2.0 * Constants::PI * r / v_circ;
    int n_samples = std::max(12, (int)(duration / std::max(period / 12.0, 3600.0)));

    for (int i = 0; i <= n_samples; ++i) {
        double t = t_start + duration * i / n_samples;
        double angle = Constants::TWO_PI * (t - t_start) / period;
        Vec3 r_rel{ r * std::cos(angle), r * std::sin(angle), 0.0 };
        Vec3 v_rel{ -v_circ * std::sin(angle), v_circ * std::cos(angle), 0.0 };

        // Solar frame
        StateVector body_now = eph.state(bodyIdx, t);
        TrajSample s;
        s.t = t;
        s.pos = body_now.position + r_rel;
        s.vel = body_now.velocity + v_rel;
        s.thrust = 0.0f;
        samples.push_back(s);
    }
    return samples;
}

} // anonymous namespace

// ── NpcManager implementation ─────────────────────────────────────────────────

NpcManager::NpcManager() {}

void NpcManager::init(const SolarSystem& sys, double t0) {
    const auto& eph = Ephemeris::instance();

    // Define bases on planets. Each base gets a role appropriate to its world.
    struct BaseDef {
        std::string name;
        std::string planet;
        BaseRole role;
    };

    std::vector<BaseDef> definitions = {
        { "Helios Station",  "Mercury", BaseRole::Mining },    // Close to sun, fuel extraction
        { "Venus Port",      "Venus",   BaseRole::Trading },   // Hub between inner planets
        { "Earth Dock",      "Earth",   BaseRole::Trading },   // Major trading hub
        { "Olympus Base",    "Mars",    BaseRole::Mining },    // Mining world
        { "Jove Research",   "Jupiter", BaseRole::Research },  // Gas giant research
        { "Titan Outpost",   "Saturn",  BaseRole::Research },  // Moon research (Titan)
        { "Ice Forward",     "Neptune", BaseRole::Outpost },   // Remote outpost
    };

    for (auto& base : m_bases) {
        for (int i = 0; i < 5; ++i) {
            SupplyType t = static_cast<SupplyType>(i);
            double cap = 100000.0; // 100 tonnes per supply type
            // Customise capacity by role
            if (def.role == BaseRole::Mining) {
                if (t == SupplyType::Fuel) cap = 200000.0;
                if (t == SupplyType::Parts) cap = 150000.0;
            } else if (def.role == BaseRole::Research) {
                if (t == SupplyType::Science) cap = 200000.0;
                if (t == SupplyType::Water) cap = 150000.0;
            } else if (def.role == BaseRole::Trading) {
                cap = 150000.0; // balanced
            }
            // Outposts have small storage
            if (def.role == BaseRole::Outpost) cap = 50000.0;

            base->setCapacity(t, cap);
            base->setInventory(t, cap * 0.5); // start at 50%
        }
    }

    // Create bases from definitions
    for (const auto& def : definitions) {
        auto base = std::make_unique<NpcBase>(def.name, def.planet, def.role);
        // Set capacities and initial inventory
        for (int i = 0; i < 5; ++i) {
            SupplyType t = static_cast<SupplyType>(i);
            double cap = 100000.0; // 100 tonnes per supply type
            // Customise capacity by role
            if (def.role == BaseRole::Mining) {
                if (t == SupplyType::Fuel) cap = 200000.0;
                if (t == SupplyType::Parts) cap = 150000.0;
            } else if (def.role == BaseRole::Research) {
                if (t == SupplyType::Science) cap = 200000.0;
                if (t == SupplyType::Water) cap = 150000.0;
            } else if (def.role == BaseRole::Trading) {
                cap = 150000.0; // balanced
            }
            // Outposts have small storage
            if (def.role == BaseRole::Outpost) cap = 50000.0;

            base->setCapacity(t, cap);
            base->setInventory(t, cap * 0.5); // start at 50%
        }
        m_bases.push_back(std::move(base));
    }

    // Log base creation
    std::printf("\n=== NPC Economy Initialised ===\n");
    for (const auto& base : m_bases) {
        std::printf("  %s on %s [%s]\n",
            base->name().c_str(), base->planet().c_str(),
            std::string(baseRoleName(base->role())).c_str());
    }
    std::printf("===========================\n");
}

void NpcManager::tick(double dt, double sim_t, const SolarSystem& sys) {
    const auto& eph = Ephemeris::instance();

    // ── Tick all bases ────────────────────────────────────────────────────
    for (auto& base : m_bases) {
        base->tick(dt);
    }

    // ── Tick supply ships ─────────────────────────────────────────────────
    for (auto& ship : m_supplyShips) {
        // Advance ship along its WorldLine
        if (ship->phase() == NpcSupplyShip::Phase::EnRoute) {
            if (auto at = ship->arrivalTime(); at.has_value() && sim_t >= at.value()) {
                // Arrived!
                handleArrival(*ship, sim_t);
            }
        } else if (ship->phase() == NpcSupplyShip::Phase::Unloading) {
            // Unloading takes a short while; then search for new runs
            ship->setPhase(NpcSupplyShip::Phase::Searching);
        } else if (ship->phase() == NpcSupplyShip::Phase::Searching) {
            // Already handled in dispatch below
        }
    }

    // ── Dispatch new supply runs ──────────────────────────────────────────
    m_dispatchCooldown -= (int)(dt / (60.0 / Constants::SIM_SPEED)); // count in ~1 sim-min ticks
    if (m_dispatchCooldown <= 0) {
        m_dispatchCooldown = DISPATCH_INTERVAL;
        dispatchSupplyRun(sim_t, sys);
    }

    // ── Update visible contacts ───────────────────────────────────────────
    // (Called from main.cpp; we just keep m_visibleContacts in sync)
}

const RoutePlan* NpcManager::getRoute(int fromIdx, int toIdx) const {
    if (fromIdx < 0 || toIdx < 0 || fromIdx >= (int)m_bases.size() || toIdx >= (int)m_bases.size())
        return nullptr;
    int key = (fromIdx << 8) | toIdx;
    for (const auto& entry : m_routeCache) {
        if (((entry.plan ? (entry.plan->nodes.empty() ? -1 : entry.plan->nodes.front().body) << 8 |
              (entry.plan->nodes.empty() ? -1 : entry.plan->nodes.back().body)) == key)) {
            return entry.plan.get();
        }
    }
    return nullptr;
}

double NpcManager::marketPrice(SupplyType t) const {
    if (m_bases.empty()) return 1.0;
    double total_deficit = 0.0;
    double total_surplus = 0.0;
    for (const auto& base : m_bases) {
        if (base->needs(t)) total_deficit += 1.0;
        if (base->hasSurplus(t)) total_surplus += 1.0;
    }
    // Price is higher when more bases need it and fewer have surplus
    double n = (double)m_bases.size();
    return 1.0 + (total_deficit / std::max(n, 1.0)) * 5.0
                  - (total_surplus / std::max(n, 1.0)) * 2.0;
}

void NpcManager::ensureRoute(int fromIdx, int toIdx, double sim_t, const SolarSystem& sys) {
    if (fromIdx < 0 || toIdx < 0 || fromIdx >= (int)m_bases.size() || toIdx >= (int)m_bases.size())
        return;
    if (fromIdx == toIdx) return; // same base, no route needed

    const auto& eph = Ephemeris::instance();

    // Check if we already have a valid cached route
    int key = (fromIdx << 8) | toIdx;
    for (auto& entry : m_routeCache) {
        // Simple key matching: check if this entry is for the same from→to
        // We use a different approach: just check by brute force
    }

    // Get body indices for the two bases
    const NpcBase* fromBase = base(fromIdx);
    const NpcBase* toBase = base(toIdx);
    if (!fromBase || !toBase) return;

    int fromBody = eph.find(fromBase->planet());
    int toBody = eph.find(toBase->planet());
    if (fromBody < 0 || toBody < 0) return;

    // Build a simple RoutePlan from our trajectory planner
    auto route = std::make_unique<RoutePlan>();
    route->target_name = toBase->planet();
    route->target = toBody;
    route->central = eph.body(fromBody).parent >= 0 ? eph.body(fromBody).parent : Ephemeris::SUN;
    route->frame_normal = eph.orbitNormal(fromBody);
    route->arrival = { ArrivalMode::HighOrbit, false };
    route->torch = true;
    route->simulated = true;
    route->sim_ok = true;

    // Generate trajectory samples
    double t_depart = sim_t + 3600.0; // depart 1 sim-hour from now
    route->t_depart = t_depart;
    route->t_plan = sim_t;

    auto samples = planNpcTransfer(eph, fromBody, toBody, t_depart);
    route->path = std::move(samples);
    route->t_arrive = route->path.back().t;

    // Estimate Δv from the trajectory
    if (route->path.size() >= 2) {
        Vec3 dv = route->path.back().vel - route->path.front().vel;
        route->dv_est = dv.length();
        route->dv_sim = dv_est;
    }

    route->kind_label = "Torch transfer";
    route->path_label = fromBase->planet() + " > " + toBase->planet();

    // Cache the route
    bool found = false;
    for (auto& entry : m_routeCache) {
        // Reuse existing slot if it's expired
        if (entry.plan && entry.validUntil < sim_t) {
            entry.plan = std::move(route);
            entry.validUntil = sim_t + 7.0 * 86400.0; // valid for 1 sim-week
            found = true;
            break;
        }
    }
    if (!found) {
        RouteEntry e;
        e.plan = std::move(route);
        e.validUntil = sim_t + 7.0 * 86400.0;
        m_routeCache.push_back(std::move(e));
    }
}

void NpcManager::dispatchSupplyRun(double sim_t, const SolarSystem& sys) {
    const auto& eph = Ephemeris::instance();

    // Find the best surplus→deficit pair
    int bestFrom = -1, bestTo = -1;
    SupplyType bestSupply = SupplyType::Fuel;
    double bestScore = 0.0;

    for (int i = 0; i < (int)m_bases.size(); ++i) {
        for (int j = 0; j < (int)m_bases.size(); ++j) {
            if (i == j) continue;
            for (int s = 0; s < 5; ++s) {
                SupplyType st = static_cast<SupplyType>(s);
                if (m_bases[i]->hasSurplus(st) && m_bases[j]->needs(st)) {
                    // Score: how much surplus × how urgent the need
                    double surplus = m_bases[i]->inventory(st) - m_bases[i]->capacity(st) * 0.7;
                    double need = m_bases[j]->capacity(st) * 0.3 - m_bases[j]->inventory(st);
                    double score = surplus * need / 1e6; // normalise

                    // Penalise distant routes
                    int fromBody = eph.find(m_bases[i]->planet());
                    int toBody = eph.find(m_bases[j]->planet());
                    if (fromBody >= 0 && toBody >= 0) {
                        double dist = (eph.position(fromBody, sim_t) - eph.position(toBody, sim_t)).length();
                        score /= (1.0 + dist / Constants::AU); // closer routes preferred
                    }

                    if (score > bestScore) {
                        bestScore = score;
                        bestFrom = i;
                        bestTo = j;
                        bestSupply = st;
                    }
                }
            }
        }
    }

    if (bestFrom < 0 || bestTo < 0) return; // No useful dispatch found

    // Check if there's already a ship en route between these bases for this supply
    for (const auto& ship : m_supplyShips) {
        if (ship->originBase() == bestFrom && ship->destBase() == bestTo
            && ship->cargo(bestSupply) > 0) {
            return; // Already have a ship on this run
        }
    }

    // Check if there's an idle/searching ship available
    int shipIdx = -1;
    for (int i = 0; i < (int)m_supplyShips.size(); ++i) {
        if (m_supplyShips[i]->phase() == NpcSupplyShip::Phase::Idle ||
            m_supplyShips[i]->phase() == NpcSupplyShip::Phase::Searching) {
            shipIdx = i;
            break;
        }
    }

    // If no idle ship, spawn a new one (cap at 6 ships)
    if (shipIdx < 0 && (int)m_supplyShips.size() < 6) {
        // Spawn a new supply ship at the origin base
        std::string name = "Supply-" + std::to_string((int)m_supplyShips.size() + 1);

        int fromBody = eph.find(m_bases[bestFrom]->planet());
        if (fromBody < 0) return;

        // Create the ship in orbit around the origin base's planet
        WorldLine wl;
        StateVector from_sv = eph.state(fromBody, sim_t);
        double r = std::max(from_sv.radius * 1.1, 1.0e6);
        double v_circ = std::sqrt(std::max(1e8, from_sv.GM) / r);
        Vec3 r_rel{ r, 0.0, 0.0 };
        Vec3 v_rel{ 0.0, v_circ, 0.0 };
        wl.setRails(sim_t, fromBody, r_rel, v_rel, sim_t);

        auto ship = std::make_unique<NpcSupplyShip>(std::move(name), std::move(wl), bestFrom, bestTo);
        ship->setPhase(NpcSupplyShip::Phase::Searching);
        shipIdx = (int)m_supplyShips.size();
        m_supplyShips.push_back(std::move(ship));
    }

    if (shipIdx < 0) return; // No available ship

    // Ensure we have a route
    ensureRoute(bestFrom, bestTo, sim_t, sys);

    // Load cargo onto the ship
    auto& ship = m_supplyShips[shipIdx];
    double loadAmount = std::min(
        m_bases[bestFrom]->inventory(bestSupply),
        std::min(ship->cargoCapacity() * 0.8, m_bases[bestFrom]->inventory(bestSupply))
    );

    // Also load other surplus supplies
    for (int s = 0; s < 5; ++s) {
        SupplyType st = static_cast<SupplyType>(s);
        if (m_bases[bestFrom]->hasSurplus(st)) {
            double remainingCap = ship->cargoCapacity() - ship->totalCargo();
            double load = std::min(m_bases[bestFrom]->inventory(st), remainingCap);
            load = std::min(load, m_bases[bestFrom]->inventory(st) * 0.5); // don't empty the base
            if (load > 0) {
                ship->setCargo(st, ship->cargo(st) + load);
                m_bases[bestFrom]->setInventory(st, m_bases[bestFrom]->inventory(st) - load);
            }
        }
    }

    // Set up the route
    int fromBody = eph.find(m_bases[bestFrom]->planet());
    int toBody = eph.find(m_bases[bestTo]->planet());
    if (fromBody < 0 || toBody < 0) return;

    // Generate trajectory and set it on the ship
    auto samples = planNpcTransfer(eph, fromBody, toBody, sim_t);
    ship->history().setSamples(samples);
    ship->setArrivalTime(samples.back().t);
    ship->setPhase(NpcSupplyShip::Phase::EnRoute);
    ship->setCargoCapacity(50000.0);

    std::printf("[NPC] Dispatched %s: %s → %s with %s\n",
        ship->name().c_str(),
        m_bases[bestFrom]->name().c_str(),
        m_bases[bestTo]->name().c_str(),
        supplyName(bestSupply).data());
}

void NpcManager::handleArrival(NpcSupplyShip& ship, double sim_t) {
    // Unload cargo at destination
    int destIdx = ship.destBase();
    if (destIdx < 0 || destIdx >= (int)m_bases.size()) {
        ship->setPhase(NpcSupplyShip::Phase::Idle);
        return;
    }

    auto& destBase = m_bases[destIdx];
    for (int s = 0; s < 5; ++s) {
        SupplyType st = static_cast<SupplyType>(s);
        double cargo = ship.cargo(st);
        if (cargo > 0) {
            // Add to destination inventory (capped at capacity)
            double space = destBase->capacity(st) - destBase->inventory(st);
            double delivered = std::min(cargo, space);
            destBase->setInventory(st, destBase->inventory(st) + delivered);
            ship->setCargo(st, cargo - delivered); // undelivered cargo stays on ship
        }
    }

    // Set ship to orbit around destination
    const auto& eph = Ephemeris::instance();
    int destBody = eph.find(destBase->planet());
    if (destBody >= 0) {
        StateVector sv = eph.state(destBody, sim_t);
        double r = std::max(sv.radius * 1.1, 1.0e6);
        double v_circ = std::sqrt(std::max(1e8, sv.GM) / r);
        Vec3 r_rel{ r, 0.0, 0.0 };
        Vec3 v_rel{ 0.0, v_circ, 0.0 };
        ship.history().setRails(sim_t, destBody, r_rel, v_rel, sim_t);
    }

    ship->setOriginBase(destIdx); // ship is now at destination
    ship->setPhase(NpcSupplyShip::Phase::Unloading);

    std::printf("[NPC] %s arrived at %s\n",
        ship->name().c_str(), destBase->name().c_str());
}

void NpcManager::updateVisibleContacts(double sim_t, const Vec3& observerPos) {
    // Clear and repopulate visible contacts from supply ships
    m_visibleContacts.clear();
    for (const auto& ship : m_supplyShips) {
        // Only add ships that are observable (light has reached the observer)
        if (ship->observedFrom(observerPos, sim_t).has_value()) {
            m_visibleContacts.push_back(*ship);
        }
    }
}
