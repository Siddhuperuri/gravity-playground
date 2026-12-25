#include "core/CommandHistory.hpp"

#include <algorithm>

namespace gravity {
namespace {

// Every field a user can edit. Accelerations follow from these, and spin angles from time.
template <class F>
void eachBodyField(F&& f) {
    f(&Body::position); f(&Body::velocity); f(&Body::mass); f(&Body::density); f(&Body::radius); f(&Body::isStatic);
    f(&Body::affectsGravity); f(&Body::isBlackHole); f(&Body::collides); f(&Body::haloMass); f(&Body::haloRadius);
}
template <class F>
void eachVisualsField(F&& f) {
    using V = CelestialVisuals;
    f(&V::name); f(&V::type); f(&V::modelingKind); f(&V::color); f(&V::glowIntensity); f(&V::temperatureK);
    f(&V::modelPath); f(&V::axialTiltDeg); f(&V::poleAzimuthDeg); f(&V::spinRateRadPerSec); f(&V::hasRings); f(&V::modelBodyFraction);
    f(&V::isParticle); f(&V::hidden); f(&V::locked); f(&V::group); f(&V::parentId); f(&V::visualScale);
    f(&V::stretch); f(&V::tint); f(&V::emission); f(&V::lightIntensity);
}

bool differs(const BodyRecord& a, const BodyRecord& b) {
    bool different = a.visuals.has_value() != b.visuals.has_value();
    eachBodyField([&](auto field) { different |= a.body.*field != b.body.*field; });
    if (a.visuals && b.visuals) eachVisualsField([&](auto field) { different |= (*a.visuals).*field != (*b.visuals).*field; });
    return different;
}

BodyRecord recordOf(const Body& body, const VisualsMap& visuals) {
    BodyRecord record{body, std::nullopt};
    const auto it = visuals.find(body.id);
    if (it != visuals.end()) record.visuals = it->second;
    return record;
}

const Body* find(const PhysicsWorld& world, uint64_t id) {
    const auto it = std::find_if(world.bodies.begin(), world.bodies.end(), [id](const Body& b) { return b.id == id; });
    return it == world.bodies.end() ? nullptr : &*it;
}

// `first` then `next` as one step, for one field.
template <class T>
void joinField(T& firstBefore, T& firstAfter, const T& nextBefore, const T& nextAfter) {
    if (firstBefore == firstAfter) firstBefore = nextBefore;  // may have moved on its own in between
    firstAfter = nextAfter;
}

const std::string kNone;

}

void CommandHistory::Push(std::unique_ptr<Command> done) {
    ++revision_;
    commands_.resize(position_);
    states_.resize(position_);
    if (open_ && position_ > 0 && commands_.back()->Absorb(*done)) {
        states_.back() = revision_;
        return;
    }
    commands_.push_back(std::move(done));
    states_.push_back(revision_);
    std::size_t bytes = 0, keep = 0;
    while (keep < commands_.size() && keep < kMaxCommands) {
        bytes += commands_[commands_.size() - 1 - keep]->Bytes();
        if (bytes > kMaxBytes && keep > 0) break;  // the newest always stays
        ++keep;
    }
    const std::size_t drop = commands_.size() - keep;
    if (drop > 0) base_ = states_[drop - 1];
    commands_.erase(commands_.begin(), commands_.begin() + static_cast<std::ptrdiff_t>(drop));
    states_.erase(states_.begin(), states_.begin() + static_cast<std::ptrdiff_t>(drop));
    position_ = commands_.size();
    open_ = true;
}

bool CommandHistory::Undo() {
    if (!canUndo()) return false;
    commands_[--position_]->Undo();
    ++revision_;
    open_ = false;
    return true;
}

bool CommandHistory::Redo() {
    if (!canRedo()) return false;
    commands_[position_++]->Redo();
    ++revision_;
    open_ = false;
    return true;
}

void CommandHistory::Clear() {
    commands_.clear();
    position_ = 0;
    ++revision_;
    open_ = false;
    states_.clear();
    base_ = revision_;
}

const std::string& CommandHistory::undoLabel() const { return canUndo() ? commands_[position_ - 1]->label() : kNone; }
const std::string& CommandHistory::redoLabel() const { return canRedo() ? commands_[position_]->label() : kNone; }

void ApplyBodyChange(PhysicsWorld& world, VisualsMap& visuals, const BodyChange& change, bool forward, bool keepMotion) {
    const std::optional<BodyRecord>&from = forward ? change.before : change.after, &to = forward ? change.after : change.before;
    world.accelerationsStale = true;
    if (!to) {
        world.RemoveBody(change.id);
        visuals.erase(change.id);
        return;
    }
    if (!from) {
        if (world.FindBody(change.id)) return;
        world.bodies.push_back(to->body);  // under its old id, so that later commands still find it
        world.nextId = std::max(world.nextId, change.id + 1);
        if (to->visuals) visuals[change.id] = *to->visuals;
        return;
    }
    Body* body = world.FindBody(change.id);
    if (!body) return;  // lost in a collision since
    const glm::dvec3 position = body->position, velocity = body->velocity;
    eachBodyField([&](auto field) { if (from->body.*field != to->body.*field) body->*field = to->body.*field; });
    if (keepMotion) {
        body->position = position;
        body->velocity = velocity;
    }
    if (!to->visuals) {
        visuals.erase(change.id);
        return;
    }
    const auto it = visuals.find(change.id);
    if (it == visuals.end() || !from->visuals) {
        visuals[change.id] = *to->visuals;
        return;
    }
    eachVisualsField([&](auto field) { if ((*from->visuals).*field != (*to->visuals).*field) it->second.*field = (*to->visuals).*field; });
}

bool IsPhysical(const BodyChange& change) {
    if (!change.before || !change.after) return true;
    const BodyRecord &a = *change.before, &b = *change.after;
    bool differs = false;
    eachBodyField([&](auto field) { differs |= a.body.*field != b.body.*field; });
    if (a.visuals && b.visuals) differs |= a.visuals->type != b.visuals->type || a.visuals->spinRateRadPerSec != b.visuals->spinRateRadPerSec;
    return differs;
}

BodyEditCommand::BodyEditCommand(std::string label, PhysicsWorld& world, VisualsMap& visuals, std::vector<BodyChange> changes)
    : Command(std::move(label)), world_(world), visuals_(visuals), changes_(std::move(changes)) {}

void BodyEditCommand::apply(bool forward) {
    for (const BodyChange& change : changes_) ApplyBodyChange(world_, visuals_, change, forward);
}

bool BodyEditCommand::Absorb(const Command& next) {
    const auto* other = dynamic_cast<const BodyEditCommand*>(&next);
    if (!other || other->label() != label() || other->changes_.size() != changes_.size()) return false;
    for (std::size_t i = 0; i < changes_.size(); ++i) {
        const BodyChange &a = changes_[i], &b = other->changes_[i];
        if (a.id != b.id || !a.before || !a.after || !b.before || !b.after) return false;
        if (!a.before->visuals || !a.after->visuals || !b.before->visuals || !b.after->visuals) return false;
    }
    for (std::size_t i = 0; i < changes_.size(); ++i) {
        BodyRecord &before = *changes_[i].before, &after = *changes_[i].after;
        const BodyRecord &nextBefore = *other->changes_[i].before, &nextAfter = *other->changes_[i].after;
        eachBodyField([&](auto f) { joinField(before.body.*f, after.body.*f, nextBefore.body.*f, nextAfter.body.*f); });
        eachVisualsField([&](auto f) {
            joinField((*before.visuals).*f, (*after.visuals).*f, (*nextBefore.visuals).*f, (*nextAfter.visuals).*f);
        });
    }
    return true;
}

void BodyEditRecorder::Begin(const PhysicsWorld& world) {
    before_.clear();
    firstNewId_ = world.nextId;
}

void BodyEditRecorder::Touch(const PhysicsWorld& world, const VisualsMap& visuals, uint64_t id) {
    if (id == 0 || before_.count(id)) return;
    if (const Body* body = find(world, id)) before_.emplace(id, recordOf(*body, visuals));
}

void BodyEditRecorder::Touch(const VisualsMap& visuals, const Body& body) {
    if (!before_.count(body.id)) before_.emplace(body.id, recordOf(body, visuals));
}

void BodyEditRecorder::Cancel(const PhysicsWorld& world) { Begin(world); }

std::vector<BodyChange> BodyEditRecorder::End(const PhysicsWorld& world, const VisualsMap& visuals) {
    std::vector<BodyChange> changes;
    std::unordered_map<uint64_t, const Body*> bodies;
    for (const Body& body : world.bodies) if (before_.count(body.id)) bodies[body.id] = &body;
    for (auto& [id, before] : before_) {
        if (id >= firstNewId_) continue;  // created and touched in the same frame
        const auto found = bodies.find(id);
        const Body* body = found == bodies.end() ? nullptr : found->second;
        if (!body) {
            changes.push_back({id, std::move(before), std::nullopt});
            continue;
        }
        BodyRecord after = recordOf(*body, visuals);
        if (differs(before, after)) changes.push_back({id, std::move(before), std::move(after)});
    }
    if (world.nextId > firstNewId_) {
        for (const Body& body : world.bodies) {
            if (body.id >= firstNewId_) changes.push_back({body.id, std::nullopt, recordOf(body, visuals)});
        }
    }
    std::sort(changes.begin(), changes.end(), [](const BodyChange& a, const BodyChange& b) { return a.id < b.id; });
    Begin(world);
    return changes;
}

}
