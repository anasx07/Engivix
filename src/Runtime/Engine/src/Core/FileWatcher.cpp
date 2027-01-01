#include "Engivix/Core/FileWatcher.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/TaskScheduler.h"
#include <filesystem>
#include <algorithm>
#include <chrono>
#include <unordered_map>

#if defined(_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>

    static std::string WideToUtf8(const std::wstring& wstr) {
        if (wstr.empty()) return "";
        int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), NULL, 0, NULL, NULL);
        if (sizeNeeded <= 0) return "";
        std::string strTo(static_cast<size_t>(sizeNeeded), 0);
        WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), strTo.data(), sizeNeeded, NULL, NULL);
        return strTo;
    }

    static std::wstring Utf8ToWide(const std::string& str) {
        if (str.empty()) return L"";
        int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), NULL, 0);
        if (sizeNeeded <= 0) return L"";
        std::wstring wstrTo(static_cast<size_t>(sizeNeeded), 0);
        MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), wstrTo.data(), sizeNeeded);
        return wstrTo;
    }
#endif

namespace Engivix {

    FileWatcher::FileWatcher(const std::string& directoryPath, ActionCallback callback)
        : m_DirectoryPath(directoryPath), m_Callback(callback) {
        
        // Normalize directory path to absolute
        try {
            if (std::filesystem::exists(m_DirectoryPath)) {
                m_DirectoryPath = std::filesystem::absolute(m_DirectoryPath).lexically_normal().string();
            }
        } catch (...) {}

#if defined(_WIN32)
        m_ShutdownEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
        m_OverlappedEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
#endif
    }

    FileWatcher::~FileWatcher() {
        Stop();
#if defined(_WIN32)
        if (m_ShutdownEvent) {
            CloseHandle((HANDLE)m_ShutdownEvent);
            m_ShutdownEvent = nullptr;
        }
        if (m_OverlappedEvent) {
            CloseHandle((HANDLE)m_OverlappedEvent);
            m_OverlappedEvent = nullptr;
        }
#endif
    }

    void FileWatcher::Start() {
        std::lock_guard<std::mutex> lifecycleLock(m_LifecycleMutex);
        if (m_Running.load()) return;

        // A previous watcher may have exited after an I/O error without Stop()
        // being called. Reap it before assigning a new std::thread.
        if (m_Thread.joinable()) {
            if (m_Thread.get_id() == std::this_thread::get_id()) return;
            m_Thread.join();
        }

#if defined(_WIN32)
        // The shutdown event is manual-reset and remains signaled after Stop().
        if (m_ShutdownEvent) ResetEvent((HANDLE)m_ShutdownEvent);
        if (m_OverlappedEvent) ResetEvent((HANDLE)m_OverlappedEvent);
#endif

        m_Running = true;
        m_Thread = std::thread(&FileWatcher::RunWatcher, this);
        ENG_CORE_INFO("FileWatcher started on: {0}", m_DirectoryPath);
    }

    void FileWatcher::Stop() {
        std::lock_guard<std::mutex> lifecycleLock(m_LifecycleMutex);
        const bool wasRunning = m_Running.exchange(false);

#if defined(_WIN32)
        if (wasRunning && m_ShutdownEvent) {
            SetEvent((HANDLE)m_ShutdownEvent);
        }
#endif
        m_StopCondition.notify_all();

        if (m_Thread.joinable()) {
            if (m_Thread.get_id() == std::this_thread::get_id()) return;
            m_Thread.join();
        }
        if (wasRunning) ENG_CORE_INFO("FileWatcher stopped on: {0}", m_DirectoryPath);
    }

