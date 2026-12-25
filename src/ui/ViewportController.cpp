#include "ui/ViewportController.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <limits>
#include <vector>

#include "physics/Constants.hpp"
#include "physics/Vectors.hpp"
#include "rendering/CelestialOverlayRenderer.hpp"
#include "rendering/MapOverlay.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

constexpr float kMinPickRadiusPx = 8.0f;
constexpr double kDragThresholdPx = 4.0;  // smaller movements are a shaky click
constexpr double kScrollStep = 1.15;
constexpr double kShiftGrowthPerSecond = 2.0;
constexpr float kGizmoPx = 84.0f, kGrabPx = 9.0f;
constexpr float kSmallestScale = 0.1f, kLargestScale = 1000.0f;  // as in the Inspector
constexpr double kMinMassScale = 1.0e-6, kMaxMassScale = 1.0e6;

const Body* find(const PhysicsWorld& world, uint64_t id) {
    const auto it = std::find_if(world.bodies.begin(), world.bodies.end(), [id](const Body& b) { return b.id == id; });
    return it == world.bodies.end() ? nullptr : &*it;
}

std::string nameOf(uint64_t id, const VisualsMap& visuals) {
    const auto it = visuals.find(id);
    return it != visuals.end() ? it->second.name : "Debris";
}

const CelestialVisuals* visualsOf(uint64_t id, const VisualsMap& visuals) {
    const auto it = visuals.find(id);
    return it != visuals.end() ? &it->second : nullptr;
}

float drawnRadiusPx(const Body& body, const VisualsMap& visuals, const Camera3D& camera) {
    const CelestialVisuals* v = visualsOf(body.id, visuals);
    return std::max(static_cast<float>(body.radius * (v ? v->visualScale : 1.0f) * camera.zoom * camera.Project(body.position).scale), MinPixelRadius(v ? v->type : CelestialType::Custom));
}

bool isLocked(uint64_t id, const VisualsMap& visuals) {
    const CelestialVisuals* v = visualsOf(id, visuals);
    return v && v->locked;
}

// From the pivot to the tip of an axis handle, px. Shorter if the axis points towards the viewer or away.
glm::vec2 axisOnScreen(const Camera3D& camera, int axis) {
    const glm::dvec3 seen = AxisLock{axis, false}.Direction() * camera.axes();
    return kGizmoPx * glm::vec2(seen.x, -seen.y);
}

constexpr int kRingPoints = 48;
// A point of the ring around an axis, and whether it is on the near side.
std::pair<glm::vec2, bool> ringPoint(const Camera3D& camera, int axis, int i) {
    const double angle = 2.0 * PI * i / kRingPoints;
    glm::dvec3 p(0.0);
    p[(axis + 1) % 3] = std::cos(angle);
    p[(axis + 2) % 3] = std::sin(angle);
    const glm::dvec3 seen = p * camera.axes();
    return {kGizmoPx * glm::vec2(seen.x, -seen.y), seen.z >= -1.0e-6};
}

float toSegment(glm::vec2 p, glm::vec2 a, glm::vec2 b) {
    const glm::vec2 way = b - a;
    const float length2 = glm::dot(way, way);
    return glm::length(p - a - (length2 > 0.0f ? std::clamp(glm::dot(p - a, way) / length2, 0.0f, 1.0f) : 0.0f) * way);
}

ImVec2 vec(glm::vec2 v) { return {v.x, v.y}; }

void outlinedText(ImDrawList& list, glm::vec2 position, ImU32 color, const char* text) {
    list.AddText(vec(position + glm::vec2(1.0f, 1.0f)), IM_COL32(0, 0, 0, 220), text);
    list.AddText(vec(position), color, text);
}

}

uint64_t PickBody(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera, glm::vec2 screenPos) {
    uint64_t best = 0;
    double bestDistance = std::numeric_limits<double>::infinity();
    bool bestIsNebula = true;
    for (const Body& body : world.bodies) {
        const CelestialVisuals* v = visualsOf(body.id, visuals);
        if (v && (v->hidden || v->locked)) continue;
        const Camera3D::Point p = camera.Project(body.position);
        if (!p.inFront) continue;
        const double distance = glm::length(camera.ToScreen(p) - screenPos);
        if (distance > std::max(drawnRadiusPx(body, visuals, camera), kMinPickRadiusPx)) continue;
        // A nebula can fill the view, so anything inside it takes priority.
        const bool isNebula = v && v->type == CelestialType::Nebula;
        if (best && (isNebula != bestIsNebula ? isNebula : distance >= bestDistance)) continue;
        best = body.id;
        bestDistance = distance;
        bestIsNebula = isNebula;
    }
    return best;
}

bool ViewportController::CancelDrag() {
    const bool active = HoldsTime() || flying_;
    spawn_.reset();
    if (transform_) applyTransform(true);
    transform_.reset();
    grabbed_ = flying_ = false;
    return active;
}

