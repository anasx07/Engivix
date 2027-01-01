#include "Engivix/EditorSupport/AutoSaveManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Scene/SceneEvents.h"
#include "Engivix/Application.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <ctime>

namespace Engivix {

    AutoSaveManager& AutoSaveManager::Get() {
        static AutoSaveManager s_Instance;
        return s_Instance;
    }

    AutoSaveManager::~AutoSaveManager() {
        Shutdown();
    }

    void AutoSaveManager::Initialize(const std::string& projectDir, const std::string& activeLevelPath, SceneManager* sceneManager) {
        m_ProjectDir = projectDir;
        m_AutosaveDir = (std::filesystem::path(projectDir) / "Saved" / "Autosaves").string();
        m_LockFilePath = (std::filesystem::path(m_AutosaveDir) / "session.lock").string();
        m_CurrentActiveLevel = activeLevelPath;
        m_RegisteredSceneManager = sceneManager;
        m_Timer = 0.0f;
        m_SecondsSinceLastSave = 0.0f;
        m_LastAutosavePath.clear();
        m_EmergencySavePath.clear();
        m_RecoveryInfo = RecoverySessionInfo{};

        std::error_code ec;
        std::filesystem::create_directories(m_AutosaveDir, ec);

        // Check if an unexpected shutdown occurred in a previous run
        CheckForRecoverySession();

        // Write active session lock (CleanShutdown: false)
        WriteSessionLock(m_CurrentActiveLevel, m_LastAutosavePath, m_EmergencySavePath,
                         GetCurrentFormattedTime(), GetCurrentFullDateTime(), false, "SessionActive");

        ENG_CORE_INFO("AutoSaveManager: Initialized for project '{}'. Autosave dir: '{}'", m_ProjectDir, m_AutosaveDir);
    }

    void AutoSaveManager::Shutdown() {
        if (!m_LockFilePath.empty() && !m_ProjectDir.empty()) {
            std::error_code ec;
            if (std::filesystem::exists(std::filesystem::path(m_LockFilePath).parent_path(), ec)) {
                // Industry-standard cleanup on clean shutdown: prune autosaves superseded by the saved level
                if (!m_AutosaveDir.empty() && std::filesystem::exists(m_AutosaveDir, ec)) {
                    const bool hasActiveLevel = !m_CurrentActiveLevel.empty() && std::filesystem::is_regular_file(m_CurrentActiveLevel, ec);
                    const auto levelWriteTime = hasActiveLevel
                        ? std::filesystem::last_write_time(m_CurrentActiveLevel, ec)
                        : std::filesystem::file_time_type::min();
                    const std::string levelName = hasActiveLevel
                        ? std::filesystem::path(m_CurrentActiveLevel).stem().string()
                        : "";

                    size_t pruned = 0;
                    for (const auto& entry : std::filesystem::directory_iterator(m_AutosaveDir, ec)) {
                        if (!entry.is_regular_file(ec) || entry.path().extension() != ".exlvl") continue;
                        const std::string fname = entry.path().filename().string();
                        if (fname == "Emergency_Crash_Save.exlvl") {
                            std::filesystem::remove(entry.path(), ec);
                            pruned++;
                            continue;
                        }
                        if (hasActiveLevel && fname.rfind(levelName + "_AutoSave_", 0) == 0) {
                            auto asTime = entry.last_write_time(ec);
                            if (asTime <= levelWriteTime) {
                                std::filesystem::remove(entry.path(), ec);
                                pruned++;
                            }
                        }
                    }
                    if (!levelName.empty()) {
                        PruneOldAutosavesInDirectory(m_AutosaveDir, levelName, "AutoSave", std::min(m_MaxBackupsPerLevel, 2u));
                    }
                    if (pruned > 0) {
                        ENG_CORE_INFO("AutoSaveManager: Clean shutdown pruned {} superseded autosave file(s).", pruned);
                    }
                }

                WriteSessionLock(m_CurrentActiveLevel, "", "",
                                 GetCurrentFormattedTime(), GetCurrentFullDateTime(), true, "CleanShutdown");
            }
        }

        m_ProjectDir.clear();
        m_AutosaveDir.clear();
        m_LockFilePath.clear();
        m_RegisteredSceneManager = nullptr;
    }

