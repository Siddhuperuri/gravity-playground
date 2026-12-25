#include "ui/Emblem.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace gravity {

ImU32 Fade(ImU32 color, float opacity) {
    const float alpha = static_cast<float>((color >> IM_COL32_A_SHIFT) & 255) * std::clamp(opacity, 0.0f, 1.0f);
    return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha + 0.5f) << IM_COL32_A_SHIFT);
}

ImU32 Blend(ImU32 from, ImU32 to, float amount) {
    return ImGui::ColorConvertFloat4ToU32(ImLerp(ImGui::ColorConvertU32ToFloat4(from), ImGui::ColorConvertU32ToFloat4(to), std::clamp(amount, 0.0f, 1.0f)));
}

void DrawGlow(ImDrawList& list, ImVec2 centre, float radius, ImU32 color) {
    static constexpr int kCorners = 24;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    list.PrimReserve(3 * kCorners, kCorners + 1);
    const unsigned first = list._VtxCurrentIdx;
    list.PrimWriteVtx(centre, uv, color);
    for (int i = 0; i < kCorners; ++i) {
        const float angle = 2.0f * IM_PI * static_cast<float>(i) / kCorners;
        list.PrimWriteVtx({centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)}, uv, color & ~IM_COL32_A_MASK);
    }
    for (int i = 0; i < kCorners; ++i) {
        list.PrimWriteIdx(static_cast<ImDrawIdx>(first));
        list.PrimWriteIdx(static_cast<ImDrawIdx>(first + 1 + i));
        list.PrimWriteIdx(static_cast<ImDrawIdx>(first + 1 + (i + 1) % kCorners));
    }
}

float SpacedText(ImDrawList* list, ImFont* font, float size, ImVec2 at, ImU32 color, const char* text, float gap) {
    float x = 0.0f;
    for (const char* c = text; *c; ++c) {
        if (list) list->AddText(font, size, {at.x + x, at.y}, color, c, c + 1);
        x += font->CalcTextSizeA(size, FLT_MAX, 0.0f, c, c + 1).x + gap;
    }
    return x - gap;
}

void DrawEmblem(ImDrawList& list, ImVec2 c, float size, float drawn, float pulse, float opacity) {
    // The proportions of assets/logo.svg, whose path has a radius of 160 of 512.
    const float unit = size / 372.0f;
    drawn = std::clamp(drawn, 0.0f, 1.0f);
    const ImU32 blue = Fade(IM_COL32(0x38, 0x78, 0xF6, 255), opacity), light = Fade(IM_COL32(0x7D, 0xE2, 0xFF, 255), opacity), star = IM_COL32(0xFF, 0xC4, 0x54, 255);
    const float path = std::min(drawn / 0.85f, 1.0f), bar = std::clamp((drawn - 0.85f) / 0.15f, 0.0f, 1.0f);
    if (path > 0.01f) {
        static constexpr float kFrom = -0.733f, kSweep = -(2.0f * IM_PI - 0.733f);  // anticlockwise, from thin to thick
        const int steps = std::max(static_cast<int>(80.0f * path), 2);
        // A strip with a soft edge on either side, coloured from the upper left to the lower right.
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        const float soft = 0.7f;  // pixels
        const auto spot = [&](float part, float outwards, bool clear) {
            const float angle = kFrom + kSweep * part, radius = 160.0f * unit + outwards;
            const ImVec2 at(radius * std::cos(angle), radius * std::sin(angle));
            const ImU32 color = Blend(blue, light, 0.5f + (0.5f * at.x + 0.9f * at.y) / (370.0f * unit));
            list.PrimWriteVtx({c.x + at.x, c.y + at.y}, uv, clear ? color & ~IM_COL32_A_MASK : color);
        };
        list.PrimReserve(18 * steps, 4 * (steps + 1));
        const unsigned start = list._VtxCurrentIdx;
        for (int i = 0; i <= steps; ++i) {
            const float t = path * static_cast<float>(i) / static_cast<float>(steps), half = (3.0f + 24.0f * t) * unit;
            spot(t, half + soft, true);
            spot(t, half - soft, false);
            spot(t, -half + soft, false);
            spot(t, -half - soft, true);
        }
        for (int i = 0; i < steps; ++i) {
            for (int k = 0; k < 3; ++k) {
                const unsigned a = start + static_cast<unsigned>(4 * i + k);
                for (const unsigned v : {a, a + 1, a + 5, a, a + 5, a + 4}) list.PrimWriteIdx(static_cast<ImDrawIdx>(v));
            }
        }
        list.AddCircleFilled({c.x + 160.0f * unit * std::cos(kFrom), c.y + 160.0f * unit * std::sin(kFrom)}, 3.0f * unit, blue);
        if (path < 1.0f) list.AddCircleFilled({c.x + 160.0f * unit * std::cos(kFrom + kSweep * path), c.y + 160.0f * unit * std::sin(kFrom + kSweep * path)}, (5.0f + 24.0f * path) * unit, light);
    }
    if (bar > 0.0f) list.AddRectFilled({c.x + (185.0f - 111.0f * bar) * unit, c.y - 27.0f * unit}, {c.x + 186.0f * unit, c.y + 27.0f * unit}, light, 27.0f * unit);
    const float appear = std::min(4.0f * drawn, 1.0f);
    if (appear <= 0.0f) return;
    DrawGlow(list, c, (95.0f + 45.0f * pulse) * unit * appear, Fade(star, opacity * (0.45f + 0.4f * pulse)));
    list.AddCircleFilled(c, (43.5f + 4.0f * pulse) * unit * appear, Fade(star, opacity));
}

}