void ViewportController::Update(const Context& c) {
    // Bodies can vanish in collisions.
    finished_.reset();
    movedIds_.clear();
    if (hasOthers()) {
        std::unordered_set<uint64_t> left;
        for (const Body& body : c.world.bodies) if (others_.count(body.id)) left.insert(body.id);
        others_ = std::move(left);
    }
    if (!find(c.world, selectedId)) {
        selectedId = 0;
        grabbed_ = false;
    }
    if (!find(c.world, followedId)) followedId = 0;
    // GLFW reports every button as released when the window loses focus; that must not launch a body.
    if (!c.isViewportFocused) CancelDrag();

    if (transform_) {  // it has the mouse and the keys to itself
        updateTransform(c);
        lastMouse_ = c.input.GetMousePos() - c.viewportOrigin;
        return;
    }
    if (flying_) updateFlight(c);
    else updateCamera(c);
    if (c.isViewportFocused) updateShortcuts(c);
    triggeredAt_.reset();
    const bool leftTurnsCamera = cameraDrag_ != CameraDrag::None && cameraButton_ == GLFW_MOUSE_BUTTON_LEFT;
    if (flying_ || leftTurnsCamera || transform_) {
        // The mouse is busy.
    } else if (mode == ToolMode::Trigger && !HoldsTime()) {
        if (c.isViewportHovered && c.input.WasMousePressed(GLFW_MOUSE_BUTTON_LEFT)) {
            triggeredAt_ = c.camera.ScreenToPlane(glm::vec2(c.input.GetMousePos() - c.viewportOrigin), c.camera.position.z);
        }
    } else if (spawn_ || (mode == ToolMode::Spawn && !grabbed_)) updateSpawn(c);
    else updateSelect(c);
    lastMouse_ = c.input.GetMousePos() - c.viewportOrigin;
}

void ViewportController::updateCamera(const Context& c) {
    const Input& input = c.input;
    const glm::dvec2 mouse = input.GetMousePos() - c.viewportOrigin;
    const bool shift = input.IsKeyDown(GLFW_KEY_LEFT_SHIFT) || input.IsKeyDown(GLFW_KEY_RIGHT_SHIFT);
    const bool alt = input.IsKeyDown(GLFW_KEY_LEFT_ALT) || input.IsKeyDown(GLFW_KEY_RIGHT_ALT);
    const auto start = [&](int button, CameraDrag what) {
        if (cameraDrag_ != CameraDrag::None || !c.isViewportHovered || !input.WasMousePressed(button)) return;
        cameraDrag_ = what;
        cameraButton_ = button;
        lastMouse_ = mouse;
    };
    if (cameraDrag_ != CameraDrag::None && !input.IsMouseDown(cameraButton_)) cameraDrag_ = CameraDrag::None;
    start(GLFW_MOUSE_BUTTON_MIDDLE, shift ? CameraDrag::Pan : CameraDrag::Orbit);
    start(GLFW_MOUSE_BUTTON_RIGHT, CameraDrag::Pan);
    if (alt && !HoldsTime()) start(GLFW_MOUSE_BUTTON_LEFT, CameraDrag::Orbit);  // for touchpads
    if (cameraDrag_ == CameraDrag::Pan && mouse != lastMouse_) {
        followedId = 0;
        c.camera.PanByScreenDelta(glm::vec2(mouse - lastMouse_));
    } else if (cameraDrag_ == CameraDrag::Orbit && mouse != lastMouse_) {
        c.camera.OrbitByScreenDelta(glm::vec2(mouse - lastMouse_));
    }
    const double scroll = input.GetScrollDelta().y;
    if (scroll != 0.0 && c.isViewportHovered && !spawn_) {  // while aiming, the wheel changes the mass
        c.camera.ZoomAtScreenPos(std::pow(kScrollStep, scroll), glm::vec2(mouse));
    }
}

void ViewportController::ToggleFly(Camera3D& camera) {
    if (!flying_) CancelDrag();
    flying_ = !flying_;
    if (!flying_) return;
    followedId = 0;
    camera.perspective = true;
    flySpeed_ = 0.5;
}

void ViewportController::updateFlight(const Context& c) {
    const Input& input = c.input;
    if (input.WasMousePressed(GLFW_MOUSE_BUTTON_LEFT) || input.WasKeyPressed(GLFW_KEY_ENTER)) {
        flying_ = false;
        return;
    }
    static constexpr double kTurnPerPixel = 0.0025;
    const glm::dvec2 moved = input.GetMousePos() - c.viewportOrigin - lastMouse_;
    c.camera.LookAround(-moved.x * kTurnPerPixel, moved.y * kTurnPerPixel);
    flySpeed_ = std::clamp(flySpeed_ * std::pow(kScrollStep, input.GetScrollDelta().y), 1.0e-6, 1.0e6);

    const auto held = [&input](int a, int b) { return input.IsKeyDown(a) || input.IsKeyDown(b); };
    const glm::dvec3 way = static_cast<double>(held(GLFW_KEY_S, GLFW_KEY_DOWN) - held(GLFW_KEY_W, GLFW_KEY_UP)) * c.camera.Toward() +
                           static_cast<double>(held(GLFW_KEY_D, GLFW_KEY_RIGHT) - held(GLFW_KEY_A, GLFW_KEY_LEFT)) * c.camera.Right() +
                           static_cast<double>(held(GLFW_KEY_E, GLFW_KEY_PAGE_UP) - held(GLFW_KEY_Q, GLFW_KEY_PAGE_DOWN)) * c.camera.Up();
    const double boost = held(GLFW_KEY_LEFT_SHIFT, GLFW_KEY_RIGHT_SHIFT) ? 5.0 : 1.0;
    c.camera.position += way * (boost * flySpeed_ * c.realDt * glm::length(c.camera.Eye() - c.camera.position));
}