    void AutoSaveManager::Update(float deltaTime, SceneManager& sceneManager) {
        if (!m_Enabled || m_ProjectDir.empty() || m_AutosaveDir.empty()) {
            return;
        }

        m_SecondsSinceLastSave += deltaTime;

        // Only auto-save if scene has unsaved modifications
        if (sceneManager.IsDirty()) {
            m_Timer += deltaTime;
            if (m_Timer >= m_IntervalSeconds) {
                m_Timer = 0.0f;
        m_SecondsSinceLastSave = 0.0f;
                TriggerAutoSave(sceneManager, "AutoSave");
            }
        } else {
            // Keep timer capped so when edits begin, full interval waits
            if (m_Timer > m_IntervalSeconds) {
                m_Timer = m_IntervalSeconds;
            }
        }
    }

    bool AutoSaveManager::TriggerAutoSave(SceneManager& sceneManager, const std::string& tag) {
        std::shared_ptr<Scene> scene = sceneManager.GetActiveScene();
        if (!scene) return false;

        std::string activePath = sceneManager.GetActiveLevelPath();
        if (activePath.empty()) {
            activePath = m_CurrentActiveLevel;
        } else {
            m_CurrentActiveLevel = activePath;
        }

        std::string levelName = "Untitled";
        if (!activePath.empty()) {
            levelName = std::filesystem::path(activePath).stem().string();
            if (levelName.empty()) levelName = "Untitled";
        }

        std::string timeStr = GetCurrentTimestampForFilename();
        std::string displayTime = GetCurrentFormattedTime();
        std::string fullTime = GetCurrentFullDateTime();

        std::error_code ec;
        std::filesystem::create_directories(m_AutosaveDir, ec);

        std::filesystem::path autosavePath = std::filesystem::path(m_AutosaveDir) / (levelName + "_" + tag + "_" + timeStr + ".exlvl");

        try {
            SceneSerializer serializer(scene);
            serializer.Serialize(autosavePath.string());

            if (std::filesystem::exists(autosavePath, ec)) {
                m_LastAutosavePath = autosavePath.string();
                m_SecondsSinceLastSave = 0.0f;

                PruneOldAutosavesInDirectory(m_AutosaveDir, levelName, tag, m_MaxBackupsPerLevel);

                WriteSessionLock(activePath, m_LastAutosavePath, m_EmergencySavePath,
                                 displayTime, fullTime, false, tag);

                ENG_CORE_INFO("AutoSave: Scene saved to '{}'", autosavePath.string());
                Engivix::UI::UILogger::info("Auto-saved scene to Saved/Autosaves/{}", autosavePath.filename().string());
                return true;
            }
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("AutoSaveManager: Exception during auto-save: {}", e.what());
        } catch (...) {
            ENG_CORE_ERROR("AutoSaveManager: Unknown error during auto-save.");
        }

        return false;
    }

    void AutoSaveManager::PerformEmergencyCrashSave() {
        if (m_ProjectDir.empty() || m_AutosaveDir.empty() || !m_RegisteredSceneManager) {
            return;
        }

        std::string displayTime = GetCurrentFormattedTime();
        std::string fullTime = GetCurrentFullDateTime();

        // 1. Write the crash session lock immediately before risking heap allocation or serialization
        WriteSessionLock(m_CurrentActiveLevel, m_LastAutosavePath, m_EmergencySavePath,
                         displayTime, fullTime, false, "Crash");

        try {
            auto scene = m_RegisteredSceneManager->GetActiveScene();
            if (!scene) return;

            std::error_code ec;
            std::filesystem::create_directories(m_AutosaveDir, ec);

            std::filesystem::path emergencyFile = std::filesystem::path(m_AutosaveDir) / "Emergency_Crash_Save.exlvl";

            SceneSerializer serializer(scene);
            serializer.Serialize(emergencyFile.string());

            if (std::filesystem::exists(emergencyFile, ec)) {
                m_EmergencySavePath = emergencyFile.string();
                WriteSessionLock(m_CurrentActiveLevel, m_LastAutosavePath, m_EmergencySavePath,
                                 displayTime, fullTime, false, "Crash");
            }
        } catch (...) {
            // Secondary exception caught to allow crash reporter to finish
        }
    }

    void AutoSaveManager::CheckForRecoverySession() {
        m_RecoveryInfo = InspectLockFile(m_LockFilePath);
        if (m_RecoveryInfo.HasRecovery) {
            ENG_CORE_WARN("AutoSaveManager: Detected unexpected shutdown! Recovery available from [{}] at '{}'",
                          m_RecoveryInfo.FormattedTime, m_RecoveryInfo.AutosaveFilePath);
        }
    }

