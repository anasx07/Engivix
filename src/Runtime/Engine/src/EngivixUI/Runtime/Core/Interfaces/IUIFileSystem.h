#pragma once

#include "Engivix/Core.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Engivix::UI {

    // Standalone file-system interface decoupling EngivixUI_Core from Engivix::VFS.
    // External apps use the built-in StdUIFileSystem automatically; host engines
    // (such as Engivix) install a custom adapter via SetUIFileSystem() to read from
    // virtual mount points or packed archives (.pak).
    class ENG_UI_CORE_API IUIFileSystem {
    public:
        virtual ~IUIFileSystem() = default;

        virtual std::vector<uint8_t> ReadFile(const std::string& path) const = 0;
        virtual std::string Resolve(const std::string& path) const = 0;
        virtual std::string GetProjectRoot() const { return {}; }
    };

    // Install a custom host file-system adapter (nullptr restores the default StdUIFileSystem).
    // Caller retains ownership of the adapter instance.
    ENG_UI_CORE_API void SetUIFileSystem(IUIFileSystem* fs);

    // Returns the active UI file system (never null).
    ENG_UI_CORE_API IUIFileSystem& GetUIFileSystem();

    // Optional async task dispatcher decoupling EngivixUI_Core from Engivix::TaskScheduler.
    using UIAsyncDispatchFn = std::function<void(std::function<void()>)>;
    ENG_UI_CORE_API void SetUIAsyncDispatcher(UIAsyncDispatchFn fn);
    ENG_UI_CORE_API void DispatchUIAsyncTask(std::function<void()> task);

}