void ViewportController::updateSpawn(const Context& c) {
    const glm::dvec2 mouse = c.input.GetMousePos() - c.viewportOrigin;
    if (!spawn_) {
        if (!preset || !c.isViewportHovered || !c.input.WasMousePressed(GLFW_MOUSE_BUTTON_LEFT)) return;
        spawn_.emplace();
        spawn_->body = ObjectCatalog::MakeBody(*preset, c.camera.ScreenToPlane(glm::vec2(mouse), c.camera.position.z));
        spawnMassScale_ = 1.0;
        pressPos_ = mouse;
    } else {  // in the first frame the wheel still zoomed
        spawnMassScale_ *= std::pow(kScrollStep, c.input.GetScrollDelta().y);
    }
    SpawnDrag& s = *spawn_;

    if (c.input.IsKeyDown(GLFW_KEY_LEFT_SHIFT) || c.input.IsKeyDown(GLFW_KEY_RIGHT_SHIFT)) {
        spawnMassScale_ *= std::pow(kShiftGrowthPerSecond, c.realDt);
    }
    spawnMassScale_ = std::clamp(spawnMassScale_, kMinMassScale, kMaxMassScale);
    SetMass(s.body, preset->massKg * spawnMassScale_);

    // A drag as long as the distance to the attractor gives circular-orbit speed, at every zoom level.
    const Body* attractor = Orbits::DominantAttractor(c.world, s.body.position);
    double secondsPerDrag = 10.0 * c.time.timeScale;
    if (attractor) {
        const double r = std::max(glm::length(s.body.position - attractor->position), attractor->radius);
        const double mu = G * c.world.gravityScale * attractor->mass;
        if (mu > 0.0) secondsPerDrag = std::sqrt(r * r * r / mu);
    }
    const bool dragged = glm::length(mouse - pressPos_) >= kDragThresholdPx;
    const glm::dvec3 drag = c.camera.ScreenToPlane(glm::vec2(mouse), s.body.position.z) - s.body.position;
    s.relativeVelocity = dragged && secondsPerDrag > 0.0 ? drag * (velocityMultiplier / secondsPerDrag)
                                                         : glm::dvec3(0.0);
    s.body.velocity = s.relativeVelocity + (attractor ? attractor->velocity : glm::dvec3(0.0));
    s.attractorName = attractor ? nameOf(attractor->id, c.visuals) : "";

    if (c.input.IsMouseDown(GLFW_MOUSE_BUTTON_LEFT)) {
        s.path = Orbits::Predict(c.world, s.body, c.time.fixedDt);
        return;
    }
    selectedId = c.world.AddBody(s.body);
    c.visuals[selectedId] = ObjectCatalog::MakeVisuals(*preset, selectedId);
    spawn_.reset();
}

void ViewportController::updateSelect(const Context& c) {
    const glm::dvec2 mouse = c.input.GetMousePos() - c.viewportOrigin;
    if (c.isViewportHovered && c.input.WasMousePressed(GLFW_MOUSE_BUTTON_LEFT)) {
        if (const auto handle = handleAt(c, glm::vec2(mouse))) {
            beginTransform(c, handle->kind, mouse, handle->lock, true);
            return;
        }
        const uint64_t id = PickBody(c.world, c.visuals, c.camera, glm::vec2(mouse));
        const bool more = c.input.IsKeyDown(GLFW_KEY_LEFT_SHIFT) || c.input.IsKeyDown(GLFW_KEY_RIGHT_SHIFT);
        collapse_ = false;
        if (more) {
            if (id != 0) ToggleSelected(id);
        } else if (id != 0 && IsSelected(id)) {
            collapse_ = hasOthers();  // unless it turns out to be a drag of them all
            if (collapse_ && id != selectedId) {
                others_.insert(selectedId);
                others_.erase(id);
                othersOf_ = id;
            }
            selectedId = id;
        } else {
            others_.clear();
            selectedId = id;
        }
        grabbed_ = id != 0 && IsSelected(id);
        pressPos_ = mouse;
    }
    if (!grabbed_) return;
    if (!c.input.IsMouseDown(GLFW_MOUSE_BUTTON_LEFT)) {
        if (collapse_) others_.clear();
        grabbed_ = false;
    } else if (glm::length(mouse - pressPos_) >= kDragThresholdPx) {
        grabbed_ = false;
        if (beginTransform(c, TransformKind::Move, pressPos_, {}, true)) updateTransform(c);
    }
}

std::vector<uint64_t> ViewportController::Selection() const {
    std::vector<uint64_t> ids;
    if (selectedId != 0) ids.push_back(selectedId);
    if (hasOthers()) ids.insert(ids.end(), others_.begin(), others_.end());
    return ids;
}

bool ViewportController::IsSelected(uint64_t id) const { return id != 0 && (id == selectedId || (hasOthers() && others_.count(id))); }

void ViewportController::ToggleSelected(uint64_t id) {
    if (!hasOthers()) others_.clear();
    if (id != selectedId && !others_.count(id)) {
        if (selectedId != 0) others_.insert(selectedId);
        selectedId = id;
    } else if (id != selectedId) {
        others_.erase(id);
    } else {
        selectedId = others_.empty() ? 0 : *others_.begin();
        others_.erase(selectedId);
    }
    othersOf_ = selectedId;
}

void ViewportController::SelectAll(const PhysicsWorld& world, const VisualsMap& visuals) {
    std::unordered_set<uint64_t> all;
    for (const Body& body : world.bodies) {
        const CelestialVisuals* v = visualsOf(body.id, visuals);
        if (!v || (!v->hidden && !v->locked)) all.insert(body.id);
    }
    const bool none = std::all_of(all.begin(), all.end(), [this](uint64_t id) { return IsSelected(id); });
    others_.clear();
    if (none || all.empty()) {
        selectedId = 0;
        return;
    }
    if (!all.count(selectedId)) {
        for (const Body& body : world.bodies) {
            if (!all.count(body.id)) continue;
            selectedId = body.id;
            break;
        }
    }
    all.erase(selectedId);
    others_ = std::move(all);
    othersOf_ = selectedId;
}

void ViewportController::touchSelection(const Context& c) const {
    if (!c.edits) return;
    for (const Body& body : c.world.bodies) if (IsSelected(body.id)) c.edits->Touch(c.visuals, body);
}

