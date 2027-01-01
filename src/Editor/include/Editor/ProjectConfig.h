#pragma once
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <map>
#include <nlohmann/json.hpp>

namespace Engivix {

    struct ProjectConfig {
        std::string LastProjectPath;
        std::string LastNewProjectParent;
        std::vector<std::string> RecentProjects;
        std::vector<std::string> RecentLevels;
        std::map<std::string, std::string> LastProjectLevels;
        std::map<std::string, bool> LevelViewportGrid;
        static constexpr int MaxRecentProjects = 10;
        static constexpr int MaxRecentLevels = 10;

        static std::string NormalizeLevelKey(const std::string& levelPath) {
            if (levelPath.empty()) return "";
            std::error_code ec;
            auto normPath = std::filesystem::weakly_canonical(std::filesystem::path(levelPath), ec);
            std::string key = ec ? std::filesystem::path(levelPath).lexically_normal().generic_string() : normPath.generic_string();
            std::replace(key.begin(), key.end(), '\\', '/');
#ifdef _WIN32
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
            return key;
        }

        static std::filesystem::path getConfigPath() {
            return "engivix_projects.json";
        }

        static ProjectConfig Load() {
            ProjectConfig config;
            auto path = getConfigPath();
            if (!std::filesystem::exists(path)) return config;

            try {
                std::ifstream file(path);
                if (!file.is_open()) return config;
                nlohmann::json j;
                file >> j;

                config.LastProjectPath = j.value("last", "");
                config.LastNewProjectParent = j.value("new_parent", "");
                if (j.contains("recent")) {
                    for (auto& r : j["recent"])
                        config.RecentProjects.push_back(r.get<std::string>());
                }
                if (j.contains("recent_levels")) {
                    for (auto& r : j["recent_levels"]) {
                        std::string lvl = r.get<std::string>();
                        std::replace(lvl.begin(), lvl.end(), '\\', '/');
                        if (!lvl.empty() && std::find(config.RecentLevels.begin(), config.RecentLevels.end(), lvl) == config.RecentLevels.end())
                            config.RecentLevels.push_back(lvl);
                    }
                }
                if (j.contains("level_last")) {
                    for (auto& [proj, level] : j["level_last"].items())
                        config.LastProjectLevels[proj] = level.get<std::string>();
                }
                if (j.contains("level_viewport_grid") && j["level_viewport_grid"].is_object()) {
                    for (auto& [lvl, showGrid] : j["level_viewport_grid"].items()) {
                        if (showGrid.is_boolean()) {
                            config.LevelViewportGrid[lvl] = showGrid.get<bool>();
                        }
                    }
                }
            } catch (...) {}
            return config;
        }

        void Save() const {
            try {
                nlohmann::json j;
                j["last"] = LastProjectPath;
                j["new_parent"] = LastNewProjectParent;
                j["recent"] = nlohmann::json::array();
                for (auto& p : RecentProjects)
                    j["recent"].push_back(p);
                j["recent_levels"] = nlohmann::json::array();
                for (auto& lvl : RecentLevels)
                    j["recent_levels"].push_back(lvl);
                j["level_last"] = nlohmann::json::object();
                for (auto& [proj, level] : LastProjectLevels)
                    j["level_last"][proj] = level;
                j["level_viewport_grid"] = nlohmann::json::object();
                for (auto& [lvl, showGrid] : LevelViewportGrid)
                    j["level_viewport_grid"][lvl] = showGrid;

                std::ofstream file(getConfigPath());
                file << j.dump(4);
            } catch (...) {}
        }

        void AddRecentLevel(const std::string& path) {
            if (path.empty()) return;
            std::string norm = path;
            std::replace(norm.begin(), norm.end(), '\\', '/');
            RecentLevels.erase(
                std::remove(RecentLevels.begin(), RecentLevels.end(), norm),
                RecentLevels.end());
            RecentLevels.insert(RecentLevels.begin(), norm);
            if ((int)RecentLevels.size() > MaxRecentLevels)
                RecentLevels.resize(MaxRecentLevels);
            Save();
        }

        void SetLastProject(const std::string& path) {
            LastProjectPath = path;
            RecentProjects.erase(
                std::remove(RecentProjects.begin(), RecentProjects.end(), path),
                RecentProjects.end());
            RecentProjects.insert(RecentProjects.begin(), path);
            if ((int)RecentProjects.size() > MaxRecentProjects)
                RecentProjects.resize(MaxRecentProjects);
            Save();
        }

        void ClearLastProject() { LastProjectPath.clear(); Save(); }

        void SetLastLevelForProject(const std::string& projectPath, const std::string& levelPath) {
            LastProjectLevels[projectPath] = levelPath;
            Save();
        }

        std::string GetLastLevelForProject(const std::string& projectPath) const {
            auto it = LastProjectLevels.find(projectPath);
            return it != LastProjectLevels.end() ? it->second : "";
        }

        void SetViewportGridForLevel(const std::string& levelPath, bool visible) {
            std::string key = NormalizeLevelKey(levelPath);
            if (key.empty()) return;
            LevelViewportGrid[key] = visible;
            Save();
        }

        bool GetViewportGridForLevel(const std::string& levelPath) const {
            std::string key = NormalizeLevelKey(levelPath);
            if (key.empty()) return true;
            auto it = LevelViewportGrid.find(key);
            return it != LevelViewportGrid.end() ? it->second : true;
        }
    };

}
