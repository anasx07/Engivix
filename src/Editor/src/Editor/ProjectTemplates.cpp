#include "Editor/ProjectTemplates.h"
#include "Engivix/Core/Log.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace Engivix {

    std::vector<ProjectTemplate> ProjectTemplates::s_Templates;

    static std::string CompactTemplateKey(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (unsigned char c : s) {
            if (!std::isspace(c)) {
                out.push_back(static_cast<char>(std::tolower(c)));
            }
        }
        return out;
    }

    std::string ProjectTemplates::GetBuiltInTemplateDir() {
        // Look for templates relative to working directory or binary directory
        static std::string dir;
        if (!dir.empty() && std::filesystem::exists(dir)) {
            return dir;
        }
        dir.clear();

        const char* candidates[] = {
            "EngineContent/Templates",
            "../EngineContent/Templates",
            "../../EngineContent/Templates",
            "../../../EngineContent/Templates",
            "../Engine/EngineContent/Templates",
            "../../src/Runtime/Engine/EngineContent/Templates",
            "../../src/Engine/EngineContent/Templates"
        };
        for (const char* candidate : candidates) {
            if (std::filesystem::exists(candidate)) {
                dir = candidate;
                return dir;
            }
        }

        ENG_CORE_WARN("ProjectTemplates: Built-in template directory not found.");
        return dir;
    }

    static void LoadTemplateManifests(bool forceReload = false) {
        if (!forceReload && !ProjectTemplates::s_Templates.empty()) return;
        ProjectTemplates::s_Templates.clear();

        std::string templateDir = ProjectTemplates::GetBuiltInTemplateDir();
        if (!templateDir.empty() && std::filesystem::exists(templateDir)) {
            for (auto& entry : std::filesystem::directory_iterator(templateDir)) {
                if (!entry.is_directory()) continue;
                auto manifestPath = entry.path() / "template.json";
                if (!std::filesystem::exists(manifestPath)) continue;

                try {
                    std::ifstream f(manifestPath);
                    nlohmann::json j = nlohmann::json::parse(f);
                    ProjectTemplate t;
                    t.Name = j.value("name", entry.path().filename().string());
                    t.Description = j.value("description", "");
                    t.DefaultMode = j.value("mode", "3D");
                    t.Directory = entry.path().lexically_normal().generic_string();
                    ProjectTemplates::s_Templates.push_back(std::move(t));
                } catch (...) {
                    ENG_CORE_WARN("ProjectTemplates: Failed to parse manifest at {}", manifestPath.string());
                }
            }

            auto rankFor = [](const std::string& name) -> int {
                std::string k = CompactTemplateKey(name);
                if (k == "empty") return 0;
                if (k == "endlessrunner") return 1;
                if (k == "firstperson") return 2;
                if (k == "thirdperson") return 3;
                if (k == "platformer2d") return 4;
                return 5;
            };
            std::sort(ProjectTemplates::s_Templates.begin(), ProjectTemplates::s_Templates.end(),
                [&](const ProjectTemplate& a, const ProjectTemplate& b) {
                    int ra = rankFor(a.Name);
                    int rb = rankFor(b.Name);
                    if (ra != rb) return ra < rb;
                    return a.Name < b.Name;
                });
        }

        // Fallback if no templates found on disk
        if (ProjectTemplates::s_Templates.empty()) {
            ProjectTemplates::s_Templates = {
                {"Empty", "Blank project with default camera, ground, light, and Lua controller", "3D", ""},
                {"Endless Runner", "3-lane Subway Surfers style Lua starter kit with auto-run, lane switching, jumping, obstacles, coins, and HUD bindings", "3D", ""},
                {"First Person", "COD-style Lua FPS starter kit with WASD+Sprint+Jump, mouse look, hitscan shooting, reload, targets, and HUD bindings", "3D", ""},
                {"Third Person", "Third-person character rig, blueprint, HUD, and interactive platformer playground", "3D", ""},
                {"Platformer 2D", "2D sprite with physics and camera", "2D", ""},
            };
        }
    }

    void ProjectTemplates::Reload() {
        LoadTemplateManifests(true);
    }

    const std::vector<ProjectTemplate>& ProjectTemplates::GetAll() {
        LoadTemplateManifests();
        return s_Templates;
    }

    const ProjectTemplate* ProjectTemplates::Find(const std::string& name) {
        LoadTemplateManifests();
        const std::string key = CompactTemplateKey(name);
        for (auto& t : s_Templates) {
            if (t.Name == name || CompactTemplateKey(t.Name) == key) return &t;
        }
        return nullptr;
    }

    void ProjectTemplates::ApplyTemplate(const std::string& templateName, const std::string& projectDir) {
        LoadTemplateManifests();

        std::string srcDir;
        if (const ProjectTemplate* t = Find(templateName)) {
            if (!t->Directory.empty() && std::filesystem::exists(t->Directory)) {
                srcDir = t->Directory;
            }
        }

        if (srcDir.empty()) {
            std::string baseDir = GetBuiltInTemplateDir();
            if (!baseDir.empty()) {
                std::string direct = baseDir + "/" + templateName;
                if (std::filesystem::exists(direct)) {
                    srcDir = direct;
                } else {
                    std::string noSpaces;
                    for (char c : templateName) {
                        if (!std::isspace(static_cast<unsigned char>(c))) noSpaces.push_back(c);
                    }
                    std::string compact = baseDir + "/" + noSpaces;
                    if (std::filesystem::exists(compact)) {
                        srcDir = compact;
                    }
                }
            }
        }

        if (srcDir.empty() || !std::filesystem::exists(srcDir)) {
            ENG_CORE_WARN("ProjectTemplates: Template '{}' not found at {}", templateName, srcDir);
            return;
        }

        // Copy all files from template directory to project (skip template.json)
        for (auto& entry : std::filesystem::recursive_directory_iterator(srcDir)) {
            if (entry.path().filename() == "template.json") continue;

            auto relPath = std::filesystem::relative(entry.path(), srcDir);
            auto destPath = std::filesystem::path(projectDir) / relPath;

            if (entry.is_directory()) {
                std::filesystem::create_directories(destPath);
            } else {
                std::filesystem::create_directories(destPath.parent_path());
                std::filesystem::copy_file(entry.path(), destPath, std::filesystem::copy_options::overwrite_existing);
            }
        }

        ENG_CORE_INFO("ProjectTemplates: Applied template '{}' from {} to {}", templateName, srcDir, projectDir);
    }

}
