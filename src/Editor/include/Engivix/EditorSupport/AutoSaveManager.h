#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <functional>
#include <memory>

namespace Engivix {

    class Scene;
    class SceneManager;

    struct RecoverySessionInfo {
        bool HasRecovery = false;
        std::string OriginalLevelPath;
        std::string AutosaveFilePath;
        std::string FormattedTime;     // e.g. "18:42"
        std::string FullDateTime;      // e.g. "2026-10-28 18:42:00"
        std::string Reason;            // e.g. "Unexpected Shutdown", "Crash", "AutoSave"
    };

    class ENG_EDITOR_SUPPORT_API AutoSaveManager {
    public:
        static AutoSaveManager& Get();

        void Initialize(const std::string& projectDir, const std::string& activeLevelPath, SceneManager* sceneManager = nullptr);
        void Shutdown();

        // Update loop (called every frame from editor)
        void Update(float deltaTime, SceneManager& sceneManager);

        // Manually trigger an autosave
        bool TriggerAutoSave(SceneManager& sceneManager, const std::string& tag = "AutoSave");

        // Optional emergency save for normal execution contexts only. Fatal
        // exception/signal handlers must not call this method.
        void PerformEmergencyCrashSave();

        // Recovery queries and actions
        bool HasRecoverySession() const { return m_RecoveryInfo.HasRecovery; }
        const RecoverySessionInfo& GetRecoveryInfo() const { return m_RecoveryInfo; }

        bool RestoreSession(SceneManager& sceneManager);
        void DiscardRecovery();

        // Configuration
        void SetEnabled(bool enabled) { m_Enabled = enabled; }
        bool IsEnabled() const { return m_Enabled; }

        void SetIntervalSeconds(float seconds) { m_IntervalSeconds = seconds; }
        float GetIntervalSeconds() const { return m_IntervalSeconds; }

        void SetMaxBackupsPerLevel(uint32_t count) { m_MaxBackupsPerLevel = count; }
        uint32_t GetMaxBackupsPerLevel() const { return m_MaxBackupsPerLevel; }

        void NotifyLevelChanged(const std::string& newLevelPath);
        void NotifySaved() { m_SecondsSinceLastSave = 0.0f; }
        float GetSecondsSinceLastSave() const { return m_SecondsSinceLastSave; }
        std::string GetFormattedTimeSinceLastSave() const;

        // Path helpers
        std::string GetAutosavesDirectory() const { return m_AutosaveDir; }
        std::string GetLockFilePath() const { return m_LockFilePath; }

        // Inspect existing lock file (useful for tests and offline recovery)
        static RecoverySessionInfo InspectLockFile(const std::string& lockFilePath);

        // Rolling pruning helper (public for testing)
        static void PruneOldAutosavesInDirectory(const std::string& directory, const std::string& levelName, const std::string& tag, uint32_t maxBackups);

    private:
        AutoSaveManager() = default;
        ~AutoSaveManager();

        void CheckForRecoverySession();
        void WriteSessionLock(const std::string& activeLevel, const std::string& lastAutosave,
                              const std::string& emergencySave, const std::string& timestamp,
                              const std::string& fullDateTime, bool cleanShutdown,
                              const std::string& reason);

        static std::string GetCurrentTimestampForFilename();
        static std::string GetCurrentFormattedTime();
        static std::string GetCurrentFullDateTime();

    private:
        std::string m_ProjectDir;
        std::string m_AutosaveDir;
        std::string m_LockFilePath;
        std::string m_CurrentActiveLevel;
        std::string m_LastAutosavePath;
        std::string m_EmergencySavePath;

        SceneManager* m_RegisteredSceneManager = nullptr;

        bool m_Enabled = true;
        float m_IntervalSeconds = 300.0f; // 5 minutes default
        float m_Timer = 0.0f;
        float m_SecondsSinceLastSave = 0.0f;
        uint32_t m_MaxBackupsPerLevel = 5;

        RecoverySessionInfo m_RecoveryInfo;
    };

}
