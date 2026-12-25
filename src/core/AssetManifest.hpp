#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace gravity {

// Where a 3D model comes from. The list is assets/asset_manifest.json, which is built into the program.
struct AssetInfo {
    std::string file;  // inside assets/models
    std::string title, author, source, licence, licenceUrl, note;
    bool commercialUse = true;
};
const std::vector<AssetInfo>& AssetManifest();
const AssetInfo* FindAsset(std::string_view file);  // nullptr for models that the user added

// The picture of a catalog object or scene, inside the assets folder: "Halley's Comet" is thumbnails/halley_s_comet.png.
std::string ThumbnailPath(std::string_view name);

}
