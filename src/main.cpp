#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX  // MinGW sets it already
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>

#include "core/Application.hpp"

// The file that Explorer passes when one is opened with this program.
std::filesystem::path fileArgument() {
    int count = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments) return {};
    const std::filesystem::path file = count > 1 ? arguments[1] : L"";
    LocalFree(arguments);
    return file;
}

int main() {
    bool started = false;
    try {
        gravity::Application app(fileArgument(), gravity::UserDataDir(), true);
        started = true;
        app.run();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Fatal: %s\n", e.what());
        // There is no console window to read it in.
        const std::string text = started ? std::string("GRAVITY PLAYGROUND has to close.\n\n") + e.what() + "\n\nIf automatic backups are on, the next start offers the latest one."
                                         : std::string("GRAVITY PLAYGROUND could not start.\n\n") + e.what() + "\n\nIt needs OpenGL 3.3. Updating the graphics driver often helps.";
        MessageBoxA(nullptr, text.c_str(), "GRAVITY PLAYGROUND", MB_OK | MB_ICONERROR);
        return 1;
    }
    return 0;
}