bool ViewportController::beginTransform(const Context& c, TransformKind kind, glm::dvec2 mouse, AxisLock lock, bool byDrag) {
    Transform t;
    t.kind = kind;
    t.lock = lock;
    t.byDrag = byDrag;
    t.world = &c.world;
    t.visuals = &c.visuals;
    t.startMouse = mouse;
    t.unitM = c.typedUnitM;
    double mass = 0.0;
    glm::dvec3 weighted(0.0), momentum(0.0), low(std::numeric_limits<double>::infinity()), high = -low;
    for (const Body& body : c.world.bodies) {
        if (!IsSelected(body.id) || isLocked(body.id, c.visuals)) continue;
        const CelestialVisuals* v = visualsOf(body.id, c.visuals);
        t.starts.emplace(body.id, Transform::Start{body.position, body.velocity, v ? *v : CelestialVisuals{body.id, "Debris"}});
        mass += body.mass;
        weighted += body.mass * body.position;
        momentum += body.mass * body.velocity;
        low = glm::min(low, body.position);
        high = glm::max(high, body.position);
        if (c.edits) c.edits->Touch(c.visuals, body);
    }
    if (t.starts.empty()) return false;
    const auto active = t.starts.find(selectedId);
    t.pivot = active != t.starts.end() ? active->second.position : 0.5 * (low + high);
    if (kind == TransformKind::Rotate && t.starts.size() > 1) t.pivot = mass > 0.0 ? weighted / mass : 0.5 * (low + high);
    if (mass > 0.0) t.meanVelocity = momentum / mass;
    if (!c.camera.Project(t.pivot).inFront) return false;
    t.lastAngle = DragAngle(c.camera, glm::vec2(mouse), t.pivot);
    // The camera would chase the body, which chases the pointer.
    if (kind != TransformKind::Scale && t.starts.count(followedId)) followedId = 0;
    transform_ = std::move(t);
    return true;
}

void ViewportController::updateTransform(const Context& c) {
    Transform& t = *transform_;
    const Input& input = c.input;
    if (!t.byDrag && input.WasMousePressed(GLFW_MOUSE_BUTTON_RIGHT)) {
        CancelDrag();
        return;
    }
    const bool shift = input.IsKeyDown(GLFW_KEY_LEFT_SHIFT) || input.IsKeyDown(GLFW_KEY_RIGHT_SHIFT);
    for (int i = 0; i < 3; ++i) {
        if (!input.WasKeyPressed(GLFW_KEY_X + i) || t.kind == TransformKind::Scale) continue;
        const AxisLock lock{i, shift && t.kind == TransformKind::Move};
        t.lock = t.lock == lock ? AxisLock{} : lock;  // the same key again frees it
    }
    if (!t.byDrag) {
        for (int i = 0; i < 10; ++i) {
            if (input.WasKeyPressed(GLFW_KEY_0 + i) || input.WasKeyPressed(GLFW_KEY_KP_0 + i)) t.typed += static_cast<char>('0' + i);
        }
        if (input.WasKeyPressed(GLFW_KEY_PERIOD) || input.WasKeyPressed(GLFW_KEY_KP_DECIMAL)) t.typed += '.';
        if (input.WasKeyPressed(GLFW_KEY_MINUS) || input.WasKeyPressed(GLFW_KEY_KP_SUBTRACT)) t.typed += '-';
        if (input.WasKeyPressed(GLFW_KEY_E) && !t.typed.empty()) t.typed += 'e';
        if (input.WasKeyPressed(GLFW_KEY_BACKSPACE) && !t.typed.empty()) t.typed.pop_back();
        if (t.typed.size() > 24) t.typed.resize(24);
    }

    const glm::vec2 mouse(input.GetMousePos() - c.viewportOrigin), start(t.startMouse);
    const std::optional<double> typed = TypedNumber(t.typed);
    if (t.kind == TransformKind::Move) {
        if (typed) {  // without an axis, along x; in a plane, along its first axis
            const AxisLock along{t.lock.axis < 0 ? 0 : t.lock.plane ? (t.lock.axis == 0 ? 1 : 0) : t.lock.axis, false};
            t.moved = std::clamp(*typed * t.unitM, -1.0e30, 1.0e30) * along.Direction();
        } else {
            const auto from = DragPoint(c.camera, start, t.pivot, t.lock), to = DragPoint(c.camera, mouse, t.pivot, t.lock);
            if (from && to) t.moved = *to - *from;
        }
    } else if (t.kind == TransformKind::Rotate) {
        const double angle = DragAngle(c.camera, mouse, t.pivot);
        t.dragged += std::remainder(angle - t.lastAngle, 2.0 * PI);
        t.lastAngle = angle;
        t.axis = t.lock.axis < 0 ? c.camera.Toward() : t.lock.Direction();
        // Follows the pointer, also when the axis points away from the viewer.
        t.angle = typed ? *typed * PI / 180.0 : glm::dot(t.axis, c.camera.Toward()) < 0.0 ? -t.dragged : t.dragged;
    } else {
        const glm::vec2 centre = c.camera.WorldToScreen(t.pivot);
        const double before = glm::length(start - centre), now = glm::length(mouse - centre);
        t.factor = typed ? *typed : before > 10.0 ? now / before : 1.0 + (now - before) / 100.0;
    }
    applyTransform(false);
    const bool done = t.byDrag ? !input.IsMouseDown(GLFW_MOUSE_BUTTON_LEFT)
                               : input.WasMousePressed(GLFW_MOUSE_BUTTON_LEFT) || input.WasKeyPressed(GLFW_KEY_ENTER) || input.WasKeyPressed(GLFW_KEY_KP_ENTER);
    if (!done) return;
    finished_ = t.kind;
    transform_.reset();
}

