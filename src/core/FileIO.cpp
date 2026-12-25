#include "core/FileIO.hpp"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

namespace gravity {

namespace fs = std::filesystem;

bool WriteFileSafely(const fs::path& path, std::string_view bytes, std::string& outError) {
    fs::path temporary = path;
    temporary += ".tmp";
    std::error_code error;
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        if (!file) {
            fs::remove(temporary, error);
            outError = "Cannot write " + path.u8string() + ". Check that the folder exists, is not read-only and has space.";
            return false;
        }
    }
    fs::rename(temporary, path, error);
    if (!error) return true;
    std::error_code ignored;
    fs::remove(temporary, ignored);
    outError = "Cannot replace " + path.u8string() + ". It may be read-only or open in another program.";
    return false;
}

std::optional<std::string> ReadWholeFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(file), {}};
    if (!file.is_open() || file.bad()) return std::nullopt;
    return text;
}

uint64_t HashText(std::string_view text) {
    uint64_t hash = 1469598103934665603ull;  // FNV-1a
    for (const char c : text) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return hash;
}

fs::path UserDataDir() {
    const wchar_t* roaming = _wgetenv(L"APPDATA");
    if (!roaming || !*roaming) return {};
    const fs::path folder = fs::path(roaming) / "GravityPlayground";
    std::error_code ignored;  // a failed write into it reports the problem
    fs::create_directories(folder, ignored);
    return folder;
}

}