    RecoverySessionInfo AutoSaveManager::InspectLockFile(const std::string& lockFilePath) {
        RecoverySessionInfo info;
        info.HasRecovery = false;

        std::error_code ec;
        if (!std::filesystem::exists(lockFilePath, ec)) {
            return info;
        }

        try {
            std::ifstream in(lockFilePath);
            if (!in.is_open()) return info;

            nlohmann::json j;
            in >> j;
            in.close();

            bool cleanShutdown = j.value("CleanShutdown", true);
            if (cleanShutdown) {
                return info;
            }

            std::string activeLevel = j.value("ActiveLevel", "");
            std::string emergencyPath = j.value("EmergencySavePath", "");
            std::string lastAutosave = j.value("LastAutosavePath", "");
            std::string timestamp = j.value("Timestamp", "");
            std::string fullTime = j.value("FullDateTime", "");
            std::string reason = j.value("Reason", "Unexpected Shutdown");

            std::string candidatePath;
            if (!emergencyPath.empty() && std::filesystem::exists(emergencyPath, ec)) {
                candidatePath = emergencyPath;
                reason = "Crash";
            } else if (!lastAutosave.empty() && std::filesystem::exists(lastAutosave, ec)) {
                candidatePath = lastAutosave;
            } else {
                std::filesystem::path dir = std::filesystem::path(lockFilePath).parent_path();
                if (std::filesystem::exists(dir, ec)) {
                    std::filesystem::file_time_type newestTime{};
                    std::filesystem::path newestFile;
                    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                        if (entry.is_regular_file() && entry.path().extension() == ".exlvl") {
                            auto wt = entry.last_write_time();
                            if (newestFile.empty() || wt > newestTime) {
                                newestTime = wt;
                                newestFile = entry.path();
                            }
                        }
                    }
                    if (!newestFile.empty()) {
                        candidatePath = newestFile.string();
                    }
                }
            }

            if (!candidatePath.empty() && std::filesystem::exists(candidatePath, ec)) {
                info.HasRecovery = true;
                info.OriginalLevelPath = activeLevel;
                info.AutosaveFilePath = candidatePath;
                info.FormattedTime = timestamp.empty() ? GetCurrentFormattedTime() : timestamp;
                info.FullDateTime = fullTime.empty() ? GetCurrentFullDateTime() : fullTime;
                info.Reason = reason;
            }
        } catch (const std::exception& e) {
            ENG_CORE_WARN("AutoSaveManager: Error inspecting lock file: {}", e.what());
        }

