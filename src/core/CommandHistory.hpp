#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

// Something the user did that can be taken back.
class Command {
public:
    explicit Command(std::string label) : label_(std::move(label)) {}
    virtual ~Command() = default;
    virtual void Undo() = 0;
    virtual void Redo() = 0;
    // Takes in a command that continues this one, such as the next frame of a drag. False if it is a new action.
    virtual bool Absorb(const Command&) { return false; }
    virtual std::size_t Bytes() const { return 0; }  // roughly; old commands go when there are too many
    const std::string& label() const { return label_; }

private:
    std::string label_;  // as in "Undo <label>"
};

class FunctionCommand : public Command {
public:
    FunctionCommand(std::string label, std::function<void()> undo, std::function<void()> redo, std::size_t bytes = 0)
        : Command(std::move(label)), undo_(std::move(undo)), redo_(std::move(redo)), bytes_(bytes) {}
    void Undo() override { undo_(); }
    void Redo() override { redo_(); }
    std::size_t Bytes() const override { return bytes_; }

private:
    std::function<void()> undo_, redo_;
    std::size_t bytes_;
};

class CommandHistory {
public:
    static constexpr std::size_t kMaxCommands = 200, kMaxBytes = 256u << 20;

    void Push(std::unique_ptr<Command> done);  // already carried out; forgets what was undone
    void Seal() { open_ = false; }             // the next command starts a new entry, even if it could be absorbed
    bool Undo();                               // false if there is nothing to undo
    bool Redo();
    void Clear();

    bool canUndo() const { return position_ > 0; }
    bool canRedo() const { return position_ < commands_.size(); }
    const std::string& undoLabel() const;  // empty if there is nothing
    const std::string& redoLabel() const;
    std::size_t size() const { return commands_.size(); }
    std::size_t revision() const { return revision_; }  // changes with every push, undo and redo
    std::size_t state() const { return position_ > 0 ? states_[position_ - 1] : base_; }  // the same again after undoing back to it

private:
    std::vector<std::unique_ptr<Command>> commands_;
    std::vector<std::size_t> states_;  // after each command
    std::size_t base_ = 0;             // before the first
    std::size_t position_ = 0;  // commands before it are done, the rest are undone
    std::size_t revision_ = 0;
    bool open_ = false;
};

struct BodyRecord {
    Body body;
    std::optional<CelestialVisuals> visuals;
};

// Without `before` the body was created, without `after` it was deleted.
struct BodyChange {
    uint64_t id = 0;
    std::optional<BodyRecord> before, after;
};

// Creation, deletion and edits of bodies. An edit is stored field by field, so undoing a new mass does not
// throw a planet back to where it was at the time.
class BodyEditCommand : public Command {
public:
    BodyEditCommand(std::string label, PhysicsWorld& world, VisualsMap& visuals, std::vector<BodyChange> changes);
    void Undo() override { apply(false); }
    void Redo() override { apply(true); }
    bool Absorb(const Command& next) override;
    std::size_t Bytes() const override { return changes_.size() * sizeof(BodyChange); }
    const std::vector<BodyChange>& changes() const { return changes_; }

private:
    void apply(bool forward);
    PhysicsWorld& world_;
    VisualsMap& visuals_;
    std::vector<BodyChange> changes_;
};

// Applies the fields that differ between the two records of an edit, or adds or removes the body.
// With keepMotion, position and velocity stay as they are.
void ApplyBodyChange(PhysicsWorld& world, VisualsMap& visuals, const BodyChange& change, bool forward, bool keepMotion = false);

// True if the change matters to the simulation and not only to how a body looks.
bool IsPhysical(const BodyChange& change);

// Finds out what the user interface did to the bodies, whichever panel did it.
class BodyEditRecorder {
public:
    void Begin(const PhysicsWorld& world);
    // Call before changing a body. Bodies created after Begin are noticed without it.
    void Touch(const PhysicsWorld& world, const VisualsMap& visuals, uint64_t id);
    void Touch(const VisualsMap& visuals, const Body& body);
    void Cancel(const PhysicsWorld& world);  // the whole scene was replaced: nothing here counts as an edit
    std::vector<BodyChange> End(const PhysicsWorld& world, const VisualsMap& visuals);

private:
    uint64_t firstNewId_ = 1;
    std::unordered_map<uint64_t, BodyRecord> before_;
};

}
