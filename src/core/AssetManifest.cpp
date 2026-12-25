#include "core/AssetManifest.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>

#include "core/AssetPaths.hpp"

namespace gravity {

const std::vector<AssetInfo>& AssetManifest() {
    static const std::vector<AssetInfo> list = [] {
        std::vector<AssetInfo> out;
        const nlohmann::json file = nlohmann::json::parse(FindEmbeddedAsset("asset_manifest.json").value());
        for (const nlohmann::json& m : file.at("models")) {
            out.push_back({m.at("file"), m.at("title"), m.at("author"), m.at("source"), m.at("licence"), m.at("licenceUrl"),
                           m.value("note", ""), m.at("commercialUse")});
        }
        return out;
    }();
    return list;
}

const AssetInfo* FindAsset(std::string_view file) {
    const std::vector<AssetInfo>& all = AssetManifest();
    const auto it = std::find_if(all.begin(), all.end(), [file](const AssetInfo& a) { return a.file == file; });
    return it == all.end() ? nullptr : &*it;
}

std::string ThumbnailPath(std::string_view name) {
    std::string file;
    for (const char c : name) {
        if (c >= 'A' && c <= 'Z') file += static_cast<char>(c + 'a' - 'A');
        else file += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
    }
    return "thumbnails/" + file + ".png";
}

}
