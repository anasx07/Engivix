#pragma once

#include "Engivix/Core.h"

#include "Editor/EditorUI.h"
#include "Engivix/Core/PerformanceDiagnosticsManager.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include <string>
#include <memory>
#include <vector>

namespace Engivix {

    enum class SceneDoctorTab {
        Doctor,      // Scene Doctor (Fix My FPS & Issues list)
        GPUProfiler, // Real GPU Hardware Timers & Chrome Tracing export
        VRAM         // VRAM Breakdown (Textures, Meshes, Render Targets)
    };

    class ENG_EDITOR_CORE_API SceneDoctorPanel {
    public:
        struct State {
            EditorUI* Editor = nullptr;
            SceneDoctorTab ActiveTab = SceneDoctorTab::Doctor;
            std::string StatusMessage = "";
            bool StatusIsError = false;
            Ref<Engivix::UI::SBorder> MainContainer;
        };

        static Ref<Engivix::UI::SWidget> Build(std::shared_ptr<State> state, EditorUI* editor);
        static void ShowInTab(EditorUI* editor);
        static void Refresh(std::shared_ptr<State> state);
    };

}
