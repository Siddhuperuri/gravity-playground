#pragma once

#include <imgui.h>

#include "astronomy/CelestialTypes.hpp"
#include "core/AppSettings.hpp"

namespace gravity {

// Colours with a meaning. ApplyTheme picks shades that stay readable on its panels.
namespace Palette {
inline ImU32 kAccent = IM_COL32(0x22, 0xB8, 0xDC, 255);
inline ImU32 kAccentBright = IM_COL32(0x5F, 0xE1, 0xFF, 255);
inline ImU32 kGood = IM_COL32(0x4A, 0xDE, 0x9C, 255);
inline ImU32 kWarning = IM_COL32(0xFF, 0xB5, 0x47, 255);
inline ImU32 kError = IM_COL32(0xFF, 0x7B, 0x8E, 255);
inline ImU32 kViolet = IM_COL32(0xB7, 0xA2, 0xFF, 255);
}

inline bool HasSky(Theme theme) { return theme == Theme::ObsidianDark || theme == Theme::DeepSpaceBlue; }
void ApplyTheme(Theme theme);  // replaces the whole style; scale sizes for the display afterwards
inline void ApplyScientificDarkTheme() { ApplyTheme(Theme::ObsidianDark); }

// Lettering for names and headings.
inline ImFont* DisplayFont() { return ImGui::GetIO().Fonts->Fonts.back(); }

// A pill that says how far to trust something: [Physical], [Approx] or [Visual].
void DrawModelingBadge(ModelingKind kind);
ImVec2 ModelingBadgeSize(ModelingKind kind);

}
