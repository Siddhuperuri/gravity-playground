#pragma once

#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/PhenomenaManager.hpp"
#include "core/CommandHistory.hpp"
#include "core/Input.hpp"
#include "core/KeyMap.hpp"
#include "core/TimeStep.hpp"
#include "physics/Constants.hpp"
#include "physics/Orbits.hpp"
#include "physics/PhysicsWorld.hpp"
#include "rendering/Camera3D.hpp"
#include "ui/Tour.hpp"
#include "ui/Transform.hpp"

struct ImDrawList;

namespace gravity {

enum class ToolMode { Select, Spawn, Trigger };

// Mouse and keyboard control of the simulation view.
class ViewportController {
public:
    struct Context {
        const Input& input;
        Camera3D& camera;
        PhysicsWorld& world;
        VisualsMap& visuals;
        TimeStep& time;
        double realDt;           // s since the last frame
        bool isViewportHovered;  // false while the pointer is over a panel
        bool isViewportFocused;  // false while the keyboard belongs to a panel or another window
        glm::dvec2 viewportOrigin{0.0, 0.0};  // of the view's top-left corner inside the window, px
        const KeyMap* keys = nullptr;         // null for the standard keys
        BodyEditRecorder* edits = nullptr;    // told before a body changes
        double typedUnitM = AU;               // of distances typed while moving
    };

    // A body being aimed. It joins the world only when the button is released.
    struct SpawnDrag {
        Body body;
        glm::dvec3 relativeVelocity{0.0, 0.0, 0.0};  // to the attractor
        std::string attractorName;              // empty if there is none
        Orbits::Prediction path;
    };

    ToolMode mode = ToolMode::Select;
    const ObjectPreset* preset = ObjectCatalog::Find("Earth");
    PhenomenonType phenomenon = PhenomenonType::Supernova;  // what a click triggers in Trigger mode
    double velocityMultiplier = 1.0;
    Tour tour;  // the application moves it along
    std::optional<TransformKind> gizmo;  // which handles the Select tool shows
    uint64_t selectedId = 0;  // the active body; 0 means none. Setting it drops the rest of the selection.
    uint64_t followedId = 0;
    double overviewZoom = Camera3D{}.zoom;  // what Tab returns to after the last body

    void Update(const Context& context);
    // origin is where the view's top-left corner is on the screen.
    void Draw(ImDrawList& list, const Camera3D& camera, const PhysicsWorld& world, const VisualsMap& visuals,
              glm::vec2 origin = {0.0f, 0.0f}) const;

    std::vector<uint64_t> Selection() const;  // the active body first
    bool IsSelected(uint64_t id) const;
    void ToggleSelected(uint64_t id);  // adds or takes away one
    void SelectAll(const PhysicsWorld& world, const VisualsMap& visuals);  // or none, if all were

    // Puts a body there, on a circular orbit if there is something to orbit, and selects it.
    void Add(const ObjectPreset& object, const glm::dvec3& position, PhysicsWorld& world, VisualsMap& visuals);

    // These do nothing without a selection.
    void CircularizeSelected(PhysicsWorld& world);  // nor without a body to orbit
    void DuplicateSelected(PhysicsWorld& world, VisualsMap& visuals, const Camera3D& camera);  // selects the copies
    void DeleteSelected(PhysicsWorld& world, VisualsMap& visuals);  // except locked ones
    void SelectNext(const PhysicsWorld& world, const VisualsMap& visuals, Camera3D& camera);
    void CyclePreset(int step);
    void FocusSelected(PhysicsWorld& world, Camera3D& camera);  // follows it from close by
    void FrameAll(const PhysicsWorld& world, const VisualsMap& visuals, Camera3D& camera);

    // Moves the viewer freely with W, A, S, D, Q, E and the mouse. Needs perspective, and turns it on.
    void ToggleFly(Camera3D& camera);
    bool IsFlying() const { return flying_; }

    // Where the last Update saw a click in Trigger mode.
    const std::optional<glm::dvec3>& triggeredAt() const { return triggeredAt_; }

    // Time should stand still while the user aims or moves a body, or its target would drift away.
    bool HoldsTime() const { return spawn_.has_value() || transform_.has_value(); }
    const std::optional<SpawnDrag>& spawnDrag() const { return spawn_; }
    bool IsTransforming() const { return transform_.has_value(); }
    std::optional<TransformKind> finishedTransform() const { return finished_; }  // by the last Update
    const std::vector<uint64_t>& movedIds() const { return movedIds_; }           // that the last Update put elsewhere
    std::string TransformText() const;  // how far it is; empty if there is none
    // Launching, transforming, which puts everything back, and flying. False if there was nothing to cancel.
    bool CancelDrag();

private:
    void updateCamera(const Context& context);
    void updateFlight(const Context& context);
    void updateSpawn(const Context& context);
    void updateSelect(const Context& context);
    void updateShortcuts(const Context& context);
    void updateTransform(const Context& context);
    void applyTransform(bool back);
    bool beginTransform(const Context& context, TransformKind kind, glm::dvec2 mouse, AxisLock lock = {}, bool byDrag = false);
    struct Handle { TransformKind kind; AxisLock lock; };
    std::optional<Handle> handleAt(const Context& context, glm::vec2 mouse) const;
    void drawGizmo(ImDrawList& list, const Camera3D& camera, const PhysicsWorld& world, glm::vec2 origin) const;
    void drawOutsideCue(ImDrawList& list, const Camera3D& camera, const Body& body, const VisualsMap& visuals, glm::vec2 origin) const;
    void touchSelection(const Context& context) const;

    // Bodies being moved, turned or resized, either while a button is held or until a click confirms it.
    struct Transform {
        struct Start { glm::dvec3 position, velocity; CelestialVisuals visuals; };
        TransformKind kind;
        AxisLock lock;
        bool byDrag;
        PhysicsWorld* world;
        VisualsMap* visuals;
        std::unordered_map<uint64_t, Start> starts;
        glm::dvec3 pivot{0.0}, meanVelocity{0.0}, axis{0.0};
        glm::dvec2 startMouse{0.0};
        std::string typed;
        double lastAngle = 0.0, dragged = 0.0;  // rad
        double unitM = AU;
        glm::dvec3 moved{0.0};                  // m
        double angle = 0.0, factor = 1.0;
    };
    std::optional<Transform> transform_;
    std::optional<TransformKind> finished_;
    std::vector<uint64_t> movedIds_;
    std::unordered_set<uint64_t> others_;  // selected besides the active one,
    uint64_t othersOf_ = 0;                // as long as that is this one
    bool hasOthers() const { return selectedId != 0 && othersOf_ == selectedId && !others_.empty(); }

    std::optional<SpawnDrag> spawn_;
    std::optional<glm::dvec3> triggeredAt_;
    double spawnMassScale_ = 1.0;
    enum class CameraDrag { None, Pan, Orbit } cameraDrag_ = CameraDrag::None;
    int cameraButton_ = 0;
    bool flying_ = false;
    double flySpeed_ = 0.5;  // of the distance to the pivot, per second
    bool grabbed_ = false;  // button went down on the selected body
    bool collapse_ = false; // a click without a drag leaves only that one selected
    glm::dvec2 pressPos_{0.0, 0.0}, lastMouse_{0.0, 0.0};     // px
};

// The body whose centre is nearest to screenPos, if that is within its drawn radius or 8 px. 0 if none.
uint64_t PickBody(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera, glm::vec2 screenPos);

}
