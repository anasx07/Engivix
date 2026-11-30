#pragma once

#include "Engivix/Core.h"
#include <memory>
#include <string>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix {
    class EditorUI;
    class ENG_EDITOR_CORE_API DetailsPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor);
        static void Refresh(EditorUI* editor);
        static void RefreshInternal(EditorUI* editor);
        static const std::string& GetFilter();
        static void SetFilter(const std::string& filter);

        // Simple vs Expert Mode
        static bool IsExpertMode(const std::string& componentName = "");
        static void SetExpertMode(const std::string& componentName, bool expert);
        static void ToggleExpertMode(const std::string& componentName = "");

        // GPU Profiler & Viewport Metrics Dashboard
        static Ref<Engivix::UI::SWidget> BuildGPUProfilerDetailsView(EditorUI* editor);
    };
}