        return info;
    }

    bool AutoSaveManager::RestoreSession(SceneManager& sceneManager) {
        if (!m_RecoveryInfo.HasRecovery || m_RecoveryInfo.AutosaveFilePath.empty()) {
            return false;
        }

        std::error_code ec;
        if (!std::filesystem::exists(m_RecoveryInfo.AutosaveFilePath, ec)) {
            ENG_CORE_ERROR("AutoSaveManager: Recovery file does not exist: {}", m_RecoveryInfo.AutosaveFilePath);
            return false;
        }

        std::string targetOriginalPath = m_RecoveryInfo.OriginalLevelPath;
        std::string autosaveFile = m_RecoveryInfo.AutosaveFilePath;
        std::string timeLabel = m_RecoveryInfo.FormattedTime;

        bool loaded = sceneManager.LoadScene(autosaveFile);
        if (loaded) {
            if (!targetOriginalPath.empty()) {
                sceneManager.SetActiveLevelPath(targetOriginalPath);
                m_CurrentActiveLevel = targetOriginalPath;
            }
            sceneManager.SetDirty(true);

            if (Application::HasInstance()) {
                auto scene = sceneManager.GetActiveScene();
                auto fb = Application::Get().GetMainFramebuffer();
                if (fb && scene) {
                    scene->OnViewportResize(fb->GetSpecification().Width, fb->GetSpecification().Height);
                }
                Application::Get().GetEventBus().Enqueue(SceneLoadedEvent{ scene, targetOriginalPath });
            }

            m_RecoveryInfo.HasRecovery = false;
            WriteSessionLock(targetOriginalPath, autosaveFile, "",
                             GetCurrentFormattedTime(), GetCurrentFullDateTime(), false, "Restored");

            ENG_CORE_INFO("AutoSaveManager: Successfully restored scene from [{}]", timeLabel);
            return true;
        }

        ENG_CORE_ERROR("AutoSaveManager: Failed to deserialize recovery file: {}", autosaveFile);
        return false;
    }

    void AutoSaveManager::DiscardRecovery() {
        m_RecoveryInfo.HasRecovery = false;
        WriteSessionLock(m_CurrentActiveLevel, m_LastAutosavePath, "",
                         GetCurrentFormattedTime(), GetCurrentFullDateTime(), false, "RecoveryDiscarded");
        ENG_CORE_INFO("AutoSaveManager: Recovery session discarded.");
    }

    void AutoSaveManager::NotifyLevelChanged(const std::string& newLevelPath) {
        m_CurrentActiveLevel = newLevelPath;
        m_SecondsSinceLastSave = 0.0f;
        if (!m_LockFilePath.empty()) {
            WriteSessionLock(m_CurrentActiveLevel, m_LastAutosavePath, m_EmergencySavePath,
                             GetCurrentFormattedTime(), GetCurrentFullDateTime(), false, "LevelChanged");
        }
    }

    std::string AutoSaveManager::GetFormattedTimeSinceLastSave() const {
        if (m_SecondsSinceLastSave < 60.0f) {
            return "Saved just now";
        }
        int minutes = static_cast<int>(m_SecondsSinceLastSave / 60.0f);
        if (minutes < 60) {
            return "Saved " + std::to_string(minutes) + "m ago";
        }
        int hours = minutes / 60;
        return "Saved " + std::to_string(hours) + "h ago";
    }

    void AutoSaveManager::WriteSessionLock(const std::string& activeLevel, const std::string& lastAutosave,
                                           const std::string& emergencySave, const std::string& timestamp,
                                           const std::string& fullDateTime, bool cleanShutdown,
                                           const std::string& reason) {
        if (m_AutosaveDir.empty() || m_LockFilePath.empty()) return;

        try {
            std::error_code ec;
            std::filesystem::create_directories(m_AutosaveDir, ec);

            nlohmann::json j;
            j["CleanShutdown"] = cleanShutdown;
            j["Project"] = m_ProjectDir;
            j["ActiveLevel"] = activeLevel;
            j["LastAutosavePath"] = lastAutosave;
            j["EmergencySavePath"] = emergencySave;
            j["Timestamp"] = timestamp;
            j["FullDateTime"] = fullDateTime;
            j["Reason"] = reason;

            std::ofstream out(m_LockFilePath, std::ios::trunc);
            if (out.is_open()) {
                out << j.dump(4);
                out.flush();
            }
        } catch (const std::exception& e) {
            ENG_CORE_WARN("AutoSaveManager: Failed to write session lock: {}", e.what());
        }
    }

    void AutoSaveManager::PruneOldAutosavesInDirectory(const std::string& directory, const std::string& levelName, const std::string& tag, uint32_t maxBackups) {
        std::error_code ec;
        if (!std::filesystem::exists(directory, ec)) return;

        std::string prefix = levelName + "_" + tag + "_";
        struct FileEntry {
            std::filesystem::path Path;
            std::filesystem::file_time_type Time;
        };
        std::vector<FileEntry> matchingFiles;

        try {
            for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
                if (entry.is_regular_file(ec) && entry.path().extension() == ".exlvl") {
                    std::string fname = entry.path().filename().string();
                    if (fname.rfind(prefix, 0) == 0) {
                        matchingFiles.push_back({ entry.path(), entry.last_write_time(ec) });
                    }
                }
            }

            // Sort newest first
            std::sort(matchingFiles.begin(), matchingFiles.end(), [](const FileEntry& a, const FileEntry& b) {
                return a.Time > b.Time;
            });

            // Delete oldest beyond maxBackups
            if (matchingFiles.size() > maxBackups) {
                for (size_t i = maxBackups; i < matchingFiles.size(); ++i) {
                    std::filesystem::remove(matchingFiles[i].Path, ec);
                    ENG_CORE_INFO("AutoSave: Pruned old autosave '{}'", matchingFiles[i].Path.filename().string());
                }
            }
        } catch (...) {}
    }

    std::string AutoSaveManager::GetCurrentTimestampForFilename() {
        auto now = std::chrono::system_clock::now();
        std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
#if defined(_WIN32)
        localtime_s(&tm, &tt);
#else
        localtime_r(&tt, &tm);
#endif
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%04d%02d%02d_%02d%02d%02d",
            tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
            tm.tm_hour, tm.tm_min, tm.tm_sec);
        return std::string(buf);
    }

    std::string AutoSaveManager::GetCurrentFormattedTime() {
        auto now = std::chrono::system_clock::now();
        std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
#if defined(_WIN32)
        localtime_s(&tm, &tt);
#else
        localtime_r(&tt, &tm);
#endif
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
        return std::string(buf);
    }

    std::string AutoSaveManager::GetCurrentFullDateTime() {
        auto now = std::chrono::system_clock::now();
        std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
#if defined(_WIN32)
        localtime_s(&tm, &tt);
#else
        localtime_r(&tt, &tm);
#endif
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
            tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
            tm.tm_hour, tm.tm_min, tm.tm_sec);
        return std::string(buf);
    }

}
