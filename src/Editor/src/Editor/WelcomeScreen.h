#pragma once
#include <memory>
#include <string>
#include <functional>
#include <vector>
#include "Engivix/Core.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix {

    class ENG_EDITOR_CORE_API WelcomeScreen {
    public:
        /// Build the Welcome Screen widget tree
        /// @param onProjectOpened Callback when user selects/opens a project folder
        /// @param onProjectCreated Callback when user creates a new project
        /// @param recentProjects List of recent project paths
        /// @param defaultProjectPath Default path for new projects
        static Ref<Engivix::UI::SWidget> Build(
            std::function<void(const std::string& projectPath)> onProjectOpened,
            std::function<void(const std::string& parentFolder, const std::string& name, const std::string& language, const std::string& mode, const std::string& templateName)> onProjectCreated,
            const std::vector<std::string>& recentProjects = {},
            const std::string& defaultProjectPath = ""
        );

        static Ref<Engivix::UI::SWidget> BuildResume(
            const std::string& projectName,
            std::function<void()> onContinue,
            std::function<void()> onOpenWelcome
        );
    };

}
