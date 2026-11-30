#pragma once

#include "Engivix/Core.h"
#include <memory>
#include <string>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"

namespace Engivix::UI {
    class SMenu;
    class SBorder;
    class STextBlock;
}

namespace Engivix {
    class EditorUI;

    class ENG_EDITOR_CORE_API ViewportPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor, const std::string& activeLevelPath);

        static Ref<Engivix::UI::SButton> s_PlayButton;
        static Ref<Engivix::UI::SButton> s_ChevronButton;
        static Ref<Engivix::UI::SButton> s_StopButton;
        static Ref<Engivix::UI::SImage> s_MiniPreviewImage;
        static Ref<Engivix::UI::SBorder> s_MiniPreviewBorder;
        static Ref<Engivix::UI::STextBlock> s_MiniPreviewTitle;
        static Ref<Engivix::UI::STextBlock> s_MiniPreviewBadgeText;
        static Ref<Engivix::UI::SBorder> s_PlayModeBorder;
        static Ref<Engivix::UI::SBorder> s_PlayModeBadge;
        static Ref<Engivix::UI::SButton> s_KeepEntityButton;

        // Viewport GPU Stats Overlay
        static bool s_ShowGPUStatsOverlay;
        static Ref<Engivix::UI::SWidget> s_GPUStatsOverlay;
        static Ref<Engivix::UI::SWidget> BuildGPUStatsOverlay(EditorUI* editor);

        static void UpdateVisibility();
        static void UpdateCameraPreview(bool show, void* textureHandle, const std::string& cameraName, const std::string& aspectLabel);
    };
}
