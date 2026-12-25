#include "ui/OutlinerPanel.hpp"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <map>

#include "ui/InspectorPanel.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

constexpr const char* kPayload = "GRAVITY_BODY";
constexpr const char* kNoSystem = "No collection";

const CelestialVisuals& looksOf(const UiContext& c, uint64_t id) {
    static const CelestialVisuals debris{0, "Debris"};
    const auto it = c.visuals.find(id);
    return it != c.visuals.end() ? it->second : debris;
}

// True if `id` is `ancestor` or filed somewhere below it.
bool isBelow(const UiContext& c, uint64_t id, uint64_t ancestor) {
    for (int depth = 0; id != 0 && depth < 1000; ++depth) {
        if (id == ancestor) return true;
        id = looksOf(c, id).parentId;
    }
    return id != 0;  // a loop, from a damaged file
}

}

CelestialVisuals& OutlinerPanel::edit(UiContext& c, uint64_t id) {
    c.edits.Touch(c.world, c.visuals, id);
    return c.visuals.try_emplace(id, CelestialVisuals{id, "Debris"}).first->second;
}

void OutlinerPanel::rebuild(const UiContext& c) {
    const int frame = ImGui::GetFrameCount();
    // Thousands of names are not sorted again in every frame.
    if (builtBodies_ == c.world.bodies.size() && builtNextId_ == c.world.nextId && builtRevision_ == c.history.revision() && frame - builtFrame_ < 60) return;
    builtBodies_ = c.world.bodies.size();
    builtNextId_ = c.world.nextId;
    builtRevision_ = c.history.revision();
    builtFrame_ = frame;
    std::map<std::string, std::vector<uint64_t>> byName;
    children_.clear();
    for (const Body& body : c.world.bodies) {
        const CelestialVisuals& v = looksOf(c, body.id);
        if (!filter_.PassFilter(v.name.c_str()) && !filter_.PassFilter(CelestialTypeName(v.type)) && !filter_.PassFilter(v.group.c_str())) continue;
        if (grouping_ == Grouping::Parent) {
            // A search shows its results as a flat list, or a match could hide below a body that is not one.
            const bool filed = !filter_.IsActive() && v.parentId != 0 && c.visuals.count(v.parentId) && !isBelow(c, v.parentId, body.id);
            children_[filed ? v.parentId : 0].push_back(body.id);
        } else {
            byName[grouping_ == Grouping::Type ? CelestialTypeName(v.type) : v.group.empty() ? kNoSystem : v.group].push_back(body.id);
        }
    }
    groups_.clear();
    for (auto& entry : byName) groups_.push_back({entry.first, std::move(entry.second)});
}

void OutlinerPanel::drawSwitches(UiContext& c, const std::vector<uint64_t>& ids) {
    bool shown = false, locked = !ids.empty();
    for (const uint64_t id : ids) {
        shown |= !looksOf(c, id).hidden;
        locked &= looksOf(c, id).locked;
    }
    ImGui::TableSetColumnIndex(1);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, 0.0f});
    if (Checkbox("##show", &shown)) for (const uint64_t id : ids) edit(c, id).hidden = !shown;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show or hide. Hidden bodies are still simulated.");
    ImGui::TableSetColumnIndex(2);
    if (Checkbox("##lock", &locked)) for (const uint64_t id : ids) edit(c, id).locked = locked;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lock against picking, editing and deleting.");
    ImGui::PopStyleVar();
}

