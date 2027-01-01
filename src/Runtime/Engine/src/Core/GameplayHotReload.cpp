#include "Engivix/Core/GameplayHotReload.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Application.h"
#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>

namespace Engivix {

    std::string GameplayHotReload::s_OriginalPath = "Gameplay.dll";
    std::string GameplayHotReload::s_LoadedPath = "Gameplay_loaded.dll";
    DynamicLibrary GameplayHotReload::s_GameplayLib;
    std::filesystem::file_time_type GameplayHotReload::s_LastWriteTime;
    bool GameplayHotReload::s_Initialized = false;

    void GameplayHotReload::Initialize() {
        if (s_Initialized) return;
        s_Initialized = true;
        
        std::error_code ec;
        if (std::filesystem::exists(s_OriginalPath, ec) && !ec) {
            s_LastWriteTime = std::filesystem::last_write_time(s_OriginalPath, ec);
            DoReload();
            ENG_CORE_INFO("GameplayHotReload: Initialized and loaded Gameplay.dll.");
        } else {
            ENG_CORE_INFO("GameplayHotReload: No local Gameplay.dll found, hot-reloading idle.");
        }
    }

    void GameplayHotReload::Shutdown() {
        if (!s_Initialized) return;
        s_GameplayLib.Unload();
        
        std::error_code ec;
        if (std::filesystem::exists(s_LoadedPath, ec)) {
            std::filesystem::remove(s_LoadedPath, ec);
        }
        s_Initialized = false;
        ENG_CORE_INFO("GameplayHotReload: Shutdown complete.");
    }

    void GameplayHotReload::Update() {
        if (!s_Initialized) {
            Initialize();
            return;
        }

        // Throttle filesystem polling to at most once every 500ms to avoid main-thread stutters
        static auto lastCheckTime = std::chrono::steady_clock::now();
        auto currentTime = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(currentTime - lastCheckTime).count() < 500) {
            return;
        }
        lastCheckTime = currentTime;

        std::error_code ec;
        if (!std::filesystem::exists(s_OriginalPath, ec) || ec) return;

        // Check if Gameplay.dll write time changed (recompiled)
        auto currentWriteTime = std::filesystem::last_write_time(s_OriginalPath, ec);
        if (ec) return;
        if (currentWriteTime != s_LastWriteTime) {
            s_LastWriteTime = currentWriteTime;
            
            // Introduce a tiny delay (e.g. 100ms) to ensure MSVC/compiler has finished writing the file
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            
            ENG_CORE_INFO("GameplayHotReload: Rebuild detected! Reloading Gameplay DLL...");
            DoReload();
        }
    }

    void GameplayHotReload::DoReload() {
        std::error_code ec;
        
        // 1. Thread Synchronization Barrier: Pause TaskScheduler & Flush Main Thread Tasks
        const bool schedulerPaused = Service<TaskScheduler>::IsRegistered();
        if (schedulerPaused) {
            TaskScheduler::Get().Pause();
            TaskScheduler::Get().DispatchMainThread();
        }
        struct SchedulerResumeGuard {
            bool active = false;
            ~SchedulerResumeGuard() {
                if (active && Service<TaskScheduler>::IsRegistered()) {
                    TaskScheduler::Get().Resume();
                }
            }
        } resumeGuard{ schedulerPaused };

        // 2. Suspend Active Scene & Serialize ECS State
        std::shared_ptr<Scene> scene = Application::HasInstance()
            ? Application::Get().GetSceneManager().GetActiveScene()
            : nullptr;
        bool hasActiveScene = (scene != nullptr);
        std::filesystem::path tempDir = std::filesystem::temp_directory_path(ec);
        std::string tempFile = (!ec ? (tempDir / "temp_hot_reload.exlvl").string() : "temp_hot_reload.exlvl");
        
        if (hasActiveScene) {
            ENG_CORE_INFO("GameplayHotReload: Saving active scene state...");
            SceneSerializer serializer(scene);
            serializer.Serialize(tempFile);
            
            // Clear current registry and indices to prepare for reload
            scene->ClearEntities();
        }

        // 3. Unload the active gameplay DLL
        s_GameplayLib.Unload();

        // 4. Copy the compiled DLL to loaded DLL to prevent file-locking
        if (std::filesystem::exists(s_OriginalPath, ec)) {
            std::filesystem::copy_file(s_OriginalPath, s_LoadedPath, std::filesystem::copy_options::overwrite_existing, ec);
        }

        // 5. Load the new DLL
        if (s_GameplayLib.Load(s_LoadedPath)) {
            ENG_CORE_INFO("GameplayHotReload: Successfully reloaded Gameplay_loaded.dll!");
            
            // Call dynamic entry points if exported by the newly loaded DLL!
            using FOnGameplayReloadFn = void();
            auto reloadCallback = s_GameplayLib.GetSymbol<FOnGameplayReloadFn>("OnGameplayReload");
            if (reloadCallback) {
                reloadCallback();
            }
        } else {
            ENG_CORE_ERROR("GameplayHotReload: Failed to load Gameplay_loaded.dll!");
        }

        // 6. Restore ECS State from serialization buffer
        if (hasActiveScene && std::filesystem::exists(tempFile, ec)) {
            ENG_CORE_INFO("GameplayHotReload: Restoring active scene state...");
            SceneSerializer serializer(scene);
            serializer.Deserialize(tempFile);
            
            // Delete temp file
            std::filesystem::remove(tempFile, ec);
        }

        // 7. Resume TaskScheduler Workers (handled automatically by resumeGuard)
    }

}
