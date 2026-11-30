#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>
#include <glm/glm.hpp>

namespace Engivix::UI {
    class SWidget;
    class SDockTab;
    class STextBlock;
    class SSlider;
    class SVerticalBox;
    class SHorizontalBox;
    class SButton;
    class SBorder;
    class SScrollBox;
}

namespace Engivix {
    class EditorUI;
    class IViewportClient;

    struct AnimNotifyUIItem {
        std::string Name;
        float TimeStamp = 0.0f; // in seconds
        std::string Payload = "";
    };

    class ENG_EDITOR_CORE_API AnimSequenceEditorPanel {
    public:
        struct State {
            std::string CurrentFilePath;
            std::string AnimName = "NewSequence";
            float Duration = 3.0f;          // in seconds
            float TicksPerSecond = 30.0f;
            float CurrentTime = 0.0f;
            int TotalFrames = 90;
            int CurrentFrame = 0;
            bool IsPlaying = false;
            bool IsLooping = true;
            float PlaybackSpeed = 1.0f;
            bool ShowBones = true;
            bool ShowGrid = true;
            int ViewMode = 0;              // 0: Lit, 1: Unlit, 2: Wireframe
            bool RootMotion = false;
            std::string SelectedBone = "Hips";
            std::vector<std::string> BoneNames;
            std::vector<AnimNotifyUIItem> Notifies;

            WeakRef<Engivix::UI::SDockTab> DockTab;
            EditorUI* Editor = nullptr;
            bool IsDirty = false;

            // UI Element References
            Ref<Engivix::UI::STextBlock> TimeIndicatorText;
            Ref<Engivix::UI::STextBlock> FrameIndicatorText;
            Ref<Engivix::UI::SSlider> ScrubberSlider;
            Ref<Engivix::UI::SButton> PlayPauseBtn;
            Ref<Engivix::UI::SVerticalBox> SkeletonTreeBox;
            Ref<Engivix::UI::SVerticalBox> NotifiesBox;
            Ref<Engivix::UI::SVerticalBox> DetailsBox;
            Ref<Engivix::UI::SWidget> ViewportWidget;

            std::shared_ptr<IViewportClient> ViewportClient;

            void MarkDirty();
            void SetTime(float t);
            void StepFrame(int deltaFrames);
            void TogglePlay();
            void AddNotify(const std::string& name, float time, const std::string& payload = "");
            void RemoveNotify(size_t index);
        };

        static Ref<Engivix::UI::SWidget> Build(std::shared_ptr<State> state, EditorUI* editor);
        static void ShowInTab(std::shared_ptr<State> state, EditorUI* editor);
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
        static void SaveAsset(std::shared_ptr<State> state);
        static void CloseAsset(const std::string& filePath);
        static void ClearActiveEditors();

        static std::unordered_map<std::string, std::shared_ptr<State>> s_ActiveEditors;
    };

} // namespace Engivix
