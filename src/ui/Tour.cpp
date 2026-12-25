#include "ui/Tour.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include "astronomy/OrbitalMechanics.hpp"
#include "physics/Constants.hpp"
#include "ui/InspectorPanel.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

constexpr double kFlight = 4.0, kStay = 6.5;  // s
constexpr std::size_t kMostStops = 14;

constexpr struct { const char* name; const char* fact; } kFacts[] = {
    {"Sun", "It holds more than 99.8 % of the mass of the whole Solar System."},
    {"Mercury", "From one sunrise to the next takes 176 Earth days."},
    {"Venus", "The hottest planet: about 465 \u00b0C, day and night."},
    {"Earth", "The only place known to have life."},
    {"Moon", "It drifts away from the Earth by 3.8 cm every year."},
    {"Mars", "Its volcano Olympus Mons is about 22 km high."},
    {"Jupiter", "Its Great Red Spot is a storm wider than the Earth."},
    {"Saturn", "Its main rings are about 270,000 km across, but mostly only some 10 m thick."},
    {"Uranus", "It rolls around the Sun on its side, tilted by 98 degrees."},
    {"Neptune", "The fastest winds of any planet blow here, at about 2,000 km/h."},
    {"Pluto", "The probe New Horizons flew past in 2015."},
    {"Vesta", "The brightest asteroid in our sky."},
    {"Bennu", "The probe OSIRIS-REx brought a piece of it to Earth in 2023."},
    {"Comet 67P", "In 2014 Philae landed here, the first landing ever on a comet."},
    {"Io", "The most volcanically active world in the Solar System."},
    {"Europa", "There is probably an ocean under its ice."},
    {"Ganymede", "The largest moon in the Solar System."},
    {"Titan", "The only moon with a thick atmosphere."}};

bool isStop(const Body& b, const VisualsMap& visuals) {
    const auto it = visuals.find(b.id);
    return it != visuals.end() && !it->second.isParticle && !it->second.hidden && b.radius > 0.0;
}

const Body* find(const PhysicsWorld& world, uint64_t id) {
    const auto it = std::find_if(world.bodies.begin(), world.bodies.end(), [id](const Body& b) { return b.id == id; });
    return it == world.bodies.end() ? nullptr : &*it;
}

// For reading at a glance: 139,828 km, 1.39 million km, 5.1 AU.
std::string length(double m) {
    char text[40];
    const double km = m / 1000.0;
    if (km < 100.0) std::snprintf(text, sizeof(text), "%.2g km", km);
    else if (km < 1.0e6) {
        const int whole = static_cast<int>(std::lround(km));
        if (whole < 1000) std::snprintf(text, sizeof(text), "%d km", whole);
        else std::snprintf(text, sizeof(text), "%d,%03d km", whole / 1000, whole % 1000);
    } else if (km < 1.0e7) std::snprintf(text, sizeof(text), "%.3g million km", km / 1.0e6);
    else return DistanceText(m);
    return text;
}

std::string inSentence(const std::string& name) {
    return name == "Sun" || name == "Earth" || name == "Moon" ? "the " + name : name;
}

std::string describe(const Body& body, const PhysicsWorld& world, const VisualsMap& visuals) {
    const CelestialVisuals& v = visuals.at(body.id);
    char mass[64] = "";
    if (v.name == "Sun" || v.name == "Earth") mass[0] = 0;  // they are the measure
    else if (body.mass > 0.01 * SOLAR_MASS) std::snprintf(mass, sizeof(mass), ", %.3g x the mass of the Sun", body.mass / SOLAR_MASS);
    else if (body.mass > 1.0e-3 * EARTH_MASS) std::snprintf(mass, sizeof(mass), ", %.3g x the mass of the Earth", body.mass / EARTH_MASS);
    std::string text = std::string(CelestialTypeName(v.type)) + mass + ", " + length(2.0 * body.radius) + " across.";
    if (const Body* primary = FindDominantAttractor(body, world)) {
        const OrbitalElements e = ComputeOrbitalElements(body, *primary, world.gravityScale);
        const auto name = visuals.find(primary->id);
        if (e.isBound && name != visuals.end()) text += "\nGoes round " + inSentence(name->second.name) + " in " + DurationText(e.orbitalPeriodS) + ", " + length(e.distanceM) + " away.";
    }
    for (const auto& f : kFacts) if (v.name == f.name) text += std::string("\n") + f.fact;
    return text;
}

double ease(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

}

bool Tour::Possible(const PhysicsWorld& world, const VisualsMap& visuals) {
    return std::count_if(world.bodies.begin(), world.bodies.end(), [&](const Body& b) { return isStop(b, visuals); }) > 1;
}

