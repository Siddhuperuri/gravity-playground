#pragma once

#include <string_view>
#include <vector>

#include "astronomy/StructureGenerator.hpp"
#include "astronomy/SystemGenerator.hpp"

namespace gravity {

// A ready-made system or structure together with a view and time speed that show it well.
struct Scene {
    const char* category;
    const char* name;
    ModelingKind modelingKind;
    bool isStructure;
    int type;           // SystemPresetType or StructurePresetType
    double viewRadius;  // m, from the centre to the nearest edge of the view
    double timeScale;   // simulated seconds per real second
};

namespace SceneCatalog {

const std::vector<Scene>& All();
Scene CustomSystem(const CustomSystemParams& params);  // with a view and speed that suit it
// What a new project can start with, besides nothing.
struct Template {
    const char* name;
    const char* scene;
};
inline constexpr Template kTemplates[] = {{"Solar System", "Solar System"}, {"Binary Stars", "Binary Star System"},
                                          {"Spiral Galaxy", "Spiral galaxy"}, {"Black Hole Merger", "Merging black holes"}};
const Scene* Find(std::string_view name);  // nullptr if there is no such scene

}
}
