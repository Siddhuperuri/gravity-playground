#include "ui/LibraryPanel.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

#include "core/AssetManifest.hpp"
#include "physics/Constants.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

void star(ImDrawList& list, ImVec2 centre, float radius, bool filled, ImU32 color) {
    ImVec2 points[10];
    for (int i = 0; i < 10; ++i) {
        const float angle = static_cast<float>(PI) * (0.2f * static_cast<float>(i) - 0.5f), r = i % 2 == 0 ? radius : 0.45f * radius;
        points[i] = {centre.x + r * std::cos(angle), centre.y + r * std::sin(angle)};
    }
    if (filled) list.AddConcavePolyFilled(points, 10, color);
    list.AddPolyline(points, 10, color, ImDrawFlags_Closed, 1.5f);
}

// Prints a heading when the category changes.
void heading(std::string_view& current, std::string_view category) {
    if (current == category) return;
    current = category;
    ImGui::SeparatorText(current.data());
}

}

bool LibraryPanel::entry(UiContext& c, const char* name, const glm::vec4* color, ModelingKind kind, bool selected, const ObjectPreset* object, bool isScene) {
    ImGui::PushID(name);
    const float line = ImGui::GetTextLineHeight(), size = ImGui::GetFontSize(), height = 2.0f * line + 12.0f, picture = height - 6.0f;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float left = ImGui::GetCursorPosX(), top = ImGui::GetCursorPosY(), right = left + ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemAllowOverlap();  // the badge and the star are on top
    const bool clicked = ImGui::Selectable("##entry", selected, 0, {0.0f, height});
    const bool isPlaceable = object || isScene;
    if (object && ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(kDragType, &object, sizeof(object));
        ImGui::Text("%s: drop it into the viewport", name);
        ImGui::EndDragDropSource();
    }
    if (object && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && !ImGui::IsPopupOpen("menu")) {
        const Body body = ObjectCatalog::MakeBody(*object);
        ImGui::SetTooltip("%s\nMass %.4g kg, radius %s\n\nClick, then launch it in the viewport.\nOr drag it there to add it on a round orbit.\nRight-click for more.",
                          name, body.mass, DistanceText(body.radius).c_str());
    }
    if (isPlaceable && ImGui::BeginPopupContextItem("menu")) {
        menu(c, name, object);
        ImGui::EndPopup();
    }

    ImDrawList& list = *ImGui::GetWindowDrawList();
    float x = at.x + 3.0f;
    const unsigned texture = isPlaceable && ImGui::IsRectVisible(at, {at.x + height, at.y + height}) ? thumbnails_.Get(ThumbnailPath(name)) : 0;
    if (texture) {
        list.AddImageRounded(static_cast<ImTextureID>(texture), {x, at.y + 3.0f}, {x + picture, at.y + 3.0f + picture}, {0.0f, 0.0f}, {1.0f, 1.0f}, IM_COL32_WHITE, 4.0f);
    } else if (color) {
        list.AddCircleFilled({x + 0.5f * picture, at.y + 0.5f * height}, 0.3f * size, ImGui::ColorConvertFloat4ToU32({color->r, color->g, color->b, 1.0f}));
    }
    if (isPlaceable) x += picture + 0.5f * size;
    list.AddText({x, at.y + 4.0f}, ImGui::GetColorU32(ImGuiCol_Text), name);
    const ImVec2 after = ImGui::GetCursorPos();
    ImGui::SetCursorPos({left + x - at.x, top + line + 7.0f});
    DrawModelingBadge(kind);
    if (isPlaceable) {
        const bool favourite = c.settings.IsFavourite(name);
        const float side = 1.6f * size;
        ImGui::SetCursorPos({right - side - 2.0f, top + 0.5f * (height - side)});
        if (ImGui::InvisibleButton("##favourite", {side, side}, ImGuiButtonFlags_EnableNav)) c.settings.ToggleFavourite(name);
        const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        const ImVec2 min = ImGui::GetItemRectMin();
        star(list, {min.x + 0.5f * side, min.y + 0.5f * side}, 0.4f * size, favourite, favourite ? Palette::kWarning : ImGui::GetColorU32(hot ? ImGuiCol_Text : ImGuiCol_TextDisabled));
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip(favourite ? "Remove from favourites" : "Add to favourites");
    }
    ImGui::SetCursorPos(after);
    ImGui::Dummy({0.0f, 0.0f});  // so that the list knows how far it reaches
    ImGui::SetCursorPos(after);
    ImGui::PopID();
    return clicked;
}