void ViewportController::applyTransform(bool back) {
    const Transform& t = *transform_;
    movedIds_.clear();
    for (Body& body : t.world->bodies) {
        const auto it = t.starts.find(body.id);
        if (it == t.starts.end()) continue;
        const Transform::Start& s = it->second;
        const auto looks = t.visuals->find(body.id);
        if (t.kind == TransformKind::Scale) {
            if (looks == t.visuals->end()) continue;
            looks->second.visualScale = back ? s.visuals.visualScale
                : static_cast<float>(std::clamp<double>(s.visuals.visualScale * t.factor, std::min(kSmallestScale, s.visuals.visualScale), std::max(kLargestScale, s.visuals.visualScale)));
            continue;
        }
        body.position = s.position;
        body.velocity = s.velocity;
        if (looks != t.visuals->end()) {
            looks->second.axialTiltDeg = s.visuals.axialTiltDeg;
            looks->second.poleAzimuthDeg = s.visuals.poleAzimuthDeg;
        }
        movedIds_.push_back(body.id);
        if (back) continue;
        if (t.kind == TransformKind::Move) body.position += t.moved;
        else if (t.angle != 0.0) {
            if (looks != t.visuals->end()) TurnPole(looks->second, t.axis, t.angle);
            if (t.starts.size() == 1) continue;  // one body turns in place
            body.position = t.pivot + Rotated(s.position - t.pivot, t.axis, t.angle);
            body.velocity = t.meanVelocity + Rotated(s.velocity - t.meanVelocity, t.axis, t.angle);  // so that orbits stay orbits
        }
    }
    if (t.kind != TransformKind::Scale) t.world->accelerationsStale = true;
}

std::string ViewportController::TransformText() const {
    if (!transform_) return "";
    const Transform& t = *transform_;
    const bool metres = t.unitM == 1.0;
    char text[160];
    if (t.kind == TransformKind::Move) {
        const glm::dvec3 d = t.moved / t.unitM;
        std::snprintf(text, sizeof(text), "Move %.4g, %.4g, %.4g %s", d.x, d.y, d.z, metres ? "m" : "AU");
    } else if (t.kind == TransformKind::Rotate) std::snprintf(text, sizeof(text), "Rotate %.1f degrees", t.angle * 180.0 / PI);
    else std::snprintf(text, sizeof(text), "Drawn size x %.3g. The real radius stays.", t.factor);
    std::string all = text;
    if (t.lock.axis >= 0) all += std::string(t.lock.plane ? ", keeping " : ", along ") + "XYZ"[t.lock.axis];
    if (t.kind == TransformKind::Rotate && t.lock.axis >= 0) all.replace(all.rfind("along"), 5, "around");
    if (!t.typed.empty()) all += "  [" + t.typed + "]";
    return all;
}

std::optional<ViewportController::Handle> ViewportController::handleAt(const Context& c, glm::vec2 mouse) const {
    const Body* body = find(c.world, selectedId);
    if (!gizmo || !body || isLocked(selectedId, c.visuals)) return std::nullopt;
    const Camera3D::Point p = c.camera.Project(body->position);
    if (!p.inFront) return std::nullopt;
    const glm::vec2 from = mouse - c.camera.ToScreen(p);
    if (*gizmo == TransformKind::Scale) {
        if (toSegment(from, glm::vec2(0.3f * kGizmoPx, 0.0f), glm::vec2(kGizmoPx, 0.0f)) < kGrabPx) return Handle{*gizmo, {}};
        return std::nullopt;
    }
    float best = kGrabPx;
    std::optional<Handle> found;
    for (int axis = 0; axis < 3; ++axis) {
        float distance = std::numeric_limits<float>::infinity();
        if (*gizmo == TransformKind::Move) {
            const glm::vec2 tip = axisOnScreen(c.camera, axis);
            if (glm::length(tip) > 0.2f * kGizmoPx) distance = toSegment(from, 0.25f * tip, tip);
        } else {
            for (int i = 0; i < kRingPoints; ++i) {
                const auto a = ringPoint(c.camera, axis, i), b = ringPoint(c.camera, axis, i + 1);
                if (a.second && b.second) distance = std::min(distance, toSegment(from, a.first, b.first));
            }
        }
        if (distance >= best) continue;
        best = distance;
        found = Handle{*gizmo, {axis, false}};
    }
    return found;
}

