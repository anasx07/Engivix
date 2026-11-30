#pragma once

#include "Engivix/Core.h"

#include <string>
#include <filesystem>
#include <chrono>

namespace Engivix {

class ENG_PLATFORM_API DynamicLibrary {
public:
    DynamicLibrary() = default;
    explicit DynamicLibrary(const std::string& path);
    ~DynamicLibrary();

    DynamicLibrary(DynamicLibrary&& other) noexcept;
    DynamicLibrary& operator=(DynamicLibrary&& other) noexcept;
    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;

    bool Load(const std::string& path);
    void Unload();
    bool IsLoaded() const { return m_Handle != nullptr; }

    void* GetSymbolAddress(const std::string& name) const;

    template<typename T>
    T* GetSymbol(const std::string& name) const {
        return reinterpret_cast<T*>(GetSymbolAddress(name));
    }

    const std::string& GetPath() const { return m_Path; }
    bool NeedsReload() const;
    void CaptureWriteTime();

private:
    std::string m_Path;
    void* m_Handle = nullptr;
    std::filesystem::file_time_type m_LastWriteTime;
};

}