bool LibraryPanel::Card(const char* scene, float width) {
    const float pad = ImGui::GetStyle().FramePadding.y, picture = width - 2.0f * pad;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool pressed = Button((std::string("##") + scene).c_str(), {width, picture + 2.0f * ImGui::GetTextLineHeight() + 3.0f * pad});
    ImDrawList& list = *ImGui::GetWindowDrawList();
    if (const unsigned texture = thumbnails_.Get(ThumbnailPath(scene))) {
        list.AddImageRounded(static_cast<ImTextureID>(texture), {at.x + pad, at.y + pad}, {at.x + pad + picture, at.y + pad + picture}, {0.0f, 0.0f}, {1.0f, 1.0f}, IM_COL32_WHITE, 4.0f);
    }
    list.AddText(ImGui::GetFont(), ImGui::GetFontSize(), {at.x + pad, at.y + picture + 2.0f * pad}, ImGui::GetColorU32(ImGuiCol_Text), scene, nullptr, picture);
    return pressed;
}

void LibraryPanel::menu(UiContext& c, const char* name, const ObjectPreset* object) {
    if (object && ImGui::MenuItem("Add at the centre of the view")) {
        c.controller.Add(*object, c.camera.position, c.world, c.visuals);
        c.settings.AddUsed(name);
    }
    if (ImGui::MenuItem(c.settings.IsFavourite(name) ? "Remove from favourites" : "Add to favourites")) c.settings.ToggleFavourite(name);
    if (!object) return;
    ImGui::SeparatorText("3D model");
    const AssetInfo* a = FindAsset(object->modelPath);
    if (!a) {
        ImGui::TextDisabled(object->modelPath.empty() ? "None. Drawn by this program." : "Not in the list of credits.");
        return;
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 24.0f * ImGui::GetFontSize());
    ImGui::Text("%s by %s", a->title.c_str(), a->author.c_str());
    ImGui::Text("Licence: %s", a->licence.c_str());
    if (!a->commercialUse) WarningText("Not for commercial use without the author's consent.");
    ImGui::TextDisabled("%s", a->note.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::MenuItem("Open the source page")) c.actions.openPath = a->source;
    if (ImGui::MenuItem("Open the licence")) c.actions.openPath = a->licenceUrl;
}

bool LibraryPanel::passes(const UiContext& c, const std::string& name, std::string_view category) const {
    if (filter_.IsActive()) return filter_.PassFilter(name.c_str()) || filter_.PassFilter(category.data());  // search looks at everything
    return show_ == Show::Everything || (show_ == Show::Favourites && c.settings.IsFavourite(name)) || (show_ == Show::Category && category == category_);
}

template <class List, class Wanted, class Each>
void LibraryPanel::list(const UiContext& c, const List& all, const Wanted& wanted, const Each& draw) {
    if (show_ == Show::Used && !filter_.IsActive()) {
        const std::vector<std::string> used = c.settings.used;  // a click changes the original
        for (const std::string& name : used) for (const auto& item : all) if (item.name == name && wanted(item)) draw(item);
        return;
    }
    std::string_view category;
    for (const auto& item : all) {
        if (!wanted(item) || !passes(c, item.name, item.category)) continue;
        heading(category, item.category);
        draw(item);
    }
}

void LibraryPanel::chooseShown(int tab) {
    std::vector<std::string> categories;
    const auto collect = [&](const std::string& category) { if (categories.empty() || categories.back() != category) categories.push_back(category); };
    if (tab == 0) for (const ObjectPreset& p : ObjectCatalog::All()) collect(p.category);
    else for (const Scene& s : SceneCatalog::All()) if (s.isStructure == (tab == 2)) collect(s.category);
    if (show_ == Show::Category && std::find(categories.begin(), categories.end(), category_) == categories.end()) show_ = Show::Everything;  // of another tab
    const char* names[] = {"Everything", "Favourites", "Recently used"};
    FieldLabel("Show");
    if (!ImGui::BeginCombo("##show", show_ == Show::Category ? category_.c_str() : names[static_cast<int>(show_)])) return;
    for (int i = 0; i < 3; ++i) if (ImGui::Selectable(names[i], static_cast<int>(show_) == i)) show_ = static_cast<Show>(i);
    ImGui::Separator();
    for (const std::string& category : categories) {
        if (!ImGui::Selectable(category.c_str(), show_ == Show::Category && category_ == category)) continue;
        show_ = Show::Category;
        category_ = category;
    }
    ImGui::EndCombo();
}

void LibraryPanel::drawObjects(UiContext& c) {
    list(c, ObjectCatalog::All(), [](const ObjectPreset&) { return true; }, [&](const ObjectPreset& p) {
        if (!entry(c, p.name.c_str(), &p.color, p.modelingKind, c.controller.mode == ToolMode::Spawn && c.controller.preset == &p, &p, false)) return;
        c.controller.CancelDrag();
        c.controller.preset = &p;
        c.controller.mode = ToolMode::Spawn;
        c.settings.AddUsed(p.name);
        ImGui::SetWindowFocus("Viewport");  // so that its keys work at once
    });
}