void ViewportController::drawGizmo(ImDrawList& list, const Camera3D& camera, const PhysicsWorld& world, glm::vec2 origin) const {
    static constexpr ImU32 colors[] = {IM_COL32(255, 110, 110, 255), IM_COL32(120, 220, 120, 255), IM_COL32(120, 170, 255, 255)};
    const char* names[] = {"X", "Y", "Z"};
    const std::optional<TransformKind> kind = transform_ ? transform_->kind : gizmo;
    const Body* body = find(world, selectedId);
    if (!kind || !body || mode != ToolMode::Select) return;
    if (transform_ && transform_->lock.axis >= 0) {  // the axis it is locked to, across the whole view
        const Camera3D::Point p = camera.Project(transform_->pivot);
        const glm::vec2 way = axisOnScreen(camera, transform_->lock.axis);
        if (p.inFront && glm::length(way) > 1.0f) {
            // shortcut: straight through the pivot; in perspective a real axis would converge a little.
            const glm::vec2 at = origin + camera.ToScreen(p), reach = glm::normalize(way) * static_cast<float>(camera.viewportWidth + camera.viewportHeight);
            list.AddLine(vec(at - reach), vec(at + reach), (colors[transform_->lock.axis] & 0x00FFFFFFu) | (120u << 24), 1.0f);
        }
    }
    const Camera3D::Point p = camera.Project(body->position);
    if (!p.inFront) return;
    const glm::vec2 centre = origin + camera.ToScreen(p);
    if (*kind == TransformKind::Scale) {
        const ImU32 white = IM_COL32(235, 240, 255, 255);
        const glm::vec2 tip = centre + glm::vec2(kGizmoPx, 0.0f);
        list.AddLine(vec(centre + glm::vec2(0.3f * kGizmoPx, 0.0f)), vec(tip), white, 2.5f);
        list.AddRectFilled({tip.x - 6.0f, tip.y - 6.0f}, {tip.x + 6.0f, tip.y + 6.0f}, white);
        return;
    }
    for (int axis = 0; axis < 3; ++axis) {
        glm::vec2 label;
        if (*kind == TransformKind::Move) {
            const glm::vec2 tip = axisOnScreen(camera, axis);
            const float length = glm::length(tip);
            if (length <= 0.2f * kGizmoPx) continue;
            const glm::vec2 along = tip / length, side(-along.y, along.x);
            list.AddLine(vec(centre + 0.25f * tip), vec(centre + tip - 10.0f * along), colors[axis], 2.5f);
            list.AddTriangleFilled(vec(centre + tip), vec(centre + tip - 14.0f * along + 6.0f * side), vec(centre + tip - 14.0f * along - 6.0f * side), colors[axis]);
            label = tip + 11.0f * along;
        } else {
            float furthest = -1.0f;
            for (int i = 0; i < kRingPoints; ++i) {
                const auto a = ringPoint(camera, axis, i), b = ringPoint(camera, axis, i + 1);
                if (!a.second || !b.second) continue;
                list.AddLine(vec(centre + a.first), vec(centre + b.first), colors[axis], 2.5f);
                const float out = glm::dot(a.first, glm::vec2(axis == 0 ? -1.0f : 1.0f, axis == 1 ? 1.0f : -1.0f));  // apart from each other
                if (out > furthest) {
                    furthest = out;
                    label = 1.14f * a.first;
                }
            }
            if (furthest < 0.0f) continue;
        }
        const ImVec2 size = ImGui::CalcTextSize(names[axis]);
        outlinedText(list, centre + label - glm::vec2(0.5f * size.x, 0.5f * size.y), colors[axis], names[axis]);
    }
}

void ViewportController::updateShortcuts(const Context& c) {
    static const KeyMap standard;
    const auto pressed = [&](Action action) { return c.input.WasPressed((c.keys ? *c.keys : standard)[action]); };
    if (pressed(Action::PlayPause)) c.time.paused = !c.time.paused;
    if (HoldsTime() || flying_) return;  // finish or cancel that first

    if (pressed(Action::SelectTool)) {
        mode = ToolMode::Select;
        gizmo.reset();
    }
    if (pressed(Action::LaunchTool)) mode = ToolMode::Spawn;
    CyclePreset(pressed(Action::NextObject) - pressed(Action::PreviousObject));
    if (pressed(Action::NextBody)) SelectNext(c.world, c.visuals, c.camera);

    if (pressed(Action::SelectAll)) SelectAll(c.world, c.visuals);

    if (selectedId == 0) return;
    if (pressed(Action::Follow)) followedId = selectedId;
    if (pressed(Action::Duplicate)) DuplicateSelected(c.world, c.visuals, c.camera);
    if (pressed(Action::Circularize) && !isLocked(selectedId, c.visuals)) CircularizeSelected(c.world);
    if (pressed(Action::Delete) || c.input.WasPressed({GLFW_KEY_DELETE})) {
        touchSelection(c);
        DeleteSelected(c.world, c.visuals);
        return;
    }
    const glm::dvec2 mouse = c.input.GetMousePos() - c.viewportOrigin;
    if (pressed(Action::Move)) beginTransform(c, TransformKind::Move, mouse);
    else if (pressed(Action::Rotate)) beginTransform(c, TransformKind::Rotate, mouse);
    else if (pressed(Action::Scale)) beginTransform(c, TransformKind::Scale, mouse);
}

void ViewportController::CyclePreset(int step) {
    if (step == 0 || !preset) return;
    const std::vector<ObjectPreset>& all = ObjectCatalog::All();
    const int count = static_cast<int>(all.size());
    preset = &all[static_cast<std::size_t>((static_cast<int>(preset - all.data()) + step + count) % count)];
}

void ViewportController::CircularizeSelected(PhysicsWorld& world) {
    Body* selected = world.FindBody(selectedId);
    if (!selected) return;
    const Body* attractor = Orbits::DominantAttractor(world, selected->position, selected->mass, selectedId);
    if (!attractor) return;
    const glm::dvec3 offset = selected->position - attractor->position;
    if (!(glm::length(offset) > 0.0)) return;
    const glm::dvec3 relative = selected->velocity - attractor->velocity;
    // Keep going the way it already goes round, in the same plane.
    selected->velocity = attractor->velocity + Orbits::CircularSpeed(world, *attractor, *selected) * Sideways(offset, relative);
}

void ViewportController::Add(const ObjectPreset& object, const glm::dvec3& position, PhysicsWorld& world, VisualsMap& visuals) {
    CancelDrag();
    Body body = ObjectCatalog::MakeBody(object, position);
    if (const Body* attractor = Orbits::DominantAttractor(world, position, body.mass)) {
        const glm::dvec3 offset = position - attractor->position;
        body.velocity = attractor->velocity;
        if (glm::length(offset) > attractor->radius) body.velocity += Orbits::CircularSpeed(world, *attractor, body) * Sideways(offset);
    }
    selectedId = world.AddBody(body);
    others_.clear();
    visuals[selectedId] = ObjectCatalog::MakeVisuals(object, selectedId);
}

