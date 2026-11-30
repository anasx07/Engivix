#pragma once
#include "Engivix/Core.h"
#include <string>
#include <functional>
#include <thread>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <vector>

namespace Engivix {

    class ENG_VFS_API FileWatcher {
    public:
        // Callback signature: void(const std::string& absolutePath, const std::string& action)
        // action can be: "added", "removed", "modified"
        using ActionCallback = std::function<void(const std::string&, const std::string&)>;

        FileWatcher(const std::string& directoryPath, ActionCallback callback);
        ~FileWatcher();

        void Start();
        void Stop();

        const std::string& GetDirectory() const { return m_DirectoryPath; }

    private:
        void RunWatcher();

        std::string m_DirectoryPath;
        ActionCallback m_Callback;
        std::thread m_Thread;
        std::atomic<bool> m_Running{false};
        std::mutex m_LifecycleMutex;
        std::mutex m_StopMutex;
        std::condition_variable m_StopCondition;

#if defined(_WIN32)
        void* m_ShutdownEvent = nullptr;
        void* m_OverlappedEvent = nullptr;
#endif
    };

}