void LibraryPanel::drawScenes(UiContext& c, bool structures) {
    list(c, SceneCatalog::All(), [structures](const Scene& s) { return s.isStructure == structures; }, [&](const Scene& s) {
        if (!entry(c, s.name, nullptr, s.modelingKind, false, nullptr, true)) return;
        c.actions.load = LoadRequest{&s, addToScene_, static_cast<uint32_t>(variation_), particles_};
        c.settings.AddUsed(s.name);
        ImGui::SetWindowFocus("Viewport");
    });
}

void LibraryPanel::drawPhenomena(UiContext& c) {
    if (!filter_.IsActive()) {
        ImGui::TextWrapped("Pick an event, then click in the viewport to trigger it.");
        Checkbox("Explosions push bodies", &c.physics.blastPushes);
    }
    std::string_view category;
    for (const PhenomenonType type : {PhenomenonType::Supernova, PhenomenonType::Hypernova, PhenomenonType::GammaRayBurst,
                                      PhenomenonType::GravitationalWave}) {
        if (!filter_.PassFilter(PhenomenonName(type))) continue;
        heading(category, kPhenomenaLabel);
        const bool armed = c.controller.mode == ToolMode::Trigger && c.controller.phenomenon == type;
        if (!entry(c, PhenomenonName(type), nullptr, ModelingKind::ProceduralVisual, armed, nullptr, false)) continue;
        c.controller.CancelDrag();
        c.controller.phenomenon = type;
        c.controller.mode = ToolMode::Trigger;
        ImGui::SetWindowFocus("Viewport");
    }
}

void LibraryPanel::Draw(UiContext& c) {
    if (ImGui::Begin("Library")) {
        const float clear = filter_.IsActive() ? ImGui::CalcTextSize("Clear").x + 3.0f * ImGui::GetStyle().FramePadding.x : 0.0f;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - clear);
        if (ImGui::InputTextWithHint("##search", "Search everything", filter_.InputBuf, IM_ARRAYSIZE(filter_.InputBuf))) filter_.Build();
        if (filter_.IsActive()) {
            ImGui::SameLine();
            if (Button("Clear")) filter_.Clear();
        }
        const auto sceneOptions = [this](bool structures) {
            if (!structures && Button("Create a custom system...", {-FLT_MIN, 0.0f})) generator_.Open();
            if (ImGui::RadioButton("Replace the scene", !addToScene_)) addToScene_ = false;
            if (ImGui::RadioButton("Add at the origin", addToScene_)) addToScene_ = true;
            FieldLabel("Variation");
            if (ImGui::InputInt("##variation", &variation_)) variation_ = std::max(variation_, 0);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Another number gives another random arrangement.");
            if (!structures) return;
            FieldLabel("Particles");
            SliderInt("##particles", &particles_, 500, 15000, "%d", ImGuiSliderFlags_AlwaysClamp);
        };
        if (filter_.IsActive()) {  // search ignores the tabs
            ImGui::BeginChild("results");
            const float top = ImGui::GetCursorPosY();
            drawObjects(c);
            drawScenes(c, false);
            drawScenes(c, true);
            drawPhenomena(c);
            if (ImGui::GetCursorPosY() == top) ImGui::TextWrapped("Nothing matches \"%s\". Try a type, such as star or moon.", filter_.InputBuf);
            ImGui::EndChild();
        } else {
            // Narrow tabs, so that all four names fit.
            const float gap = 0.2f * ImGui::GetFontSize();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, {gap, gap});
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {gap, ImGui::GetStyle().FramePadding.y});
            const bool open = ImGui::BeginTabBar("categories", ImGuiTabBarFlags_FittingPolicyShrink);
            const char* names[] = {"Objects", "Systems", "Structures", "Phenomena"};
            int shown = -1;
            for (int i = 0; open && i < 4; ++i) {
                if (!ImGui::BeginTabItem(names[i])) continue;
                shown = i;
                ImGui::EndTabItem();
            }
            if (open) {
                SlidingUnderline();
                ImGui::EndTabBar();
            }
            ImGui::PopStyleVar(2);
            if (shown >= 0) {
                const int i = shown;
                if (i == 1 || i == 2) sceneOptions(i == 2);
                if (i != 3) chooseShown(i);
                ImGui::BeginChild("list");
                const float top = ImGui::GetCursorPosY();
                if (i == 0) drawObjects(c);
                else if (i == 3) drawPhenomena(c);
                else drawScenes(c, i == 2);
                if (ImGui::GetCursorPosY() == top) {
                    ImGui::TextWrapped(show_ == Show::Favourites ? "No favourites here yet. Press the star beside an entry." : "Nothing used yet. What you pick here is listed first next time.");
                }
                ImGui::EndChild();
            }
        }
    }
    ImGui::End();
}

}