void ViewportController::DuplicateSelected(PhysicsWorld& world, VisualsMap& visuals, const Camera3D& camera) {
    std::vector<Body> copies;
    double largest = 0.0;
    for (const Body& body : world.bodies) {
        if (!IsSelected(body.id)) continue;
        copies.push_back(body);
        largest = std::max(largest, body.radius);
    }
    if (copies.empty()) return;
    // Beside the originals, or they would merge at once.
    const glm::dvec3 aside = std::max(3.0 * largest, 24.0 / camera.zoom) * camera.Right();
    std::unordered_set<uint64_t> made;
    uint64_t active = 0;
    for (Body& copy : copies) {
        const uint64_t from = copy.id;
        copy.position += aside;
        const uint64_t id = world.AddBody(copy);
        const auto original = visuals.find(from);
        if (original != visuals.end()) {
            CelestialVisuals v = original->second;
            v.bodyId = id;
            v.locked = false;
            visuals[id] = std::move(v);
        }
        if (from == selectedId) active = id;
        else made.insert(id);
    }
    selectedId = othersOf_ = active;
    others_ = std::move(made);
    grabbed_ = false;
}

void ViewportController::DeleteSelected(PhysicsWorld& world, VisualsMap& visuals) {
    std::unordered_set<uint64_t> gone;
    for (const uint64_t id : Selection()) if (!isLocked(id, visuals)) gone.insert(id);
    if (gone.empty()) return;
    std::vector<Body>& bodies = world.bodies;
    bodies.erase(std::remove_if(bodies.begin(), bodies.end(), [&gone](const Body& b) { return gone.count(b.id) != 0; }), bodies.end());
    world.accelerationsStale = true;
    for (const uint64_t id : gone) visuals.erase(id);
    if (gone.count(followedId)) followedId = 0;
    if (gone.count(selectedId)) selectedId = 0;
    others_.clear();
    grabbed_ = false;
}

void ViewportController::FocusSelected(PhysicsWorld& world, Camera3D& camera) {
    const Body* selected = find(world, selectedId);
    if (!selected || !(selected->radius > 0.0)) return;
    followedId = selectedId;
    camera.zoom = 150.0 / selected->radius;
}

void ViewportController::FrameAll(const PhysicsWorld& world, const VisualsMap& visuals, Camera3D& camera) {
    glm::dvec3 low(std::numeric_limits<double>::infinity()), high = -low;
    for (const Body& b : world.bodies) {
        const CelestialVisuals* v = visualsOf(b.id, visuals);
        if (v && v->hidden) continue;
        low = glm::min(low, b.position - b.radius);
        high = glm::max(high, b.position + b.radius);
    }
    if (!(low.x <= high.x)) return;
    followedId = 0;
    camera.Frame(0.5 * (low + high), 0.5 * glm::length(high - low));
}

// Follows each body in turn, close enough to see its model, then returns to the overview.
void ViewportController::SelectNext(const PhysicsWorld& world, const VisualsMap& visuals, Camera3D& camera) {
    const std::vector<Body>& bodies = world.bodies;
    auto next = std::find_if(bodies.begin(), bodies.end(), [this](const Body& b) { return b.id == followedId; });
    next = next == bodies.end() ? bodies.begin() : next + 1;
    next = std::find_if(next, bodies.end(), [&visuals](const Body& b) {
        const auto it = visuals.find(b.id);
        return it == visuals.end() || (!it->second.isParticle && !it->second.hidden);
    });
    grabbed_ = false;
    if (next == bodies.end()) {
        selectedId = followedId = 0;
        camera.position = glm::dvec3(0.0);
        camera.zoom = overviewZoom;
        return;
    }
    selectedId = followedId = next->id;
    camera.zoom = 150.0 / next->radius;
}

// An arrow at the edge of the view that points to the selected body.
void ViewportController::drawOutsideCue(ImDrawList& list, const Camera3D& camera, const Body& body, const VisualsMap& visuals, glm::vec2 origin) const {
    const glm::vec2 view(camera.viewportWidth, camera.viewportHeight), half = 0.5f * view;
    const float em = ImGui::GetFontSize();
    if (view.x < 6.0f * em || view.y < 6.0f * em) return;
    const Camera3D::Point p = camera.Project(body.position);
    const glm::vec2 at = camera.ToScreen(p);
    const float radius = drawnRadiusPx(body, visuals, camera);
    if (p.inFront && at.x > -radius && at.y > -radius && at.x < view.x + radius && at.y < view.y + radius) return;
    const glm::dvec3 seen = camera.WorldToView(body.position);  // right also for what is behind the viewer
    const double far = std::hypot(seen.x, seen.y);
    const glm::vec2 way = far > 0.0 ? glm::vec2(seen.x / far, -seen.y / far) : glm::vec2(0.0f, 1.0f);
    const glm::vec2 room = half - glm::vec2(1.2f * em);
    const float reach = std::min(room.x / std::max(std::abs(way.x), 1e-4f), room.y / std::max(std::abs(way.y), 1e-4f));
    glm::vec2 tip = origin + half + reach * way;
    tip.y = std::max(tip.y, origin.y + 2.8f * em);  // below the view's name
    const glm::vec2 side(-way.y, way.x), back = tip - 0.8f * em * way;
    const ImU32 white = IM_COL32(235, 240, 255, 255);
    list.AddTriangleFilled(vec(tip), vec(back + 0.45f * em * side), vec(back - 0.45f * em * side), white);
    const std::string name = ShortName(nameOf(selectedId, visuals));
    const ImVec2 size = ImGui::CalcTextSize(name.c_str());
    glm::vec2 text = back - (0.5f * std::abs(way.x) * size.x + 0.5f * std::abs(way.y) * size.y + 0.5f * em) * way - 0.5f * glm::vec2(size.x, size.y);
    text = glm::clamp(text, origin + glm::vec2(4.0f), glm::max(origin + view - glm::vec2(size.x + 4.0f, size.y + 4.0f), origin + glm::vec2(4.0f)));
    list.AddRectFilled(vec(text - glm::vec2(4.0f, 2.0f)), vec(text + glm::vec2(size.x + 4.0f, size.y + 2.0f)), IM_COL32(8, 10, 16, 235), 4.0f);  // other names may be there
    outlinedText(list, text, white, name.c_str());
}

