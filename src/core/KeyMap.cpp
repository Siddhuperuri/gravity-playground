#include "core/KeyMap.hpp"

namespace gravity {
namespace {

constexpr int kSpace = 32, kEscape = 256, kTab = 258, kDelete = 261, kRight = 262, kLeft = 263, kHome = 268, kF1 = 290, kNum0 = 320, kNumDot = 330;
constexpr KeyChord key(int k) { return {k, false, false}; }
constexpr KeyChord shift(int k) { return {k, false, true}; }
constexpr KeyChord ctrl(int k) { return {k, true, false}; }
constexpr KeyChord ctrlShift(int k) { return {k, true, true}; }

constexpr ActionInfo kActions[] = {
    {"new", "New project", "File", ctrl('N'), true},
    {"open", "Open...", "File", ctrl('O'), true},
    {"save", "Save", "File", ctrl('S'), true},
    {"saveAs", "Save as...", "File", ctrlShift('S'), true},
    {"exportCsv", "Export bodies as CSV...", "File", {}, true},
    {"exit", "Exit", "File", {}, true},
    {"undo", "Undo", "Edit", ctrl('Z'), true},
    {"redo", "Redo", "Edit", ctrl('Y'), true},
    {"duplicate", "Duplicate", "Edit", ctrl('D'), false},
    {"delete", "Delete selected", "Edit", key('X'), false},
    {"zeroMomentum", "Zero momentum", "Edit", {}, true},
    {"clearAll", "Clear all", "Edit", {}, true},
    {"settings", "Settings...", "Edit", ctrl(','), true},
    {"commandSearch", "Search commands...", "View", ctrl('K'), true},
    {"grid", "Grid", "View", {}, true},
    {"warpGrid", "Spacetime warp", "View", shift('G'), false},
    {"stars", "Background stars", "View", key('B'), false},
    {"names", "Names", "View", shift('N'), false},
    {"orbits", "Orbits", "View", shift('O'), false},
    {"trails", "Trails", "View", shift('T'), false},
    {"trailReference", "Trails relative to selected", "View", shift('R'), false},
    {"velocities", "Velocity vectors", "View", key('V'), false},
    {"lensing", "Lensing (approximate)", "View", {}, true},
    {"bloom", "Bloom", "View", {}, true},
    {"acceleration", "Acceleration vectors", "View", {}, true},
    {"force", "Force vectors", "View", {}, true},
    {"field", "Gravitational field", "View", {}, true},
    {"potential", "Gravitational potential", "View", {}, true},
    {"escapeVelocity", "Escape velocity", "View", {}, true},
    {"hillSpheres", "Hill spheres", "View", {}, true},
    {"rocheLimits", "Roche limits", "View", {}, true},
    {"lagrangePoints", "Lagrange points", "View", {}, true},
    {"resetCamera", "Reset camera", "View", {}, true},
    {"frameAll", "Show everything", "View", key(kHome), false},
    {"viewFront", "Front view", "View", key(kNum0 + 1), false},
    {"viewSide", "Side view", "View", key(kNum0 + 3), false},
    {"viewTop", "Top view", "View", key(kNum0 + 7), false},
    {"perspective", "Perspective", "View", key(kNum0 + 5), false},
    {"fly", "Fly", "View", shift('F'), false},
    {"toolShelf", "Tool shelf", "View", key('T'), false},
    {"sidebar", "Inspector sidebar", "View", key('N'), false},
    {"resetLayout", "Reset layout", "View", {}, true},
    {"cinema", "Cinema view", "View", key(kF1 + 10), true},
    {"tour", "Guided tour", "View", shift(kF1 + 10), true},
    {"photo", "Take a photo", "View", key(kF1 + 11), true},
    {"playPause", "Play or pause", "Simulation", key(kSpace), false},
    {"stepForward", "Step forward", "Simulation", key(kRight), false},
    {"stepBack", "Step backward", "Simulation", key(kLeft), false},
    {"restart", "Reset to the beginning", "Simulation", {}, true},
    {"generateSystem", "Generate custom system...", "Simulation", ctrl('G'), true},
    {"skyDate", "Solar System on a date...", "Simulation", {}, true},
    {"surprise", "Surprise me with a new system", "Simulation", {}, true},
    {"bake", "Bake simulation", "Simulation", ctrl('B'), true},
    {"clearBake", "Clear bake", "Simulation", {}, true},
    {"selectTool", "Select tool", "Bodies", key('1'), false},
    {"launchTool", "Launch tool", "Bodies", key('2'), false},
    {"move", "Move", "Bodies", key('G'), false},
    {"rotate", "Rotate", "Bodies", key('R'), false},
    {"scale", "Scale how large it looks", "Bodies", key('S'), false},
    {"selectAll", "Select all, or none", "Bodies", key('A'), false},
    {"addObject", "Add object...", "Bodies", shift('A'), false},
    {"previousObject", "Previous object to launch", "Bodies", key('['), false},
    {"nextObject", "Next object to launch", "Bodies", key(']'), false},
    {"nextBody", "Go to the next body", "Bodies", key(kTab), false},
    {"follow", "Follow the selected body", "Bodies", key('F'), false},
    {"focus", "Zoom to the selected body", "Bodies", key(kNumDot), false},
    {"circularize", "Circularize orbit", "Bodies", key('O'), false},
    {"insertKeyframe", "Insert keyframe for the selection", "Animation", key('I'), false},
    {"newCamera", "New camera from view", "Animation", {}, true},
    {"render", "Render...", "Animation", ctrl('R'), true},
    {"export3d", "Export 3D and data...", "File", ctrl('E'), true},
    {"controls", "Controls", "Help", key(kF1), true},
    {"physicsReference", "Physics reference", "Help", {}, true},
    {"privacy", "Privacy policy", "Help", {}, true},
    {"terms", "Terms of service", "Help", {}, true},
    {"about", "About", "Help", {}, true},
};
static_assert(sizeof(kActions) / sizeof(kActions[0]) == kActionCount, "one row per action, in order");

constexpr struct { int key; const char* name; } kNames[] = {
    {kSpace, "Space"}, {kEscape, "Esc"}, {257, "Enter"}, {kTab, "Tab"}, {259, "Backspace"}, {260, "Insert"},
    {kDelete, "Delete"}, {kRight, "Right"}, {kLeft, "Left"}, {264, "Down"}, {265, "Up"}, {266, "Page Up"},
    {267, "Page Down"}, {kHome, "Home"}, {269, "End"},
    {kNum0, "Num 0"}, {321, "Num 1"}, {322, "Num 2"}, {323, "Num 3"}, {324, "Num 4"}, {325, "Num 5"}, {326, "Num 6"}, {327, "Num 7"},
    {328, "Num 8"}, {329, "Num 9"}, {kNumDot, "Num ."}, {331, "Num /"}, {332, "Num *"}, {333, "Num -"}, {334, "Num +"}, {335, "Num Enter"}};

}

const ActionInfo& InfoOf(Action action) { return kActions[static_cast<std::size_t>(action)]; }

std::string ChordText(KeyChord chord) {
    if (chord.key == 0) return "";
    std::string text = std::string(chord.ctrl ? "Ctrl+" : "") + (chord.shift ? "Shift+" : "");
    for (const auto& n : kNames) {
        if (n.key == chord.key) return text + n.name;
    }
    if (chord.key >= kF1 && chord.key < kF1 + 12) return text + "F" + std::to_string(chord.key - kF1 + 1);
    if (chord.key > 32 && chord.key < 127) return text + static_cast<char>(chord.key);
    return "";
}

std::optional<KeyChord> ParseChord(const std::string& text) {
    KeyChord chord;
    std::size_t at = 0;
    const auto take = [&](const std::string& prefix) {
        if (text.compare(at, prefix.size(), prefix) != 0) return false;
        at += prefix.size();
        return true;
    };
    chord.ctrl = take("Ctrl+");
    chord.shift = take("Shift+");
    const std::string name = text.substr(at);
    if (text.empty()) return chord;
    for (const auto& n : kNames) if (name == n.name) chord.key = n.key;
    if (name.size() == 1 && name[0] > 32 && name[0] < 127) chord.key = name[0];
    for (int i = 0; i < 12; ++i) if (name == "F" + std::to_string(i + 1)) chord.key = kF1 + i;
    if (chord.key == 0) return std::nullopt;
    return chord;
}

KeyMap::KeyMap() {
    for (std::size_t i = 0; i < kActionCount; ++i) chords_[i] = kActions[i].standard;
}

std::optional<Action> KeyMap::Assign(Action action, KeyChord chord) {
    for (std::size_t i = 0; chord.key != 0 && i < kActionCount; ++i) {
        if (static_cast<Action>(i) != action && chords_[i] == chord) return static_cast<Action>(i);
    }
    chords_[static_cast<std::size_t>(action)] = chord;
    return std::nullopt;
}

}
