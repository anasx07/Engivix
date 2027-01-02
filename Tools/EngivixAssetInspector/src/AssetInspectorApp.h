#pragma once

#include "AssetDocument.h"
#include <Engivix.h>
#include <Engivix/Core/Ref.h>
#include <string>
#include <vector>

namespace Engivix::UI {
    class SWidget;
    class SBox;
    class SBorder;
    class SVerticalBox;
    class SHorizontalBox;
    class STreeView;
    struct FTreeNode;
    class SSearchBox;
    class SEditableText;
    class SCodeEditor;
    class SStatusBar;
    class SToastHost;
    class SBadge;
    class SLabel;
    class SButton;
    class SPropertyGrid;
    class SScrollBox;
    class SColorPicker;
    class SColorBlock;
}

namespace Engivix::Tools {

    class AssetInspectorApp : public Engivix::Application {
    public:
        explicit AssetInspectorApp(const std::string& initialPath, int maxFrames = 0, Engivix::CommandLineArgs args = {});
        ~AssetInspectorApp() override;

        void OnUpdate(float deltaTime) override;
        void OnWindowClose(const Engivix::WindowCloseEvent& e) override;
        void OnWindowDrop(const Engivix::WindowDropEvent& e) override;
        void OnKeyPressed(const Engivix::KeyPressedEvent& e) override;

    private:
        enum class FilterKind { All, Material, Animation, AudioCue };

        // UI construction
        void BuildUI();
        void RebuildAssetTree();
        void RebuildInspectorPane();
        void BuildMaterialInspector(Engivix::Ref<Engivix::UI::SPropertyGrid> grid);
        void BuildAnimationInspector(Engivix::Ref<Engivix::UI::SPropertyGrid> grid);
        void BuildAudioCueInspector(Engivix::Ref<Engivix::UI::SPropertyGrid> grid);
        void RefreshJsonPreview();
        void RefreshHeaderAndStatus();
        void ShowToast(const std::string& message, int toastType = 0);

        // Asset actions
        void OpenPath(const std::string& path);
        void SelectAssetFile(const std::string& filePath);
        void SaveCurrentAsset();
        void ReloadCurrentAsset();
        void CreateNewAudioCueInRoot();
        void PlayCurrentAudioCue(int variantIndex = -1);
        void StopAudioCuePreview();
        void MarkDirty(bool refreshJson = true);

        // Directory scanner -> STreeView
        Engivix::Ref<Engivix::UI::FTreeNode> ScanDirectoryRecursive(const std::filesystem::path& dir, size_t& outAssetCount);

        // State
        std::string m_RootFolder;
        AssetDocument m_Doc;
        FilterKind m_FilterKind = FilterKind::All;
        std::string m_SearchQuery;
        bool m_HotReloadEnabled = true;
        bool m_ShowExpertSettings = false;
        float m_HotReloadTimer = 0.0f;
        size_t m_ScannedAssetCount = 0;

        std::shared_ptr<Engivix::Scene> m_AudioPreviewScene;
        uint32_t m_LastCueVoiceHandle = 0;

        int m_MaxFrames = 0;
        int m_FrameCount = 0;

        // Core UI widgets
        Engivix::Ref<Engivix::UI::SEditableText> m_RootPathInput;
        Engivix::Ref<Engivix::UI::SSearchBox> m_TreeSearchBox;
        Engivix::Ref<Engivix::UI::STreeView> m_AssetTree;
        Engivix::Ref<Engivix::UI::SLabel> m_AssetTitleLabel;
        Engivix::Ref<Engivix::UI::SBadge> m_AssetTypeBadge;
        Engivix::Ref<Engivix::UI::SBadge> m_DirtyBadge;
        Engivix::Ref<Engivix::UI::SButton> m_FilterBtnAll;
        Engivix::Ref<Engivix::UI::SButton> m_FilterBtnMat;
        Engivix::Ref<Engivix::UI::SButton> m_FilterBtnAnim;
        Engivix::Ref<Engivix::UI::SButton> m_FilterBtnCue;

        Engivix::Ref<Engivix::UI::SScrollBox> m_InspectorScroll;
        Engivix::Ref<Engivix::UI::SVerticalBox> m_InspectorHost;
        Engivix::Ref<Engivix::UI::SCodeEditor> m_JsonEditor;
        Engivix::Ref<Engivix::UI::SLabel> m_JsonStatusLabel;
        Engivix::Ref<Engivix::UI::SStatusBar> m_StatusBar;
        Engivix::Ref<Engivix::UI::SToastHost> m_ToastContainer;
    };

} // namespace Engivix::Tools
