#include <gtest/gtest.h>
#include "Engivix/EditorSupport/AutoSaveManager.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/SceneSerializer.h"
#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>
#include <nlohmann/json.hpp>

using namespace Engivix;

class AutoSaveRecoveryTests : public ::testing::Test {
protected:
    std::filesystem::path m_TestDir;

    void SetUp() override {
        m_TestDir = std::filesystem::temp_directory_path() / "Engivix_AutoSaveTests";
        std::error_code ec;
        std::filesystem::remove_all(m_TestDir, ec);
        std::filesystem::create_directories(m_TestDir, ec);
    }

    void TearDown() override {
        AutoSaveManager::Get().Shutdown();
        std::error_code ec;
        std::filesystem::remove_all(m_TestDir, ec);
    }
};

TEST_F(AutoSaveRecoveryTests, CleanShutdownDetection) {
    auto autosaveDir = m_TestDir / "Saved" / "Autosaves";
    std::filesystem::create_directories(autosaveDir);

    auto lockFile = autosaveDir / "session.lock";
    {
        nlohmann::json j;
        j["CleanShutdown"] = true;
        j["Timestamp"] = "18:42";
        j["ActiveLevel"] = "Content/Levels/Main.exlvl";
        std::ofstream out(lockFile);
        out << j.dump(4);
    }

    auto info = AutoSaveManager::InspectLockFile(lockFile.string());
    EXPECT_FALSE(info.HasRecovery);
}

TEST_F(AutoSaveRecoveryTests, UnexpectedShutdownDetection) {
    auto autosaveDir = m_TestDir / "Saved" / "Autosaves";
    std::filesystem::create_directories(autosaveDir);

    auto dummyAutosave = autosaveDir / "MainLevel_AutoSave_20261028_184200.exlvl";
    {
        std::ofstream out(dummyAutosave);
        out << "dummy level content";
    }

    auto lockFile = autosaveDir / "session.lock";
    {
        nlohmann::json j;
        j["CleanShutdown"] = false;
        j["Timestamp"] = "18:42";
        j["ActiveLevel"] = (m_TestDir / "Content" / "Levels" / "MainLevel.exlvl").string();
        j["LastAutosavePath"] = dummyAutosave.string();
        j["EmergencySavePath"] = "";
        j["Reason"] = "Unexpected Shutdown";
        std::ofstream out(lockFile);
        out << j.dump(4);
    }

    auto info = AutoSaveManager::InspectLockFile(lockFile.string());
    EXPECT_TRUE(info.HasRecovery);
    EXPECT_EQ(info.FormattedTime, "18:42");
    EXPECT_EQ(info.AutosaveFilePath, dummyAutosave.string());
    EXPECT_EQ(info.OriginalLevelPath, (m_TestDir / "Content" / "Levels" / "MainLevel.exlvl").string());
}

TEST_F(AutoSaveRecoveryTests, EmergencyCrashSaveDetection) {
    auto autosaveDir = m_TestDir / "Saved" / "Autosaves";
    std::filesystem::create_directories(autosaveDir);

    auto emergencyFile = autosaveDir / "Emergency_Crash_Save.exlvl";
    {
        std::ofstream out(emergencyFile);
        out << "emergency crash scene content";
    }

    auto lockFile = autosaveDir / "session.lock";
    {
        nlohmann::json j;
        j["CleanShutdown"] = false;
        j["Timestamp"] = "19:15";
        j["ActiveLevel"] = (m_TestDir / "Content" / "Levels" / "CrashLevel.exlvl").string();
        j["EmergencySavePath"] = emergencyFile.string();
        j["Reason"] = "Crash";
        std::ofstream out(lockFile);
        out << j.dump(4);
    }

    auto info = AutoSaveManager::InspectLockFile(lockFile.string());
    EXPECT_TRUE(info.HasRecovery);
    EXPECT_EQ(info.FormattedTime, "19:15");
    EXPECT_EQ(info.Reason, "Crash");
    EXPECT_EQ(info.AutosaveFilePath, emergencyFile.string());
}

TEST_F(AutoSaveRecoveryTests, MissingAutosaveFileGracefulHandling) {
    auto autosaveDir = m_TestDir / "Saved" / "Autosaves";
    std::filesystem::create_directories(autosaveDir);

    auto lockFile = autosaveDir / "session.lock";
    {
        nlohmann::json j;
        j["CleanShutdown"] = false;
        j["Timestamp"] = "18:42";
        j["LastAutosavePath"] = (autosaveDir / "non_existent_file.exlvl").string();
        std::ofstream out(lockFile);
        out << j.dump(4);
    }

    auto info = AutoSaveManager::InspectLockFile(lockFile.string());
    EXPECT_FALSE(info.HasRecovery);
}