void ViewportController::Draw(ImDrawList& list, const Camera3D& camera, const PhysicsWorld& world,
                              const VisualsMap& visuals, glm::vec2 origin) const {
    const ImU32 white = IM_COL32(235, 240, 255, 255);
    if (hasOthers()) {
        for (const Body& other : world.bodies) {
            if (!others_.count(other.id)) continue;
            const Camera3D::Point p = camera.Project(other.position);
            const float radius = drawnRadiusPx(other, visuals, camera) + 4.0f;
            const glm::vec2 at = camera.ToScreen(p);
            if (!p.inFront || at.x < -radius || at.y < -radius || at.x > camera.viewportWidth + radius || at.y > camera.viewportHeight + radius) continue;
            if (radius < 2.0f * static_cast<float>(camera.viewportWidth + camera.viewportHeight)) list.AddCircle(vec(origin + at), radius, IM_COL32(150, 190, 255, 200), 16, 1.0f);
        }
    }
    drawGizmo(list, camera, world, origin);
    const Body* body = find(world, selectedId);
    const Body* other = body && hasOthers() && others_.size() == 1 ? find(world, *others_.begin()) : nullptr;
    if (other && camera.Project(body->position).inFront && camera.Project(other->position).inFront) {  // a ruler
        const glm::vec2 a = origin + camera.WorldToScreen(body->position), b = origin + camera.WorldToScreen(other->position);
        list.AddLine(vec(a), vec(b), IM_COL32(150, 190, 255, 200), 1.0f);
        const double distance = glm::length(other->position - body->position);
        const std::string text = DistanceText(distance) + "\nLight takes " + DurationText(distance / gravity::c) + "\n" +
                                 std::to_string(std::lround(glm::length(other->velocity - body->velocity) / 1000.0)) + " km/s relative";
        const glm::vec2 at = 0.5f * (a + b) + glm::vec2(12.0f, 6.0f);
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        list.AddRectFilled({at.x - 6.0f, at.y - 4.0f}, {at.x + size.x + 6.0f, at.y + size.y + 4.0f}, IM_COL32(8, 10, 16, 215), 4.0f);
        outlinedText(list, at, white, text.c_str());
    }
    if (body) drawOutsideCue(list, camera, *body, visuals, origin);
    if (body && camera.Project(body->position).inFront) {
        const glm::vec2 centre = origin + camera.WorldToScreen(body->position);
        const float radius = drawnRadiusPx(*body, visuals, camera) + 5.0f;
        if (radius < 2.0f * static_cast<float>(camera.viewportWidth + camera.viewportHeight)) {
            list.AddCircle(vec(centre), radius, white, 0, 1.5f);
        }
        outlinedText(list, centre + glm::vec2(0.75f * radius + 4.0f, 0.75f * radius), white,
                     ShortName(nameOf(selectedId, visuals)).c_str());
    }
    if (!spawn_) return;

    const SpawnDrag& s = *spawn_;
    const glm::vec2 start = origin + camera.WorldToScreen(s.body.position);
    const ImU32 pathColor = s.path.impact ? IM_COL32(255, 120, 90, 230) : IM_COL32(110, 215, 255, 220);
    std::vector<ImVec2> points;
    points.reserve(s.path.points.size());
    const auto drawPath = [&] {
        list.AddPolyline(points.data(), static_cast<int>(points.size()), pathColor, 0, 1.5f);
        points.clear();
    };
    for (const glm::dvec3& p : s.path.points) {
        const Camera3D::Point at = camera.Project(p);
        if (at.inFront) points.push_back(vec(origin + camera.ToScreen(at)));
        else drawPath();  // it passes behind the viewer
    }
    drawPath();
    if (s.path.impact) {
        const glm::vec2 end = origin + camera.WorldToScreen(s.path.points.back());
        list.AddLine({end.x - 5.0f, end.y - 5.0f}, {end.x + 5.0f, end.y + 5.0f}, pathColor, 2.0f);
        list.AddLine({end.x - 5.0f, end.y + 5.0f}, {end.x + 5.0f, end.y - 5.0f}, pathColor, 2.0f);
        outlinedText(list, end + glm::vec2(9.0f, -7.0f), pathColor, "Impact");
    }

    const glm::vec4 color = preset->color;
    const float radius = std::max(static_cast<float>(s.body.radius * camera.zoom), MinPixelRadius(preset->type));
    list.AddCircleFilled(vec(start), radius, ImGui::ColorConvertFloat4ToU32({color.r, color.g, color.b, 0.7f}));
    list.AddCircle(vec(start), radius + 2.0f, white);

    const glm::vec2 tip = origin + glm::vec2(lastMouse_);
    const float length = glm::length(tip - start);
    if (glm::length(s.relativeVelocity) > 0.0 && length > 1.0f) {
        const glm::vec2 along = (tip - start) / length, side(-along.y, along.x);
        const ImU32 arrow = IM_COL32(255, 215, 90, 255);
        list.AddLine(vec(start), vec(tip - 8.0f * along), arrow, 2.5f);
        list.AddTriangleFilled(vec(tip), vec(tip - 12.0f * along + 5.0f * side), vec(tip - 12.0f * along - 5.0f * side),
                               arrow);
    }
    char text[256];
    std::snprintf(text, sizeof(text), "%.2f km/s%s%s\n%.3g kg, radius %.4g km", glm::length(s.relativeVelocity) / 1000.0,
                  s.attractorName.empty() ? "" : " relative to ", s.attractorName.c_str(), s.body.mass,
                  s.body.radius / 1000.0);
    outlinedText(list, tip + glm::vec2(16.0f, 12.0f), white, text);
}

}
