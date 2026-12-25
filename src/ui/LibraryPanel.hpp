#pragma once

#include <imgui.h>

#include <string>
#include <string_view>

#include "rendering/Thumbnails.hpp"
#include "ui/SystemGeneratorModal.hpp"
#include "ui/UiContext.hpp"

namespace gravity {

// Left sidebar: everything that can be put into the world.
class LibraryPanel {
public:
    static constexpr const char* kDragType = "ObjectPreset";  // carries a const ObjectPreset*

    void Draw(UiContext& c);
    bool Card(const char* scene, float width);  // a picture with the name below; true once it is pressed
    void DrawGenerator(UiContext& c) { generator_.Draw(c); }  // also while the panel is closed
    void OpenGenerator() { generator_.Open(); }

private:
    enum class Show { Everything, Favourites, Used, Category };
    bool entry(UiContext& c, const char* name, const glm::vec4* color, ModelingKind kind, bool selected, const ObjectPreset* object, bool isScene);
    void menu(UiContext& c, const char* name, const ObjectPreset* object);
    void chooseShown(int tab);
    bool passes(const UiContext& c, const std::string& name, std::string_view category) const;
    // Calls draw(item) for all wanted items that should be listed, under headings or in the order they were used.
    template <class List, class Wanted, class Each> void list(const UiContext& c, const List& all, const Wanted& wanted, const Each& draw);
    void drawObjects(UiContext& c);
    void drawScenes(UiContext& c, bool structures);
    void drawPhenomena(UiContext& c);

    ImGuiTextFilter filter_;
    Show show_ = Show::Everything;
    std::string category_;
    Thumbnails thumbnails_;
    SystemGeneratorModal generator_;
    bool addToScene_ = false;
    int variation_ = 42;
    int particles_ = 3000;
};

}