TEST_F(AutoSaveRecoveryTests, RollingBackupsPruning) {
    auto autosaveDir = m_TestDir / "Saved" / "Autosaves";
    std::filesystem::create_directories(autosaveDir);

    // Create 7 autosave files with varying write times
    for (int i = 1; i <= 7; ++i) {
        auto p = autosaveDir / ("Arena_AutoSave_20261028_10000" + std::to_string(i) + ".exlvl");
        {
            std::ofstream out(p);
            out << "content " << i;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Before pruning: 7 files
    size_t countBefore = 0;
    for (const auto& entry : std::filesystem::directory_iterator(autosaveDir)) {
        if (entry.path().extension() == ".exlvl") countBefore++;
    }
    EXPECT_EQ(countBefore, 7);

    // Prune with max 5
    AutoSaveManager::PruneOldAutosavesInDirectory(autosaveDir.string(), "Arena", "AutoSave", 5);

    // After pruning: exactly 5 newest files remain
    size_t countAfter = 0;
    for (const auto& entry : std::filesystem::directory_iterator(autosaveDir)) {
        if (entry.path().extension() == ".exlvl") countAfter++;
    }
    EXPECT_EQ(countAfter, 5);
}

TEST_F(AutoSaveRecoveryTests, TriggerAutoSaveAndRestore) {
    SceneManager sceneManager;
    auto scene = std::make_shared<Scene>();
    auto ent = scene->CreateEntity("SafetyPlayer");
    ent.AddComponent<TagComponent>("SafetyPlayer");
    sceneManager.SetActiveScene(scene);
    std::string originalLevelPath = (m_TestDir / "Content" / "Levels" / "Level_Alpha.exlvl").string();
    sceneManager.SetActiveLevelPath(originalLevelPath);
    sceneManager.SetDirty(true);

    AutoSaveManager::Get().Initialize(m_TestDir.string(), originalLevelPath, &sceneManager);

    // Trigger an autosave
    bool saved = AutoSaveManager::Get().TriggerAutoSave(sceneManager, "AutoSave");
    EXPECT_TRUE(saved);

    // Verify session.lock was created and CleanShutdown is false
    auto lockPath = AutoSaveManager::Get().GetLockFilePath();
    EXPECT_TRUE(std::filesystem::exists(lockPath));

    auto recoveryInfo = AutoSaveManager::InspectLockFile(lockPath);
    EXPECT_TRUE(recoveryInfo.HasRecovery);
    EXPECT_EQ(recoveryInfo.OriginalLevelPath, originalLevelPath);
    EXPECT_TRUE(std::filesystem::exists(recoveryInfo.AutosaveFilePath));

    // Simulate unexpected termination & reopening:
    // Clear scene in memory, then reopen project
    auto emptyScene = std::make_shared<Scene>();
    sceneManager.SetActiveScene(emptyScene);
    sceneManager.SetActiveLevelPath("");
    sceneManager.SetDirty(false);

    AutoSaveManager::Get().Initialize(m_TestDir.string(), "", &sceneManager);
    EXPECT_TRUE(AutoSaveManager::Get().HasRecoverySession());

    // Restore
    bool restored = AutoSaveManager::Get().RestoreSession(sceneManager);
    EXPECT_TRUE(restored);
    EXPECT_TRUE(sceneManager.IsDirty());
    EXPECT_EQ(sceneManager.GetActiveLevelPath(), originalLevelPath);

    // Check restored entity
    auto restoredScene = sceneManager.GetActiveScene();
    ASSERT_NE(restoredScene, nullptr);
    bool foundEntity = false;
    for (auto entityID : restoredScene->GetRegistry().view<TagComponent>()) {
        Entity e = { entityID, restoredScene.get() };
        if (e.GetComponent<TagComponent>().Tag == "SafetyPlayer") {
            foundEntity = true;
            break;
        }
    }
    EXPECT_TRUE(foundEntity);

    // Test clean shutdown
    AutoSaveManager::Get().Shutdown();
    auto afterShutdownInfo = AutoSaveManager::InspectLockFile(lockPath);
    EXPECT_FALSE(afterShutdownInfo.HasRecovery);
}

TEST_F(AutoSaveRecoveryTests, DiscardRecoveryFlow) {
    auto autosaveDir = m_TestDir / "Saved" / "Autosaves";
    std::filesystem::create_directories(autosaveDir);

    auto dummyAutosave = autosaveDir / "Test_AutoSave_123.exlvl";
    {
        std::ofstream out(dummyAutosave);
        out << "test content";
    }

    auto lockFile = autosaveDir / "session.lock";
    {
        nlohmann::json j;
        j["CleanShutdown"] = false;
        j["Timestamp"] = "18:42";
        j["ActiveLevel"] = (m_TestDir / "Test.exlvl").string();
        j["LastAutosavePath"] = dummyAutosave.string();
        std::ofstream out(lockFile);
        out << j.dump(4);
    }

    SceneManager sceneManager;
    AutoSaveManager::Get().Initialize(m_TestDir.string(), (m_TestDir / "Test.exlvl").string(), &sceneManager);
    EXPECT_TRUE(AutoSaveManager::Get().HasRecoverySession());

    AutoSaveManager::Get().DiscardRecovery();
    EXPECT_FALSE(AutoSaveManager::Get().HasRecoverySession());
}