void Tour::Start(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera, uint64_t followedId) {
    Stop();
    if (!Possible(world, visuals)) return;
    std::vector<const Body*> bodies;
    for (const Body& b : world.bodies) if (isStop(b, visuals)) bodies.push_back(&b);
    if (bodies.size() > kMostStops) {  // the heaviest, still in their own order
        std::vector<double> masses;
        for (const Body* b : bodies) masses.push_back(b->mass);
        std::nth_element(masses.begin(), masses.begin() + (kMostStops - 1), masses.end(), std::greater<>());
        const double least = masses[kMostStops - 1];
        bodies.erase(std::remove_if(bodies.begin(), bodies.end(), [least](const Body* b) { return b->mass < least; }), bodies.end());
        bodies.resize(std::min(bodies.size(), kMostStops));
    }
    for (const Body* b : bodies) stops_.push_back(b->id);
    stops_.push_back(0);
    home_ = {followedId, camera.position, std::min(camera.viewportWidth, camera.viewportHeight) / camera.zoom, camera.rotation, camera.elevation};
    homePerspective_ = camera.perspective;
    at_ = 0;
    time_ = 0.0;
    from_ = home_;
    to_ = viewOf(stops_[0], world, visuals);
    caption_ = {};
}

Tour::View Tour::viewOf(uint64_t id, const PhysicsWorld& world, const VisualsMap& visuals) const {
    if (id == 0) return home_;
    const Body& body = *find(world, id);
    const CelestialVisuals& v = visuals.at(id);
    View view{id, body.position, body.radius * v.visualScale / v.modelBodyFraction / 0.22, home_.rotation, 0.3};
    // From where most of the lit side can be seen.
    const Body* star = NearestStar(body.position, LuminousStars(world.bodies, visuals));
    if (star && star->id != id) {
        const glm::dvec3 light = star->position - body.position;
        view.rotation = std::atan2(light.y, light.x) + 0.5 * PI + 0.8;
    }
    return view;
}

void Tour::next(const PhysicsWorld& world, const VisualsMap& visuals) {
    from_ = to_;
    while (++at_ < stops_.size() && stops_[at_] != 0) {
        const Body* body = find(world, stops_[at_]);
        if (body && isStop(*body, visuals)) break;  // it may have been swallowed meanwhile
    }
    to_ = viewOf(stops_[at_], world, visuals);
    time_ = 0.0;
}

double Tour::SpeedFactor(double timeScale) const {
    static constexpr double kGentle = 3600.0;  // an hour per second
    return active() && timeScale > kGentle ? kGentle / timeScale : 1.0;
}

bool Tour::Update(const PhysicsWorld& world, const VisualsMap& visuals, Camera3D& camera, double realDt) {
    if (!active()) return false;
    time_ += realDt;
    if (time_ > kFlight + (stops_[at_] != 0 ? kStay : 0.0)) {
        if (stops_[at_] == 0) {
            Stop();
            caption_ = {};
            camera.position = to_.at;
            camera.zoom = std::min(camera.viewportWidth, camera.viewportHeight) / to_.width;
            camera.rotation = home_.rotation;
            camera.elevation = home_.elevation;
            camera.perspective = homePerspective_;
            return true;
        }
        next(world, visuals);
    }
    for (View* v : {&from_, &to_}) {
        if (const Body* b = v->id != 0 ? find(world, v->id) : nullptr) v->at = b->position;
    }
    // The smoothest way to pan and zoom at once, after van Wijk and Nuij (2003): far apart, it backs off first.
    const double t = ease(time_ / kFlight), w0 = from_.width, w1 = to_.width, distance = glm::length(to_.at - from_.at);
    double part = t, width = w0 * std::pow(w1 / w0, t);
    if (distance > 1.0e-3 * std::max(w0, w1)) {
        static constexpr double kRho2 = 2.0;
        const double rho = std::sqrt(kRho2), spread = kRho2 * kRho2 * distance * distance;
        const double r0 = -std::asinh((w1 * w1 - w0 * w0 + spread) / (2.0 * w0 * kRho2 * distance));
        const double r1 = -std::asinh((w1 * w1 - w0 * w0 - spread) / (2.0 * w1 * kRho2 * distance));
        const double r = r0 + t * (r1 - r0);
        width = w0 * std::cosh(r0) / std::cosh(r);
        part = w0 / (kRho2 * distance) * (std::cosh(r0) * std::tanh(r) - std::sinh(r0));
    }
    if (t >= 1.0) part = 1.0, width = w1;
    if (t <= 0.0) part = 0.0;
    camera.position = part < 0.5 ? from_.at + part * (to_.at - from_.at) : to_.at - (1.0 - part) * (to_.at - from_.at);  // exact at both ends
    camera.zoom = std::min(camera.viewportWidth, camera.viewportHeight) / width;
    camera.perspective = true;
    camera.roll = 0.0;
    camera.rotation = from_.rotation + t * std::remainder(to_.rotation - from_.rotation, 2.0 * PI);
    camera.elevation = from_.elevation + t * (to_.elevation - from_.elevation);
    if (stops_[at_] != 0) to_.rotation += 0.04 * realDt;  // drifts on, so that there is always something moving

    const Body* here = stops_[at_] != 0 ? find(world, stops_[at_]) : nullptr;
    const double since = time_ - 0.75 * kFlight, left = kFlight + kStay - time_;
    caption_.opacity = here ? static_cast<float>(std::clamp(std::min(since, left) / 0.5, 0.0, 1.0)) : 0.0f;
    if (here && caption_.opacity > 0.0f) {
        caption_.title = visuals.at(here->id).name;
        caption_.text = describe(*here, world, visuals);
    }
    return false;
}

}