    void FileWatcher::RunWatcher() {
        auto dispatchChange = [this](const std::string& fullPath, const std::string& action) {
            if (!m_Callback) return;
            if (Service<TaskScheduler>::IsRegistered()) {
                TaskScheduler::Get().EnqueueMainThread([cb = m_Callback, fullPath, action]() {
                    cb(fullPath, action);
                });
            } else {
                m_Callback(fullPath, action);
            }
        };

#if defined(_WIN32)
        std::wstring dirWide = Utf8ToWide(m_DirectoryPath);
        HANDLE hDir = CreateFileW(
            dirWide.c_str(),
            FILE_LIST_DIRECTORY,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
            NULL
        );

        if (hDir == INVALID_HANDLE_VALUE) {
            ENG_CORE_ERROR("FileWatcher: Failed to open directory handle for {0}", m_DirectoryPath);
            m_Running = false;
            return;
        }

        std::vector<BYTE> buffer(64 * 1024);
        OVERLAPPED overlapped = {};
        overlapped.hEvent = (HANDLE)m_OverlappedEvent;

        while (m_Running) {
            ResetEvent((HANDLE)m_OverlappedEvent);
            DWORD bytesReturned = 0;

            BOOL success = ReadDirectoryChangesW(
                hDir,
                buffer.data(),
                static_cast<DWORD>(buffer.size()),
                TRUE, // watch subtree (recursive)
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE,
                NULL,
                &overlapped,
                NULL
            );

            if (!success) {
                DWORD err = GetLastError();
                if (err != ERROR_IO_PENDING) {
                    ENG_CORE_ERROR("FileWatcher: ReadDirectoryChangesW failed with error {0}", err);
                    break;
                }
            }

            HANDLE handles[2] = { (HANDLE)m_OverlappedEvent, (HANDLE)m_ShutdownEvent };
            DWORD waitResult = WaitForMultipleObjects(2, handles, FALSE, INFINITE);

            if (waitResult == WAIT_OBJECT_0) {
                // Change event occurred!
                DWORD bytesTransferred = 0;
                if (GetOverlappedResult(hDir, &overlapped, &bytesTransferred, TRUE) && bytesTransferred > 0) {
                    const size_t totalBytes = std::min<size_t>(bytesTransferred, buffer.size());
                    size_t offset = 0;
                    while (offset + offsetof(FILE_NOTIFY_INFORMATION, FileName) <= totalBytes) {
                        const auto* pNotify = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data() + offset);
                        const size_t maxNameBytes = totalBytes - (offset + offsetof(FILE_NOTIFY_INFORMATION, FileName));
                        const size_t safeNameBytes = std::min<size_t>(pNotify->FileNameLength, maxNameBytes);
                        std::wstring relPathWide(pNotify->FileName, safeNameBytes / sizeof(wchar_t));
                        std::string relPath = WideToUtf8(relPathWide);
                        
                        // Ignore standard editor temp / backup files or directory nodes
                        if (!relPath.empty() && !relPath.starts_with(".") && !relPath.contains(".tmp")) {
                            std::string fullPath = (std::filesystem::path(m_DirectoryPath) / relPath).string();
                            std::replace(fullPath.begin(), fullPath.end(), '\\', '/');

                            std::string actionStr;
                            switch (pNotify->Action) {
                                case FILE_ACTION_ADDED:
                                case FILE_ACTION_RENAMED_NEW_NAME:
                                    actionStr = "added";
                                    break;
                                case FILE_ACTION_REMOVED:
                                case FILE_ACTION_RENAMED_OLD_NAME:
                                    actionStr = "removed";
                                    break;
                                case FILE_ACTION_MODIFIED:
                                    actionStr = "modified";
                                    break;
                            }

                            if (!actionStr.empty()) dispatchChange(fullPath, actionStr);
                        }

                        if (pNotify->NextEntryOffset == 0) break;
                        if (pNotify->NextEntryOffset > totalBytes - offset) break;
                        offset += pNotify->NextEntryOffset;
                    }
                }
            } else {
                // Shutdown signaled or error
                CancelIo(hDir);
                DWORD transferred = 0;
                GetOverlappedResult(hDir, &overlapped, &transferred, TRUE);
                break;
            }
        }

        CloseHandle(hDir);
#else
        struct FileState {
            std::filesystem::file_time_type LastWriteTime{};
            std::uintmax_t Size = 0;
        };
        using FileSnapshot = std::unordered_map<std::string, FileState>;

        auto captureSnapshot = [this]() {
            FileSnapshot snapshot;
            std::error_code error;
            if (!std::filesystem::is_directory(m_DirectoryPath, error)) return snapshot;

            const auto options = std::filesystem::directory_options::skip_permission_denied;
            std::filesystem::recursive_directory_iterator it(m_DirectoryPath, options, error);
            const std::filesystem::recursive_directory_iterator end;
            for (; it != end; it.increment(error)) {
                if (error) {
                    error.clear();
                    continue;
                }

                const auto entry = *it;
                if (entry.is_regular_file(error)) {
                    const std::string relativePath = std::filesystem::relative(entry.path(), m_DirectoryPath, error).generic_string();
                    if (!error && !relativePath.empty() && !relativePath.starts_with(".") && !relativePath.contains(".tmp")) {
                        FileState state;
                        state.LastWriteTime = entry.last_write_time(error);
                        if (error) error.clear();
                        state.Size = entry.file_size(error);
                        if (error) error.clear();
                        snapshot.emplace(relativePath, state);
                    }
                }
                if (error) error.clear();
            }
            return snapshot;
        };

        FileSnapshot previousSnapshot = captureSnapshot();
        while (m_Running) {
            {
                std::unique_lock<std::mutex> stopLock(m_StopMutex);
                if (m_StopCondition.wait_for(stopLock, std::chrono::milliseconds(500), [this]() {
                    return !m_Running.load();
                })) break;
            }

            FileSnapshot currentSnapshot = captureSnapshot();
            for (const auto& [relativePath, currentState] : currentSnapshot) {
                const auto previous = previousSnapshot.find(relativePath);
                const std::string fullPath = (std::filesystem::path(m_DirectoryPath) / relativePath).lexically_normal().string();
                if (previous == previousSnapshot.end()) {
                    dispatchChange(fullPath, "added");
                } else if (previous->second.LastWriteTime != currentState.LastWriteTime ||
                           previous->second.Size != currentState.Size) {
                    dispatchChange(fullPath, "modified");
                }
            }
            for (const auto& [relativePath, previousState] : previousSnapshot) {
                (void)previousState;
                if (!currentSnapshot.contains(relativePath)) {
                    const std::string fullPath = (std::filesystem::path(m_DirectoryPath) / relativePath).lexically_normal().string();
                    dispatchChange(fullPath, "removed");
                }
            }
            previousSnapshot = std::move(currentSnapshot);
        }
#endif
        m_Running.store(false);
    }

}
