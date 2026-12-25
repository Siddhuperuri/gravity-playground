#include "export/ChildProcess.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <system_error>
#include <vector>

#include "core/AssetPaths.hpp"

namespace gravity {

namespace fs = std::filesystem;

struct ChildProcess::Handles {
    HANDLE process = nullptr, job = nullptr, output = nullptr;
    ~Handles() {
        if (job) CloseHandle(job);  // ends the program and everything it started
        if (process) {
            WaitForSingleObject(process, 5000);  // so that its files can be deleted
            CloseHandle(process);
        }
        if (output) CloseHandle(output);
    }
};

namespace {

std::wstring wide(const std::string& text) { return fs::u8path(text).wstring(); }

// The way CommandLineToArgvW and every C runtime take a command line apart.
void quote(std::wstring& line, const std::wstring& argument) {
    if (!line.empty()) line += L' ';
    line += L'"';
    std::size_t slashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        line.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        line += c;
    }
    line.append(2 * slashes, L'\\');
    line += L'"';
}

bool isFile(const fs::path& path) {
    std::error_code ignored;
    return fs::is_regular_file(path, ignored);
}

fs::path onPath(const wchar_t* name) {
    const wchar_t* variable = _wgetenv(L"PATH");
    std::wistringstream folders(variable ? variable : L"");
    for (std::wstring folder; std::getline(folders, folder, L';');) {
        folder.erase(std::remove(folder.begin(), folder.end(), L'"'), folder.end());
        const fs::path file = fs::path(folder) / name;
        if (file.is_absolute() && isFile(file)) return file;  // never from wherever the program was started
    }
    return {};
}

}

ChildProcess::ChildProcess(std::unique_ptr<Handles> handles) : handles_(std::move(handles)) {}
ChildProcess::ChildProcess(ChildProcess&&) noexcept = default;
ChildProcess& ChildProcess::operator=(ChildProcess&&) noexcept = default;
ChildProcess::~ChildProcess() = default;

std::optional<ChildProcess> ChildProcess::Start(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& folder,
                                                std::string& outError) {
    std::wstring line;
    quote(line, program.wstring());
    for (const std::string& argument : arguments) quote(line, wide(argument));

    auto handles = std::make_unique<Handles>();
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE write = nullptr;
    if (!CreatePipe(&handles->output, &write, &inherit, 1 << 16)) {
        outError = "Windows could not make a pipe (error " + std::to_string(GetLastError()) + ").";
        return std::nullopt;
    }
    SetHandleInformation(handles->output, HANDLE_FLAG_INHERIT, 0);
    const HANDLE nothing = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);

    handles->job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(handles->job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    // Only these two. Otherwise the program would also hold every file that other threads are writing just now.
    HANDLE shared[] = {write, nothing};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> room(size);
    const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    const bool limited = InitializeProcThreadAttributeList(list, 1, 0, &size) &&
                         UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, shared,
                                                   (nothing == INVALID_HANDLE_VALUE ? 1 : 2) * sizeof(HANDLE), nullptr, nullptr);
    STARTUPINFOEXW extended{};
    STARTUPINFOW& startup = extended.StartupInfo;
    startup.cb = sizeof(extended);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nothing;
    startup.hStdOutput = startup.hStdError = write;
    extended.lpAttributeList = list;
    PROCESS_INFORMATION info{};
    const BOOL started = limited && CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE,
                                        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                                        folder.empty() ? nullptr : folder.c_str(), &startup, &info);
    const DWORD code = GetLastError();
    if (limited) DeleteProcThreadAttributeList(list);
    CloseHandle(write);
    if (nothing != INVALID_HANDLE_VALUE) CloseHandle(nothing);
    if (!started) {
        outError = "Cannot start " + program.u8string() + " (error " + std::to_string(code) + ").";
        return std::nullopt;
    }
    handles->process = info.hProcess;
    AssignProcessToJobObject(handles->job, info.hProcess);
    ResumeThread(info.hThread);
    CloseHandle(info.hThread);
    return ChildProcess(std::move(handles));
}

std::string ChildProcess::Read() {
    std::string text;
    DWORD waiting = 0;
    while (PeekNamedPipe(handles_->output, nullptr, 0, nullptr, &waiting, nullptr) && waiting > 0) {
        const std::size_t old = text.size();
        text.resize(old + waiting);
        DWORD got = 0;
        if (!ReadFile(handles_->output, &text[old], waiting, &got, nullptr)) got = 0;
        text.resize(old + got);
        if (got == 0) break;
    }
    return text;
}

std::optional<int> ChildProcess::ExitCode() {
    if (WaitForSingleObject(handles_->process, 0) != WAIT_OBJECT_0) return std::nullopt;
    DWORD code = 1;
    GetExitCodeProcess(handles_->process, &code);
    return static_cast<int>(code);
}

fs::path FindFfmpeg(const fs::path& chosen) {
    if (!chosen.empty() && isFile(chosen)) return chosen;
    const fs::path beside = GetExecutableDir() / "tools" / "ffmpeg.exe";
    return isFile(beside) ? beside : onPath(L"ffmpeg.exe");
}

fs::path FindBlender(const fs::path& chosen) {
    if (!chosen.empty() && isFile(chosen)) return chosen;
    if (const fs::path found = onPath(L"blender.exe"); !found.empty()) return found;
    std::pair<double, fs::path> newest{-1.0, {}};
    for (const wchar_t* variable : {L"ProgramFiles", L"ProgramW6432"}) {
        const wchar_t* programs = _wgetenv(variable);
        if (!programs) continue;
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(fs::path(programs) / "Blender Foundation", error)) {  // "Blender 5.3"
            const fs::path file = entry.path() / "blender.exe";
            const std::string name = entry.path().filename().u8string();
            const std::size_t digit = name.find_first_of("0123456789");
            const double version = digit == std::string::npos ? 0.0 : std::atof(name.c_str() + digit);
            if (version > newest.first && isFile(file)) newest = {version, file};
        }
    }
    return newest.second;
}

}
