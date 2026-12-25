#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace gravity {

// Writes beside the target first, so that a full disk or a crash cannot ruin the previous version.
// On failure outError says what to do about it.
bool WriteFileSafely(const std::filesystem::path& path, std::string_view bytes, std::string& outError);
std::optional<std::string> ReadWholeFile(const std::filesystem::path& path);

uint64_t HashText(std::string_view text);  // the same in every version of this program

// %APPDATA%/GravityPlayground, created if it is missing. Empty if Windows names no such folder.
std::filesystem::path UserDataDir();

}
