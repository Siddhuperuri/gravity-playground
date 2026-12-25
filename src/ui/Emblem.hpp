#pragma once

#include <imgui.h>

namespace gravity {

// The logo's mark, drawn as shapes so that it can grow and glow: a planet's path that curls in towards its star.
// size is the diameter. drawn goes from 0 to 1 along the path, pulse lights the star up.
void DrawEmblem(ImDrawList& list, ImVec2 centre, float size, float drawn = 1.0f, float pulse = 0.0f, float opacity = 1.0f);

// Text with extra space between the letters. Returns its width, also without a list.
float SpacedText(ImDrawList* list, ImFont* font, float size, ImVec2 at, ImU32 color, const char* text, float gap);

// A soft light. shortcut: 24 corners, enough up to about 400 pixels.
void DrawGlow(ImDrawList& list, ImVec2 centre, float radius, ImU32 color);

ImU32 Fade(ImU32 color, float opacity);
ImU32 Blend(ImU32 from, ImU32 to, float amount);

}
