#pragma once

#include "Engivix/Core.h"
#include <Engivix.h>
#include "Editor/ProjectManager.h"
#include "Editor/EditorUI.h"
#include <filesystem>
#include <thread>
#include <atomic>
#include <mutex>
#include <memory>
#include <functional>

#include <Engivix/Core/FileWatcher.h>

namespace Engivix::UI {
    class SWidget;
    class SProgressBar;
    class SLabel;
}

namespace Engivix {

struct DirtyContentItem {
    std::string Name;
    std::string FilePath;
    std::string TypeName;
    std::string Icon;
    bool IsChecked = true;
    std::function<void()> SaveAction;
};

class ENG_EDITOR_CORE_API EditorApp : public Engivix::Application
{
public:
    EditorApp(CommandLineArgs args = CommandLineArgs());
    ~EditorApp() override;

    void ShowWelcomeScreen();
    void OpenProject(const std::string& path);
    void SaveScene();
    void SaveSceneAs(const std::string& path);
    void SaveAll();
    std::vector<DirtyContentItem> GetDirtyContentItems();
    bool HasDirtyContent();
    void PromptSaveDirtyContent(std::function<void()> onProceed);
    void KeepSelectedSimulationChanges();
    void StopPlayModeWithConfirmation();
    EditorUI* GetEditorUI_Ptr() const { return m_EditorUI.get(); }
    void LoadScene(const std::string& path) override;
    void NewScene(const NewSceneOptions& options = NewSceneOptions()) override;
    void SetViewportGridVisible(bool visible, bool persist = true);
    void DuplicateSelected();
    void CopySelected();
    void PasteSelected();
    void DeleteSelected();
    void CutSelected();
    void OnUpdate(float deltaTime) override;
    void OnWindowClose(const Engivix::WindowCloseEvent& e) override;
    void OnWindowDrop(const Engivix::WindowDropEvent& e) override;
    void OnKeyPressed(const Engivix::KeyPressedEvent& e) override;
    
    void BuildScripts();
    std::string GetStagedBuildPath() const;
    bool HasStagedBuild() const;
    void StageProjectWindows(std::function<void(bool success, const std::string& stagedPath)> onComplete = nullptr);
    void PackageProjectWindows(const std::string& destinationFolder = "", const std::string& buildConfig = "");
    void LaunchStagedBuild();

    Engivix::ProjectManager& GetProjectManager() { return *m_ProjectManager; }
    EditorUI& GetEditorUI() { return *m_EditorUI; }
    bool IsEditor() const override { return true; }

    // RHI Backend Management
    void SwitchRHIBackend(NVRHIBackend backend);

    // Auto-save settings
    void SetAutoSaveEnabled(bool e);
    void SetAutoSaveInterval(float sec);
    bool IsAutoSaveEnabled() const { return m_AutoSaveEnabled; }
    float GetAutoSaveInterval() const { return m_AutoSaveIntervalSec; }

private:
    void CleanupProjectSession();
    void UpdateWindowTitle();
    void OnCommandHistoryChanged(const Engivix::CommandHistoryChangedEvent& e);
    void StartStagingWorker(const std::string& finalDeliveryFolder, bool isPackaging, const std::string& buildConfig, std::function<void(bool success, const std::string& stagedPath)> onComplete);

    std::string m_EntityClipboard;
    std::unique_ptr<Engivix::ProjectManager> m_ProjectManager;
    std::unique_ptr<EditorUI> m_EditorUI;
    std::unique_ptr<FileWatcher> m_ShaderWatcher;
    std::vector<std::unique_ptr<FileWatcher>> m_ShaderWatchers;

    bool m_AutoSaveEnabled = true;
    float m_AutoSaveIntervalSec = 300.0f; // 5 minutes

    // Asynchronous Background Packaging / Staging State
    struct PackagingTaskState {
        std::atomic<bool> IsActive{false};
        std::atomic<bool> CancelRequested{false};
        std::atomic<float> Progress{0.0f};
        std::mutex Mutex;
        std::string StageName;
        std::string DetailText;
        std::string OutputFolder;
        std::string FinalDeliveryFolder;
        std::string ErrorMessage;
        std::atomic<bool> Finished{false};
        std::atomic<bool> Succeeded{false};
        std::atomic<bool> WasCancelled{false};
        bool IsPackaging = false;
        std::function<void(bool success, const std::string& path)> OnComplete;
    };

    std::shared_ptr<PackagingTaskState> m_PackagingTask;
    std::unique_ptr<std::thread> m_PackagingThread;

    Ref<Engivix::UI::SWidget> m_PackagingPopup;
    Ref<Engivix::UI::SProgressBar> m_PackagingProgressBar;
    Ref<Engivix::UI::SLabel> m_PackagingStageLabel;
    Ref<Engivix::UI::SLabel> m_PackagingDetailLabel;
};


}
