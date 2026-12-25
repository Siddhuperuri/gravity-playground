#include "core/FileDialog.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX  // MinGW sets it already
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <system_error>

namespace gravity {
namespace {

constexpr wchar_t kSceneFilter[] = L"Gravity Playground Scene (*.gplay.json;*.gplay)\0*.gplay.json;*.gplay\0All Files (*.*)\0*.*\0";
constexpr wchar_t kProgramFilter[] = L"Programs (*.exe)\0*.exe\0";

bool endsWith(const std::wstring& text, const std::wstring& end) {
    return text.size() >= end.size() && _wcsicmp(text.c_str() + text.size() - end.size(), end.c_str()) == 0;
}

std::optional<std::wstring> show(GLFWwindow* owner, const wchar_t* filter, bool save, const std::wstring& suggested, std::string& outError) {
    std::wstring name = suggested;
    name.resize(32768, L'\0');
    OPENFILENAMEW options{};
    options.lStructSize = sizeof(options);
    options.hwndOwner = glfwGetWin32Window(owner);
    options.lpstrFilter = filter;
    options.lpstrFile = name.data();
    options.nMaxFile = static_cast<DWORD>(name.size());
    // NOCHANGEDIR: otherwise browsing would change the working directory.
    options.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (save ? GetSaveFileNameW(&options) : GetOpenFileNameW(&options)) return std::wstring(name.c_str());
    if (const DWORD code = CommDlgExtendedError()) outError = "Windows could not show the file dialog (error " + std::to_string(code) + ").";
    return std::nullopt;
}

}

std::filesystem::path PicturesFolder() {
    PWSTR path = nullptr;
    const HRESULT found = SHGetKnownFolderPath(FOLDERID_Pictures, KF_FLAG_DEFAULT, nullptr, &path);
    const std::filesystem::path folder = SUCCEEDED(found) ? path : L"";
    CoTaskMemFree(path);
    return folder;
}

std::optional<std::filesystem::path> ShowOpenSceneDialog(GLFWwindow* owner, std::string& outError) {
    outError.clear();
    if (const auto name = show(owner, kSceneFilter, false, L"", outError)) return std::filesystem::path(*name);
    return std::nullopt;
}

std::optional<std::filesystem::path> ShowOpenProgramDialog(GLFWwindow* owner, std::string& outError) {
    outError.clear();
    if (const auto name = show(owner, kProgramFilter, false, L"", outError)) return std::filesystem::path(*name);
    return std::nullopt;
}

std::optional<std::filesystem::path> ShowFolderDialog(GLFWwindow* owner, const std::filesystem::path& suggested, std::string& outError) {
    outError.clear();
    const HRESULT ready = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    std::optional<std::filesystem::path> chosen;
    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileOpenDialog), reinterpret_cast<void**>(&dialog)))) {
        FILEOPENDIALOGOPTIONS options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
        using Parse = HRESULT(WINAPI*)(PCWSTR, IBindCtx*, REFIID, void**);
        const auto parse = reinterpret_cast<Parse>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"shell32.dll"), "SHCreateItemFromParsingName")));
        IShellItem* folder = nullptr;
        if (parse && SUCCEEDED(parse(suggested.c_str(), nullptr, __uuidof(IShellItem), reinterpret_cast<void**>(&folder)))) {
            dialog->SetFolder(folder);
            folder->Release();
        }
        IShellItem* result = nullptr;
        PWSTR name = nullptr;
        if (SUCCEEDED(dialog->Show(glfwGetWin32Window(owner))) && SUCCEEDED(dialog->GetResult(&result))) {
            if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &name))) chosen = std::filesystem::path(name);
            CoTaskMemFree(name);
            result->Release();
        }
        dialog->Release();
    } else {
        outError = "Windows could not show the folder dialog.";
    }
    if (SUCCEEDED(ready)) CoUninitialize();
    return chosen;
}

bool OpenWithWindows(const std::string& target, std::string& outError) {
    const auto code = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", std::filesystem::u8path(target).c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (code > 32) return true;
    outError = "Windows could not open " + target + ".";
    return false;
}

std::optional<std::filesystem::path> ShowSaveDialog(GLFWwindow* owner, const std::string& kind, const std::string& extensionText, const std::filesystem::path& suggested,
                                                    std::string& outError) {
    outError.clear();
    const std::wstring extension = std::filesystem::u8path(extensionText).wstring(), pattern = L"*" + extension;
    // Pairs of a name and a pattern, each ended by a zero. The string itself adds the last one.
    const std::wstring filter = std::filesystem::u8path(kind).wstring() + L" (" + pattern + L")" + L'\0' + pattern + L'\0' + L"All Files (*.*)" + L'\0' + L"*.*" + L'\0';
    std::wstring name = suggested.wstring();
    while (const auto chosen = show(owner, filter.c_str(), true, name, outError)) {
        name = *chosen;
        // .gplay is the same kind of file with a name that Windows can link to this program.
        if (endsWith(name, extension) || (extensionText == ".gplay.json" && endsWith(name, L".gplay"))) return std::filesystem::path(name);
        name += extension;
        // The dialog only asked about the name without its extension.
        std::error_code ignored;
        if (!std::filesystem::exists(name, ignored)) return std::filesystem::path(name);
        const std::wstring question = std::filesystem::path(name).filename().wstring() + L" already exists.\nDo you want to replace it?";
        if (MessageBoxW(glfwGetWin32Window(owner), question.c_str(), L"Confirm Save As", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) {
            return std::filesystem::path(name);
        }
    }
    return std::nullopt;
}

}
