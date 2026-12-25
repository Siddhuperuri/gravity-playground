#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>

namespace gravity {

// Everything the menus, the command search and the keyboard can do. Keep in step with kActions in KeyMap.cpp.
enum class Action {
    New, Open, Save, SaveAs, ExportCsv, Exit,
    Undo, Redo, Duplicate, Delete, ZeroMomentum, ClearAll, Settings,
    CommandSearch, Grid, WarpGrid, Stars, Names, Orbits, Trails, TrailReference, Velocities, Lensing, Bloom,
    ShowAcceleration, ShowForce, ShowField, ShowPotential, ShowEscape, ShowHill, ShowRoche, ShowLagrange,  // in the order of Science
    ResetCamera, FrameAll, ViewFront, ViewSide, ViewTop, Perspective, Fly, ToolShelf, Sidebar, ResetLayout, Cinema, TakeTour, Photo,
    PlayPause, StepForward, StepBack, Restart, GenerateSystem, SkyDate, Surprise, Bake, ClearBake,
    SelectTool, LaunchTool, Move, Rotate, Scale, SelectAll, AddObject, PreviousObject, NextObject, NextBody, Follow, Focus, Circularize,
    InsertKeyframe, NewCamera, Render, Export3D,
    Controls, PhysicsReference, Privacy, Terms, About,
    Count
};
inline constexpr std::size_t kActionCount = static_cast<std::size_t>(Action::Count);

// Key codes are GLFW's; letters and digits are their ASCII codes.
struct KeyChord {
    int key = 0;  // 0 for none
    bool ctrl = false, shift = false;
    bool operator==(const KeyChord& o) const { return key == o.key && ctrl == o.ctrl && shift == o.shift; }
    bool operator!=(const KeyChord& o) const { return !(*this == o); }
};
std::string ChordText(KeyChord chord);  // "Ctrl+Shift+S"; empty for none
std::optional<KeyChord> ParseChord(const std::string& text);

struct ActionInfo {
    const char* id;    // in the settings file: never rename
    const char* name;  // for menus and search
    const char* category;
    KeyChord standard;
    bool everywhere;   // works outside the viewport too
};
const ActionInfo& InfoOf(Action action);

class KeyMap {
public:
    KeyMap();
    KeyChord operator[](Action action) const { return chords_[static_cast<std::size_t>(action)]; }
    std::string Text(Action action) const { return ChordText((*this)[action]); }
    // The action that already has this key, or nothing if it was assigned.
    std::optional<Action> Assign(Action action, KeyChord chord);
    void Reset() { *this = KeyMap(); }

private:
    std::array<KeyChord, kActionCount> chords_;
};

}
