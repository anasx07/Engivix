#pragma once
#include "Engivix/Core.h"
#include "ProjectConfig.h"
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace Engivix {

    struct ActiveProjectSettings {
        std::string Name;
        std::string StartupLevel;
        std::string CompanyName;
        std::string Version = "1.0.0";
        std::string Language = "Lua";
        std::string Mode = "3D";
        std::string RHIBackend = "Direct3D 12";
        std::vector<std::string> TargetedRHIs = { "Direct3D 12", "Direct3D 11", "Vulkan" };
        std::string BuildConfiguration = "Development";
        bool EnablePhysics3D = true;
        bool EnablePhysics2D = true;
    };

    class ENG_EDITOR_CORE_API ProjectManager {
    public:
        ProjectManager();
        ~ProjectManager() = default;

        void OpenProject(const std::string& path);
        void CreateNewProject(const std::string& parentFolder, const std::string& name, const std::string& language = "Lua", const std::string& mode = "3D", const std::string& templateName = "Empty");
        
        ActiveProjectSettings GetSettings();
        void SaveSettings(const ActiveProjectSettings& settings);

        void SetLastLevel(const std::string& levelPath);
        std::string GetLastLevel() const;
        void SetViewportGridForLevel(const std::string& levelPath, bool visible);
        bool GetViewportGridForLevel(const std::string& levelPath) const;
        void AddRecentLevel(const std::string& levelPath);
        const std::vector<std::string>& GetRecentLevels() const;
        const std::string& GetDefaultProjectPath() const;
        void SetDefaultProjectPath(const std::string& path);

        const std::string& GetActiveProjectPath() const { return m_ActiveProjectPath; }
        const std::vector<std::string>& GetRecentProjects() const;

        std::string GetProjectName() const;
        std::string GetProjectLanguage() const;
        std::string GetProjectMode() const;

        void ClearLastProject();

        // Default Input Profile & Configuration Management
        static nlohmann::json GetDefaultInputConfigJson();
        static std::string GetDefaultInputIniContent();
        static nlohmann::json ParseInputIniToJson(const std::string& iniContent);
        static std::string ConvertInputJsonToIni(const nlohmann::json& json);
        static void SetupDefaultInputProfile(const std::string& projectDir);
        static void LoadInputProfile(const std::string& projectDir);
        static std::string ResolveProjectInputConfigPath(const std::string& projectDir);

    private:
        std::string m_ActiveProjectPath;
        mutable nlohmann::json m_CachedProjectJson;
        mutable bool m_JsonCached = false;
        ProjectConfig m_Config;

        const nlohmann::json& GetProjectJson() const;
    };

}
