#pragma once

#include <filesystem>
#include <optional>
#include <string>

struct GLFWwindow;

namespace gravity {

// Native dialogs that block until the user is done. No value: cancelled, or outError says what went wrong.
std::optional<std::filesystem::path> ShowOpenSceneDialog(GLFWwindow* owner, std::string& outError);
std::optional<std::filesystem::path> ShowOpenProgramDialog(GLFWwindow* owner, std::string& outError);
std::optional<std::filesystem::path> ShowFolderDialog(GLFWwindow* owner, const std::filesystem::path& suggested, std::string& outError);
// Opens a file, folder or web page with whatever Windows uses for it.
bool OpenWithWindows(const std::string& target, std::string& outError);
std::filesystem::path PicturesFolder();  // the user's own, wherever it was moved; empty if there is none
// Adds the extension if it is missing, and asks before replacing a file.
std::optional<std::filesystem::path> ShowSaveDialog(GLFWwindow* owner, const std::string& kind, const std::string& extension,
                                                    const std::filesystem::path& suggested, std::string& outError);

}
