#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <functional>

namespace Engivix {

    struct ProjectTemplate {
        std::string Name;
        std::string Description;
        std::string DefaultMode; // "3D" or "2D"
        std::string Directory;   // Physical template directory on disk
    };

    class ENG_EDITOR_CORE_API ProjectTemplates {
    public:
        static const std::vector<ProjectTemplate>& GetAll();
        static const ProjectTemplate* Find(const std::string& name);

        // Reloads template manifests from disk (e.g. if working directory or templates changed)
        static void Reload();

        // Copy template files from source directory to project directory
        // TemplateDir = EngineContent/Templates/{Folder}/
        static void ApplyTemplate(const std::string& templateName, const std::string& projectDir);
        
        // Get the built-in template directory root
        static std::string GetBuiltInTemplateDir();

        // Template data (populated from disk at first access)
        static std::vector<ProjectTemplate> s_Templates;
    };

}