void OutlinerPanel::drawMenu(UiContext& c, uint64_t id) {
    if (!ImGui::BeginPopupContextItem("menu")) return;
    if (ImGui::IsWindowAppearing()) collection_ = looksOf(c, id).group;
    const uint64_t selected = c.controller.selectedId;
    if (ImGui::MenuItem("Zoom to it")) {
        c.controller.selectedId = id;
        c.controller.FocusSelected(c.world, c.camera);
    }
    const std::string under = "File under " + looksOf(c, selected).name;
    if (ImGui::MenuItem(selected ? under.c_str() : "File under the selected body", nullptr, false, selected && !isBelow(c, selected, id))) edit(c, id).parentId = selected;
    if (ImGui::MenuItem("Take out of its parent", nullptr, false, looksOf(c, id).parentId != 0)) edit(c, id).parentId = 0;
    ImGui::SeparatorText("Collection");
    ImGui::SetNextItemWidth(12.0f * ImGui::GetFontSize());
    const bool enter = ImGui::InputText("##collection", &collection_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (Button("Move") || enter) {
        edit(c, id).group = collection_;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void OutlinerPanel::drawRow(UiContext& c, uint64_t id, bool leaf, bool* open) {
    const CelestialVisuals& v = looksOf(c, id);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::PushID(static_cast<int>(id));
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (leaf) flags |= ImGuiTreeNodeFlags_Leaf;
    if (c.controller.IsSelected(id)) flags |= ImGuiTreeNodeFlags_Selected;
    if (v.hidden) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    *open = ImGui::TreeNodeEx("row", flags, "%s", v.name.empty() ? "(no name)" : v.name.c_str());
    if (v.hidden) ImGui::PopStyleColor();
    if (ImGui::IsItemClicked() || (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter, false))) {
        if (ImGui::GetIO().KeyShift || ImGui::GetIO().KeyCtrl) c.controller.ToggleSelected(id);
        else c.controller.selectedId = id;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) c.controller.FocusSelected(c.world, c.camera);
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(kPayload, &id, sizeof(id));
        ImGui::TextUnformatted(v.name.c_str());
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayload)) {
            const uint64_t dropped = *static_cast<const uint64_t*>(p->Data);
            if (!isBelow(c, id, dropped)) edit(c, dropped).parentId = id;
        }
        ImGui::EndDragDropTarget();
    }
    drawMenu(c, id);
    drawSwitches(c, {id});
    ImGui::PopID();
}

void OutlinerPanel::drawTree(UiContext& c, uint64_t id, int depth) {
    const auto below = children_.find(id);
    const bool leaf = below == children_.end() || depth > 50;
    bool open = false;
    drawRow(c, id, leaf, &open);
    if (leaf || !open) return;
    ImGui::TreePush(reinterpret_cast<void*>(static_cast<uintptr_t>(id)));
    const std::vector<uint64_t> ids = below->second;
    for (const uint64_t child : ids) drawTree(c, child, depth + 1);
    ImGui::TreePop();
}

void OutlinerPanel::drawGroup(UiContext& c, const Group& group) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::PushID(group.name.c_str());
    if (group.ids.size() <= 40 || filter_.IsActive()) ImGui::SetNextItemOpen(true, filter_.IsActive() ? ImGuiCond_Always : ImGuiCond_Once);
    const bool open = ImGui::TreeNodeEx("group", ImGuiTreeNodeFlags_SpanAvailWidth, "%s (%d)", group.name.c_str(), static_cast<int>(group.ids.size()));
    if (grouping_ == Grouping::System && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayload)) {
            edit(c, *static_cast<const uint64_t*>(p->Data)).group = group.name == kNoSystem ? "" : group.name;
        }
        ImGui::EndDragDropTarget();
    }
    drawSwitches(c, group.ids);
    if (open) {
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(group.ids.size()));
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                bool ignored = false;
                drawRow(c, group.ids[static_cast<std::size_t>(i)], true, &ignored);
            }
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void OutlinerPanel::Draw(UiContext& c) {
    if (ImGui::Begin("Outliner")) {
        static constexpr const char* kNames[] = {"By type", "By collection", "By parent"};
        const float em = ImGui::GetFontSize();
        ImGui::SetNextItemWidth(8.0f * em);
        if (EnumCombo("##grouping", grouping_, kNames)) builtFrame_ = -1000;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputTextWithHint("##filter", "Search bodies", filter_.InputBuf, IM_ARRAYSIZE(filter_.InputBuf))) {
            filter_.Build();
            builtFrame_ = -1000;
        }
        rebuild(c);
        const bool empty = groups_.empty() && children_.empty();
        if (c.world.bodies.empty()) ImGui::TextWrapped("The scene is empty. Pick something from the Library.");
        else if (empty) ImGui::TextWrapped("No body matches \"%s\".", filter_.InputBuf);
        else if (ImGui::BeginTable("bodies", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Show", ImGuiTableColumnFlags_WidthFixed, 2.6f * em);
            ImGui::TableSetupColumn("Lock", ImGuiTableColumnFlags_WidthFixed, 2.6f * em);
            ImGui::TableHeadersRow();
            if (grouping_ == Grouping::Parent) {
                const auto roots = children_.find(0);
                // shortcut: rows of a tree are not clipped, so it stops at 2000 top rows; group by type for more.
                const std::vector<uint64_t> ids = roots != children_.end() ? roots->second : std::vector<uint64_t>();
                for (std::size_t i = 0; i < std::min<std::size_t>(ids.size(), 2000); ++i) drawTree(c, ids[i], 0);
                if (ids.size() > 2000) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextDisabled("%d more. Group by type to see them.", static_cast<int>(ids.size()) - 2000);
                }
            } else {
                for (const Group& group : groups_) drawGroup(c, group);
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

}
