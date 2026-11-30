#pragma once

#include "Engivix/Core.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include <memory>
#include <string>
#include <cstdint>

namespace Engivix {

    class EditorUI;

    class ENG_EDITOR_CORE_API KimodoMotionPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor);
        static void ShowInTab(EditorUI* editor);
        static void Refresh(EditorUI* editor);

        // Project animations directory routing
        static std::string GetActiveProjectAnimationsDir();

        // Background download progress reporting & atomic state
        static void ReportDownloadProgress(float pct, uint64_t downloadedBytes, uint64_t totalBytes);
        static bool IsDownloading();
        static float GetDownloadProgress();
        static std::string GetDownloadingFilename();
        static std::string GetDownloadStatusText();
        static void SetHuggingFaceToken(const std::string& token);
        static std::string GetHuggingFaceToken();
        static void Shutdown();
    };

}
