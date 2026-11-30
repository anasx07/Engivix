#include "Engivix/Core/FileWatcher.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/TaskScheduler.h"
#include <filesystem>
#include <algorithm>

#if defined(_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>

    static std::string WideToUtf8(const std::wstring& wstr) {
        if (wstr.empty()) return "";
        int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
        std::string strTo(sizeNeeded, 0);
        WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0], sizeNeeded, NULL, NULL);
        return strTo;
    }

    static std::wstring Utf8ToWide(const std::string& str) {
        if (str.empty()) return L"";
        int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0);
        std::wstring wstrTo(sizeNeeded, 0);
        MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstrTo[0], sizeNeeded);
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
        if (m_Running) return;
        m_Running = true;
        m_Thread = std::thread(&FileWatcher::RunWatcher, this);
        ENG_CORE_INFO("FileWatcher started on: {0}", m_DirectoryPath);
    }

    void FileWatcher::Stop() {
        if (!m_Running) return;
        m_Running = false;

#if defined(_WIN32)
        if (m_ShutdownEvent) {
            SetEvent((HANDLE)m_ShutdownEvent);
        }
#endif

        if (m_Thread.joinable()) {
            m_Thread.join();
        }
        ENG_CORE_INFO("FileWatcher stopped on: {0}", m_DirectoryPath);
    }

    void FileWatcher::RunWatcher() {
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
                    FILE_NOTIFY_INFORMATION* pNotify = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(buffer.data());
                    while (pNotify) {
                        std::wstring relPathWide(pNotify->FileName, pNotify->FileNameLength / sizeof(wchar_t));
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

                            if (!actionStr.empty() && m_Callback) {
                                if (Service<TaskScheduler>::IsRegistered()) {
                                    TaskScheduler::Get().EnqueueMainThread([cb = m_Callback, fullPath, actionStr]() {
                                        cb(fullPath, actionStr);
                                    });
                                } else {
                                    m_Callback(fullPath, actionStr);
                                }
                            }
                        }

                        if (pNotify->NextEntryOffset == 0) break;
                        pNotify = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(reinterpret_cast<BYTE*>(pNotify) + pNotify->NextEntryOffset);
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
        // Non-Windows platform fallback (no-op or simple loop)
        while (m_Running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
#endif
    }

}
