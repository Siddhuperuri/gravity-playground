#include "core/SystemStats.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>

#include <dxgi1_4.h>

namespace gravity {

uint64_t ProcessMemoryBytes() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) return 0;
    return counters.WorkingSetSize;
}

// Windows counts this for every graphics API. Loaded by hand, so that a PC without it still starts the program.
std::optional<uint64_t> GpuMemoryBytes() {
    static IDXGIAdapter3* const adapter = []() -> IDXGIAdapter3* {
        const HMODULE library = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Create = HRESULT(WINAPI*)(REFIID, void**);
        const auto create = library ? reinterpret_cast<Create>(reinterpret_cast<void*>(GetProcAddress(library, "CreateDXGIFactory1"))) : nullptr;
        IDXGIFactory1* factory = nullptr;
        if (!create || FAILED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) return nullptr;
        IDXGIAdapter1* first = nullptr;
        IDXGIAdapter3* found = nullptr;
        if (SUCCEEDED(factory->EnumAdapters1(0, &first))) {
            if (FAILED(first->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&found)))) found = nullptr;
            first->Release();
        }
        factory->Release();
        return found;
    }();
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (!adapter || FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) || info.CurrentUsage == 0) return std::nullopt;
    return info.CurrentUsage;
}

}
