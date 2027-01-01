#include "Engivix/Core/DynamicLibrary.h"

#ifdef ENG_PLATFORM_WINDOWS
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#else
    #include <dlfcn.h>
#endif

namespace Engivix {

DynamicLibrary::DynamicLibrary(const std::string& path) {
    Load(path);
}

DynamicLibrary::~DynamicLibrary() {
    Unload();
}

DynamicLibrary::DynamicLibrary(DynamicLibrary&& other) noexcept
    : m_Path(std::move(other.m_Path))
    , m_Handle(other.m_Handle)
    , m_LastWriteTime(other.m_LastWriteTime)
{
    other.m_Handle = nullptr;
}

DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& other) noexcept {
    if (this != &other) {
        Unload();
        m_Path = std::move(other.m_Path);
        m_Handle = other.m_Handle;
        m_LastWriteTime = other.m_LastWriteTime;
        other.m_Handle = nullptr;
    }
    return *this;
}

bool DynamicLibrary::Load(const std::string& path) {
    if (m_Handle) {
        return true;
    }
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) {
        return false;
    }
    void* handle = nullptr;
#ifdef ENG_PLATFORM_WINDOWS
    std::filesystem::path absP = std::filesystem::absolute(path, ec);
    if (!ec) {
        handle = LoadLibraryExA(absP.string().c_str(), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    }
    if (!handle) {
        handle = LoadLibraryA(path.c_str());
    }
#else
    handle = dlopen(path.c_str(), RTLD_LAZY);
#endif
    if (!handle) {
        return false;
    }
    m_Handle = handle;
    m_Path = path;
    ec.clear();
    m_LastWriteTime = std::filesystem::last_write_time(m_Path, ec);
    return true;
}

void DynamicLibrary::Unload() {
    if (!m_Handle) return;
#ifdef ENG_PLATFORM_WINDOWS
    FreeLibrary(static_cast<HMODULE>(m_Handle));
#else
    dlclose(m_Handle);
#endif
    m_Handle = nullptr;
}

bool DynamicLibrary::NeedsReload() const {
    if (!m_Handle || m_Path.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(m_Path, ec)) return false;
    auto wt = std::filesystem::last_write_time(m_Path, ec);
    if (ec) return false;
    return wt > m_LastWriteTime;
}

void DynamicLibrary::CaptureWriteTime() {
    if (!m_Path.empty()) {
        std::error_code ec;
        if (std::filesystem::exists(m_Path, ec)) {
            auto wt = std::filesystem::last_write_time(m_Path, ec);
            if (!ec) m_LastWriteTime = wt;
        }
    }
}

void* DynamicLibrary::GetSymbolAddress(const std::string& name) const {
    if (!m_Handle) return nullptr;
#ifdef ENG_PLATFORM_WINDOWS
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(m_Handle), name.c_str()));
#else
    return dlsym(m_Handle, name.c_str());
#endif
}

}
