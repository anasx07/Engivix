#include "Editor/ProjectManager.h"
#include "Editor/ProjectTemplates.h"
#include "Engivix/EditorSupport/AIProjectToolkit.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Input.h"
#include "Engivix/Core/KeyCodes.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cctype>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <nlohmann/json.hpp>
#include <cstdlib>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Engivix {

    static std::string FindEngineRoot() {
        // 1. Check environment variables
        if (const char* envRoot = std::getenv("ENGIVIX_ROOT")) {
            if (std::filesystem::exists(envRoot)) {
                std::string p = std::filesystem::canonical(envRoot).string();
                std::replace(p.begin(), p.end(), '\\', '/');
                return p;
            }
        }
        if (const char* envDir = std::getenv("ENGIVIX_DIR")) {
            if (std::filesystem::exists(envDir)) {
                std::string p = std::filesystem::canonical(envDir).string();
                std::replace(p.begin(), p.end(), '\\', '/');
                return p;
            }
        }

        // 2. Locate from current executable directory
#ifdef _WIN32
        char currentExePath[MAX_PATH] = { 0 };
        if (GetModuleFileNameA(NULL, currentExePath, MAX_PATH) != 0) {
            std::filesystem::path cur = std::filesystem::path(currentExePath).parent_path();
            for (int i = 0; i < 6; ++i) {
                if (std::filesystem::exists(cur / "src" / "Runtime" / "Engine") ||
                    std::filesystem::exists(cur / "cmake" / "EngivixConfig.cmake") ||
                    std::filesystem::exists(cur / "EngivixConfig.cmake")) {
                    std::string p = std::filesystem::canonical(cur).string();
                    std::replace(p.begin(), p.end(), '\\', '/');
                    return p;
                }
                if (!cur.has_parent_path() || cur == cur.parent_path()) break;
                cur = cur.parent_path();
            }
        }
#endif

        // 3. Locate from current working directory
        std::filesystem::path cur = std::filesystem::current_path();
        for (int i = 0; i < 6; ++i) {
            if (std::filesystem::exists(cur / "src" / "Runtime" / "Engine") ||
                std::filesystem::exists(cur / "cmake" / "EngivixConfig.cmake") ||
                std::filesystem::exists(cur / "EngivixConfig.cmake")) {
                std::string p = std::filesystem::canonical(cur).string();
                std::replace(p.begin(), p.end(), '\\', '/');
                return p;
            }
            if (!cur.has_parent_path() || cur == cur.parent_path()) break;
            cur = cur.parent_path();
        }

        std::string p = std::filesystem::current_path().string();
        std::replace(p.begin(), p.end(), '\\', '/');
        return p;
    }

    ProjectManager::ProjectManager() {
        m_Config = ProjectConfig::Load();
    }

    void ProjectManager::OpenProject(const std::string& path) {
        m_ActiveProjectPath = path;
        m_JsonCached = false; // Invalidate cache on project open
        m_Config.SetLastProject(path);

        if (!path.empty()) {
            std::filesystem::path projPath(path);
            std::string projectDir = projPath.parent_path().string();
            std::string contentDir = (projPath.parent_path() / "Content").string();

            // Setup default input profile if missing, and load into runtime Input
            SetupDefaultInputProfile(projectDir);
            LoadInputProfile(projectDir);

            VFS::Unmount("Content");
            VFS::Unmount("project_content");
            VFS::Unmount("Project");
            VFS::Unmount("project");

            VFS::Mount("Content", contentDir);
            VFS::Mount("project_content", contentDir);
            VFS::Mount("Project", projectDir);
            VFS::Mount("project", projectDir);

            VFS::SetActiveProjectRoot(projectDir);
        }
    }

    const nlohmann::json& ProjectManager::GetProjectJson() const {
        if (m_JsonCached) return m_CachedProjectJson;

        if (!m_ActiveProjectPath.empty()) {
            std::ifstream file(m_ActiveProjectPath);
            if (file.is_open()) {
                try {
                    file >> m_CachedProjectJson;
                } catch (...) {
                    m_CachedProjectJson = nlohmann::json::object();
                }
            } else {
                m_CachedProjectJson = nlohmann::json::object();
            }
        } else {
            m_CachedProjectJson = nlohmann::json::object();
        }
        m_JsonCached = true;
        return m_CachedProjectJson;
    }

    ActiveProjectSettings ProjectManager::GetSettings() {
        ActiveProjectSettings settings;
        auto& j = GetProjectJson();
        if (!j.is_null()) {
            settings.Name = j.value("Name", "");
            settings.StartupLevel = j.value("StartupLevel", "");
            settings.CompanyName = j.value("CompanyName", "Engivix Games");
            settings.Version = j.value("Version", "1.0.0");
            settings.Language = j.value("Language", "Lua");
            settings.Mode = j.value("Mode", "3D");
            settings.RHIBackend = j.value("RHIBackend", "Direct3D 12");
            if (j.contains("TargetedRHIs") && j["TargetedRHIs"].is_array()) {
                settings.TargetedRHIs.clear();
                for (const auto& item : j["TargetedRHIs"]) {
                    if (item.is_string() && !item.get<std::string>().empty()) {
                        settings.TargetedRHIs.push_back(item.get<std::string>());
                    }
                }
            }
            if (settings.TargetedRHIs.empty()) {
                settings.TargetedRHIs = { "Direct3D 12", "Direct3D 11", "Vulkan" };
            }
            settings.BuildConfiguration = j.value("BuildConfiguration", "Development");
            if (settings.BuildConfiguration != "Shipping" && settings.BuildConfiguration != "Development" && settings.BuildConfiguration != "Both") {
                settings.BuildConfiguration = "Development";
            }
            settings.EnablePhysics3D = j.value("EnablePhysics3D", true);
            settings.EnablePhysics2D = j.value("EnablePhysics2D", true);
        }
        return settings;
    }

    void ProjectManager::SaveSettings(const ActiveProjectSettings& settings) {
        if (m_ActiveProjectPath.empty()) return;

        nlohmann::json j = GetProjectJson(); // Load existing to preserve language/mode

        j["Name"] = settings.Name;
        j["StartupLevel"] = settings.StartupLevel;
        j["CompanyName"] = settings.CompanyName;
        j["Version"] = settings.Version;
        j["Language"] = settings.Language;
        j["Mode"] = settings.Mode;
        j["RHIBackend"] = settings.RHIBackend;
        std::vector<std::string> targeted = settings.TargetedRHIs;
        if (targeted.empty()) {
            targeted = { settings.RHIBackend.empty() ? "Direct3D 12" : settings.RHIBackend };
        } else if (!settings.RHIBackend.empty() && std::find(targeted.begin(), targeted.end(), settings.RHIBackend) == targeted.end()) {
            targeted.insert(targeted.begin(), settings.RHIBackend);
        }
        j["TargetedRHIs"] = targeted;
        j["BuildConfiguration"] = (settings.BuildConfiguration == "Shipping" || settings.BuildConfiguration == "Both")
            ? settings.BuildConfiguration
            : "Development";
        j["EnablePhysics3D"] = settings.EnablePhysics3D;
        j["EnablePhysics2D"] = settings.EnablePhysics2D;

        m_CachedProjectJson = j;

        std::ofstream outFile(m_ActiveProjectPath);
        outFile << j.dump(4);
    }

    void ProjectManager::CreateNewProject(const std::string& parentFolder, const std::string& name, const std::string& language, const std::string& mode, const std::string& templateName) {
        // Sanitize project name to prevent path traversal or script injection
        std::string safeName;
        for (char c : name) {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') safeName += c;
        }
        if (safeName.empty()) safeName = "NewProject";
        std::filesystem::path projectFolder = std::filesystem::path(parentFolder) / safeName;
        std::filesystem::create_directories(projectFolder / "src");
        std::filesystem::create_directories(projectFolder / "bin");
        std::filesystem::create_directories(projectFolder / "Config");
        std::filesystem::create_directories(projectFolder / "Content" / "Levels");
        std::filesystem::create_directories(projectFolder / "Content" / "Blueprints");
        std::filesystem::create_directories(projectFolder / "Content" / "Materials");
        std::filesystem::create_directories(projectFolder / "Content" / "Textures");
        std::filesystem::create_directories(projectFolder / "Content" / "Models");
        std::filesystem::create_directories(projectFolder / "Content" / "Prefabs");
        std::filesystem::create_directories(projectFolder / "Content" / "Animations");
        std::filesystem::create_directories(projectFolder / "Content" / "Scripts");
        std::filesystem::create_directories(projectFolder / "Content" / "UI");

        // Generate Default Input Profile in Config/ and Content/
        SetupDefaultInputProfile(projectFolder.string());

        // 1. Create .exproj file with language and mode info
        std::string projFilePath = (projectFolder / (safeName + ".exproj")).string();
        std::ofstream projFile(projFilePath);
        projFile << "{\n"
                 << "  \"Name\": \"" << safeName << "\",\n"
                 << "  \"EngineVersion\": \"0.1.0\",\n"
                 << "  \"Language\": \"" << language << "\",\n"
                 << "  \"Mode\": \"" << mode << "\",\n"
                 << "  \"StartupLevel\": \"Content/Levels/Default.exlvl\",\n"
                 << "  \"RHIBackend\": \"Direct3D 12\",\n"
                 << "  \"TargetedRHIs\": [\"Direct3D 12\", \"Direct3D 11\", \"Vulkan\"]\n"
                 << "}";
        projFile.close();

        // 2. Create AUTOMATED CMakeLists.txt ONLY if C++
        if (language == "C++") {
            std::string enginePath = FindEngineRoot();

            std::string cmakeFilePath = (projectFolder / "CMakeLists.txt").string();
            std::ofstream cmakeFile(cmakeFilePath);
            cmakeFile << "cmake_minimum_required(VERSION 3.20)\n"
                      << "if(POLICY CMP0144)\n"
                      << "    cmake_policy(SET CMP0144 NEW)\n"
                      << "endif()\n\n"
                      << "project(" << safeName << " LANGUAGES CXX)\n\n"
                      << "set(CMAKE_CXX_STANDARD 23)\n"
                      << "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n\n"
                      << "# Engivix Engine Root directory\n"
                      << "if(NOT DEFINED ENGIVIX_ROOT)\n"
                      << "    if(DEFINED ENV{ENGIVIX_ROOT})\n"
                      << "        set(ENGIVIX_ROOT \"$ENV{ENGIVIX_ROOT}\")\n"
                      << "    else()\n"
                      << "        set(ENGIVIX_ROOT \"" << enginePath << "\")\n"
                      << "    endif()\n"
                      << "endif()\n\n"
                      << "# Find prebuilt Engivix package (links against prebuilt engine without full engine recompilation)\n"
                      << "find_package(Engivix CONFIG REQUIRED HINTS \"${ENGIVIX_ROOT}\" \"${ENGIVIX_ROOT}/cmake\" \"${ENGIVIX_ROOT}/build\")\n\n"
                      << "file(GLOB_RECURSE SRC_FILES \"src/*.cpp\")\n"
                      << "if(NOT SRC_FILES)\n"
                      << "    message(FATAL_ERROR \"No C++ source files found in src/\")\n"
                      << "endif()\n\n"
                      << "add_executable(" << name << " ${SRC_FILES})\n"
                      << "target_link_libraries(" << name << " PRIVATE Engivix::Engine)\n\n"
                      << "set_target_properties(" << name << " PROPERTIES\n"
                      << "    OUTPUT_NAME \"" << name << "\"\n"
                      << "    RUNTIME_OUTPUT_DIRECTORY \"${CMAKE_CURRENT_SOURCE_DIR}/bin\"\n"
                      << "    RUNTIME_OUTPUT_DIRECTORY_DEBUG \"${CMAKE_CURRENT_SOURCE_DIR}/bin/Debug\"\n"
                      << "    RUNTIME_OUTPUT_DIRECTORY_RELEASE \"${CMAKE_CURRENT_SOURCE_DIR}/bin/Release\"\n"
                      << ")\n\n"
                      << "# Automatically copy prebuilt engine runtime DLLs, content, and assets to the target output directory\n"
                      << "engivix_copy_binaries(" << name << ")\n";
            cmakeFile.close();

            // Write starter C++ game application if no source file exists yet
            std::filesystem::path appCppPath = projectFolder / "src" / (name + "App.cpp");
            if (!std::filesystem::exists(appCppPath)) {
                std::string appEngineMode = (mode == "2D") ? "Engivix::EngineMode::Mode2D" : "Engivix::EngineMode::Mode3D";
                std::ofstream appFile(appCppPath);
                appFile << "#include <Engivix.h>\n\n"
                        << "class " << name << "App : public Engivix::Application {\n"
                        << "public:\n"
                        << "    " << name << "App() : Engivix::Application(" << appEngineMode << ") {\n"
                        << "        ENG_INFO(\"" << name << " initialized successfully!\");\n"
                        << "    }\n\n"
                        << "    void OnUpdate(float deltaTime) override {\n"
                        << "        // Game logic per frame\n"
                        << "    }\n"
                        << "};\n\n"
                        << "Engivix::Application* Engivix::CreateApplication(Engivix::CommandLineArgs args) {\n"
                        << "    return new " << name << "App();\n"
                        << "}\n";
                appFile.close();
            }

            // Write build script so user can compile independently in seconds
            std::ofstream buildScript(projectFolder / "build.bat");
            buildScript << "@echo off\n"
                        << "setlocal\n"
                        << "echo ========================================================\n"
                        << "echo Building " << name << " with Prebuilt Engivix Engine...\n"
                        << "echo ========================================================\n\n"
                        << "set CONFIG=Debug\n"
                        << "if not \"%~1\"==\"\" set CONFIG=%~1\n\n"
                        << "if not exist build (\n"
                        << "    mkdir build\n"
                        << ")\n\n"
                        << "cmake -B build -S . -DCMAKE_BUILD_TYPE=%CONFIG%\n"
                        << "if %ERRORLEVEL% neq 0 (\n"
                        << "    echo [ERROR] CMake configuration failed!\n"
                        << "    exit /b %ERRORLEVEL%\n"
                        << ")\n\n"
                        << "cmake --build build --config %CONFIG%\n"
                        << "if %ERRORLEVEL% neq 0 (\n"
                        << "    echo [ERROR] Build failed!\n"
                        << "    exit /b %ERRORLEVEL%\n"
                        << ")\n\n"
                        << "echo.\n"
                        << "echo ========================================================\n"
                        << "echo Build complete! Executable located at bin\\%CONFIG%\\" << name << ".exe\n"
                        << "echo ========================================================\n";
            buildScript.close();
        } else if (language == "Lua") {
            std::filesystem::create_directories(projectFolder / "Scripts");
            std::filesystem::create_directories(projectFolder / "Content" / "Prefabs");
            std::filesystem::create_directories(projectFolder / "Content" / "UI");
            std::filesystem::create_directories(projectFolder / "Content" / "Blueprints");
            std::filesystem::create_directories(projectFolder / "Content" / "Levels");

            std::string luaFilePath = (projectFolder / "Scripts" / "GameController.lua").string();
            if (!std::filesystem::exists(luaFilePath)) {
                std::ofstream luaFile(luaFilePath);
                luaFile << "-- Engivix Zero-C++ Lua Game Controller\n"
                        << "function OnCreate()\n"
                        << "    Log(\"Engivix Lua GameController Started!\")\n"
                        << "end\n\n"
                        << "function OnUpdate(dt)\n"
                        << "    -- Frame update logic here\n"
                        << "end\n";
                luaFile.close();
            }
        }

        // Apply project template (copies files, creates default scene)
        ProjectTemplates::ApplyTemplate(templateName.empty() ? "Empty" : templateName, projectFolder.string());

        // Install project-scoped modular AI skills (.agents/skills/) & AGENTS.md for both Lua and C++
        AIProjectToolkit::InstallProjectAISkills(projectFolder, safeName, language, false);

        SetDefaultProjectPath(parentFolder);
        OpenProject(projFilePath);
    }

    static bool IsAuthoritativeContentLevel(const std::string& projectFilePath, const std::string& levelPath) {
        if (projectFilePath.empty() || levelPath.empty()) return false;
        std::error_code ec;
        std::filesystem::path contentRoot = (std::filesystem::path(projectFilePath).parent_path() / "Content").lexically_normal();
        std::filesystem::path lvlPath = std::filesystem::path(levelPath).lexically_normal();
        if (!lvlPath.is_absolute()) {
            lvlPath = (std::filesystem::path(projectFilePath).parent_path() / lvlPath).lexically_normal();
        }
        auto toLowerSlash = [](std::string s) {
            std::replace(s.begin(), s.end(), '\\', '/');
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        };
        std::string cRoot = toLowerSlash(contentRoot.generic_string());
        if (!cRoot.empty() && cRoot.back() != '/') cRoot.push_back('/');
        std::string lStr = toLowerSlash(lvlPath.generic_string());
        return lStr.rfind(cRoot, 0) == 0;
    }

    void ProjectManager::SetLastLevel(const std::string& levelPath) {
        if (!m_ActiveProjectPath.empty()) {
            if (!IsAuthoritativeContentLevel(m_ActiveProjectPath, levelPath)) {
                ENG_CORE_WARN("ProjectManager: Ignoring non-Content level path for LastLevel: '{}'", levelPath);
                return;
            }
            m_Config.SetLastLevelForProject(m_ActiveProjectPath, levelPath);
        }
    }

    std::string ProjectManager::GetLastLevel() const {
        if (m_ActiveProjectPath.empty()) return "";
        std::string stored = m_Config.GetLastLevelForProject(m_ActiveProjectPath);
        if (!stored.empty() && !IsAuthoritativeContentLevel(m_ActiveProjectPath, stored)) {
            ENG_CORE_WARN("ProjectManager: Ignoring stale non-Content LastLevel '{}' (e.g. build/ or Saved/); falling back to Content/ StartupLevel.", stored);
            return "";
        }
        return stored;
    }

    void ProjectManager::SetViewportGridForLevel(const std::string& levelPath, bool visible) {
        if (levelPath.empty()) return;
        m_Config.SetViewportGridForLevel(levelPath, visible);
    }

    bool ProjectManager::GetViewportGridForLevel(const std::string& levelPath) const {
        if (levelPath.empty()) return true;
        return m_Config.GetViewportGridForLevel(levelPath);
    }

    void ProjectManager::AddRecentLevel(const std::string& levelPath) {
        if (!levelPath.empty()) {
            m_Config.AddRecentLevel(levelPath);
            SetLastLevel(levelPath);
        }
    }

    const std::vector<std::string>& ProjectManager::GetRecentLevels() const {
        return m_Config.RecentLevels;
    }

    const std::vector<std::string>& ProjectManager::GetRecentProjects() const {
        return m_Config.RecentProjects;
    }

    std::string ProjectManager::GetProjectName() const {
        if (m_ActiveProjectPath.empty()) return "";
        return std::filesystem::path(m_ActiveProjectPath).stem().string();
    }

    std::string ProjectManager::GetProjectLanguage() const {
        auto& j = GetProjectJson();
        return j.value("Language", "Lua");
    }

    std::string ProjectManager::GetProjectMode() const {
        auto& j = GetProjectJson();
        return j.value("Mode", "2D");
    }

    void ProjectManager::ClearLastProject() {
        m_ActiveProjectPath.clear();
        m_Config.ClearLastProject();
        VFS::Unmount("Content");
        VFS::Unmount("project_content");
        VFS::Unmount("Project");
        VFS::Unmount("project");
        VFS::SetActiveProjectRoot("");
    }

    const std::string& ProjectManager::GetDefaultProjectPath() const {
        return m_Config.LastNewProjectParent;
    }

    void ProjectManager::SetDefaultProjectPath(const std::string& path) {
        m_Config.LastNewProjectParent = path;
        m_Config.Save();
    }

    static KeyCode ParseKeyCode(const std::string& str) {
        if (str.length() == 1) {
            char c = static_cast<char>(std::toupper(static_cast<unsigned char>(str[0])));
            if (c >= 'A' && c <= 'Z') return static_cast<KeyCode>(c);
            if (c >= '0' && c <= '9') return static_cast<KeyCode>(c);
        }
        std::string upper = str;
        for (auto& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (upper == "SPACE") return KeyCode::Space;
        if (upper == "LEFTSHIFT" || upper == "SHIFT") return KeyCode::LeftShift;
        if (upper == "RIGHTSHIFT") return KeyCode::RightShift;
        if (upper == "LEFTCTRL" || upper == "LEFTCONTROL" || upper == "CONTROL" || upper == "CTRL") return KeyCode::LeftControl;
        if (upper == "RIGHTCTRL" || upper == "RIGHTCONTROL") return KeyCode::RightControl;
        if (upper == "LEFTALT" || upper == "ALT") return KeyCode::LeftAlt;
        if (upper == "RIGHTALT") return KeyCode::RightAlt;
        if (upper == "ESCAPE" || upper == "ESC") return KeyCode::Escape;
        if (upper == "ENTER" || upper == "RETURN") return KeyCode::Enter;
        if (upper == "TAB") return KeyCode::Tab;
        if (upper == "UP") return KeyCode::Up;
        if (upper == "DOWN") return KeyCode::Down;
        if (upper == "LEFT") return KeyCode::Left;
        if (upper == "RIGHT") return KeyCode::Right;
        return KeyCode::Unknown;
    }

    static GamepadButton ParseGamepadButton(const std::string& str) {
        if (str == "GamepadButtonA" || str == "Gamepad_FaceButton_Bottom" || str == "A") return GamepadButton::A;
        if (str == "GamepadButtonB" || str == "Gamepad_FaceButton_Right" || str == "B") return GamepadButton::B;
        if (str == "GamepadButtonX" || str == "Gamepad_FaceButton_Left" || str == "X") return GamepadButton::X;
        if (str == "GamepadButtonY" || str == "Gamepad_FaceButton_Top" || str == "Y") return GamepadButton::Y;
        if (str == "GamepadLeftBumper" || str == "Gamepad_LeftShoulder") return GamepadButton::LeftBumper;
        if (str == "GamepadRightBumper" || str == "Gamepad_RightShoulder") return GamepadButton::RightBumper;
        if (str == "GamepadStart" || str == "Gamepad_Special_Right") return GamepadButton::Start;
        if (str == "GamepadBack" || str == "Gamepad_Special_Left") return GamepadButton::Back;
        return GamepadButton::A;
    }

    static GamepadAxis ParseGamepadAxis(const std::string& str) {
        std::string s = str;
        if (s.find("Gamepad_") == 0) s = s.substr(8);
        if (s == "LeftX") return GamepadAxis::LeftX;
        if (s == "LeftY") return GamepadAxis::LeftY;
        if (s == "RightX") return GamepadAxis::RightX;
        if (s == "RightY") return GamepadAxis::RightY;
        if (s == "LeftTrigger") return GamepadAxis::LeftTrigger;
        if (s == "RightTrigger") return GamepadAxis::RightTrigger;
        return GamepadAxis::LeftX;
    }

    nlohmann::json ProjectManager::GetDefaultInputConfigJson() {
        nlohmann::json j;
        j["actions"] = {
            { {"name", "Jump"}, {"keys", {"Space", "GamepadButtonA"}} },
            { {"name", "Sprint"}, {"keys", {"LeftShift", "GamepadButtonB"}} },
            { {"name", "Crouch"}, {"keys", {"LeftCtrl"}} },
            { {"name", "LockOn"}, {"keys", {"Tab", "MouseMiddle"}} },
            { {"name", "Interact"}, {"keys", {"E", "GamepadButtonX"}} },
            { {"name", "Fire"}, {"keys", {"Enter", "GamepadButtonY"}} },
            { {"name", "Pause"}, {"keys", {"Escape"}} }
        };
        j["axes"] = {
            { {"name", "MoveForward"}, {"positive", "W"}, {"negative", "S"}, {"gamepad_axis", "LeftY"}, {"scale", 1.0f} },
            { {"name", "MoveRight"}, {"positive", "D"}, {"negative", "A"}, {"gamepad_axis", "LeftX"}, {"scale", 1.0f} },
            { {"name", "Turn"}, {"positive", "Right"}, {"negative", "Left"}, {"gamepad_axis", "RightX"}, {"scale", 1.0f} },
            { {"name", "LookUp"}, {"positive", "Up"}, {"negative", "Down"}, {"gamepad_axis", "RightY"}, {"scale", 1.0f} }
        };
        return j;
    }

    std::string ProjectManager::GetDefaultInputIniContent() {
        return ConvertInputJsonToIni(GetDefaultInputConfigJson());
    }

    nlohmann::json ProjectManager::ParseInputIniToJson(const std::string& iniContent) {
        nlohmann::json j;
        j["actions"] = nlohmann::json::array();
        j["axes"] = nlohmann::json::array();

        std::unordered_map<std::string, std::vector<std::string>> actionKeys;
        struct AxisData {
            std::string Positive;
            std::string Negative;
            std::string GamepadAxis = "None";
            float Scale = 1.0f;
        };
        std::unordered_map<std::string, AxisData> axesMap;
        std::vector<std::string> actionOrder;
        std::vector<std::string> axisOrder;

        std::istringstream stream(iniContent);
        std::string line;
        while (std::getline(stream, line)) {
            size_t first = line.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) continue;
            size_t last = line.find_last_not_of(" \t\r\n");
            line = line.substr(first, (last - first + 1));

            if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;

            if (line.find("ActionMappings") != std::string::npos) {
                std::string actionName;
                size_t namePos = line.find("ActionName=\"");
                if (namePos != std::string::npos) {
                    size_t start = namePos + 12;
                    size_t end = line.find('"', start);
                    if (end != std::string::npos) {
                        actionName = line.substr(start, end - start);
                    }
                }

                std::string keyName;
                size_t keyPos = line.find("Key=");
                if (keyPos != std::string::npos) {
                    size_t start = keyPos + 4;
                    size_t end = line.find_first_of(",)", start);
                    keyName = line.substr(start, (end == std::string::npos) ? std::string::npos : (end - start));
                }

                if (!actionName.empty() && !keyName.empty()) {
                    if (actionKeys.find(actionName) == actionKeys.end()) {
                        actionOrder.push_back(actionName);
                    }
                    actionKeys[actionName].push_back(keyName);
                }
            } else if (line.find("AxisMappings") != std::string::npos) {
                std::string axisName;
                size_t namePos = line.find("AxisName=\"");
                if (namePos != std::string::npos) {
                    size_t start = namePos + 10;
                    size_t end = line.find('"', start);
                    if (end != std::string::npos) {
                        axisName = line.substr(start, end - start);
                    }
                }

                float scale = 1.0f;
                size_t scalePos = line.find("Scale=");
                if (scalePos != std::string::npos) {
                    size_t start = scalePos + 6;
                    size_t end = line.find_first_of(",)", start);
                    std::string scaleStr = line.substr(start, (end == std::string::npos) ? std::string::npos : (end - start));
                    try { scale = std::stof(scaleStr); } catch (...) {}
                }

                std::string keyName;
                size_t keyPos = line.find("Key=");
                if (keyPos != std::string::npos) {
                    size_t start = keyPos + 4;
                    size_t end = line.find_first_of(",)", start);
                    keyName = line.substr(start, (end == std::string::npos) ? std::string::npos : (end - start));
                }

                if (!axisName.empty() && !keyName.empty()) {
                    if (axesMap.find(axisName) == axesMap.end()) {
                        axisOrder.push_back(axisName);
                    }
                    auto& ax = axesMap[axisName];
                    if (keyName.find("Gamepad_") == 0) {
                        ax.GamepadAxis = keyName.substr(8);
                        if (std::abs(scale) > 0.001f) ax.Scale = std::abs(scale);
                    } else if (keyName.find("Gamepad") == 0 && (keyName.find("Left") != std::string::npos || keyName.find("Right") != std::string::npos)) {
                        ax.GamepadAxis = keyName;
                        if (std::abs(scale) > 0.001f) ax.Scale = std::abs(scale);
                    } else if (scale > 0.0f) {
                        ax.Positive = keyName;
                        ax.Scale = scale;
                    } else if (scale < 0.0f) {
                        ax.Negative = keyName;
                    } else {
                        ax.Positive = keyName;
                    }
                }
            }
        }

        for (const auto& actName : actionOrder) {
            nlohmann::json act;
            act["name"] = actName;
            act["keys"] = actionKeys[actName];
            j["actions"].push_back(act);
        }

        for (const auto& axName : axisOrder) {
            const auto& data = axesMap[axName];
            nlohmann::json ax;
            ax["name"] = axName;
            ax["positive"] = data.Positive;
            ax["negative"] = data.Negative;
            ax["gamepad_axis"] = data.GamepadAxis;
            ax["scale"] = data.Scale;
            j["axes"].push_back(ax);
        }

        return j;
    }

    std::string ProjectManager::ConvertInputJsonToIni(const nlohmann::json& j) {
        std::ostringstream ss;
        ss << "[/Script/Engine.InputSettings]\n";

        if (j.contains("actions") && j["actions"].is_array()) {
            for (const auto& act : j["actions"]) {
                std::string name = act.value("name", "");
                if (name.empty()) continue;
                if (act.contains("keys") && act["keys"].is_array()) {
                    for (const auto& k : act["keys"]) {
                        std::string keyStr = k.get<std::string>();
                        ss << "+ActionMappings=(ActionName=\"" << name << "\",bShift=False,bCtrl=False,bAlt=False,bCmd=False,Key=" << keyStr << ")\n";
                    }
                }
            }
        }

        ss << "\n";

        if (j.contains("axes") && j["axes"].is_array()) {
            for (const auto& axis : j["axes"]) {
                std::string name = axis.value("name", "");
                if (name.empty()) continue;
                std::string pos = axis.value("positive", "");
                std::string neg = axis.value("negative", "");
                std::string gpAxis = axis.value("gamepad_axis", "");
                float scale = axis.value("scale", 1.0f);

                char scaleBuf[32];
                snprintf(scaleBuf, sizeof(scaleBuf), "%.6f", scale);
                char negScaleBuf[32];
                snprintf(negScaleBuf, sizeof(negScaleBuf), "%.6f", -scale);

                if (!pos.empty()) {
                    ss << "+AxisMappings=(AxisName=\"" << name << "\",Scale=" << scaleBuf << ",Key=" << pos << ")\n";
                }
                if (!neg.empty()) {
                    ss << "+AxisMappings=(AxisName=\"" << name << "\",Scale=" << negScaleBuf << ",Key=" << neg << ")\n";
                }
                if (!gpAxis.empty() && gpAxis != "None") {
                    std::string keyName = (gpAxis.find("Gamepad_") == 0) ? gpAxis : ("Gamepad_" + gpAxis);
                    ss << "+AxisMappings=(AxisName=\"" << name << "\",Scale=" << scaleBuf << ",Key=" << keyName << ")\n";
                }
            }
        }

        return ss.str();
    }

    void ProjectManager::SetupDefaultInputProfile(const std::string& projectDir) {
        std::filesystem::path root(projectDir);
        std::error_code ec;
        std::filesystem::create_directories(root / "Config", ec);
        std::filesystem::create_directories(root / "Content", ec);

        std::filesystem::path iniPath = root / "Config" / "DefaultInput.ini";
        std::filesystem::path jsonPath = root / "Config" / "InputMappings.json";
        std::filesystem::path inputPath = root / "Content" / "ProjectInput.input";

        auto defaultJson = GetDefaultInputConfigJson();
        std::string jsonDump = defaultJson.dump(4);
        std::string iniContent = ConvertInputJsonToIni(defaultJson);

        if (!std::filesystem::exists(iniPath)) {
            std::ofstream out(iniPath);
            if (out.is_open()) out << iniContent;
        }

        if (!std::filesystem::exists(jsonPath)) {
            std::ofstream out(jsonPath);
            if (out.is_open()) out << jsonDump;
        }

        if (!std::filesystem::exists(inputPath)) {
            std::ofstream out(inputPath);
            if (out.is_open()) out << jsonDump;
        }
    }

    void ProjectManager::LoadInputProfile(const std::string& projectDir) {
        std::filesystem::path root(projectDir);
        std::filesystem::path iniPath = root / "Config" / "DefaultInput.ini";
        std::filesystem::path jsonPath = root / "Config" / "InputMappings.json";
        std::filesystem::path inputPath = root / "Content" / "ProjectInput.input";

        nlohmann::json j;
        bool loaded = false;

        if (std::filesystem::exists(jsonPath)) {
            std::ifstream file(jsonPath);
            if (file.is_open()) {
                try { file >> j; loaded = true; } catch (...) {}
            }
        }
        if (!loaded && std::filesystem::exists(inputPath)) {
            std::ifstream file(inputPath);
            if (file.is_open()) {
                try { file >> j; loaded = true; } catch (...) {}
            }
        }
        if (!loaded && std::filesystem::exists(iniPath)) {
            std::ifstream file(iniPath);
            if (file.is_open()) {
                std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                j = ParseInputIniToJson(content);
                loaded = true;
            }
        }

        if (!loaded || (!j.contains("actions") && !j.contains("axes"))) {
            SetupDefaultInputProfile(projectDir);
            j = GetDefaultInputConfigJson();
        }

        // Apply to Input runtime
        if (j.contains("actions") && j["actions"].is_array()) {
            for (const auto& act : j["actions"]) {
                std::string name = act.value("name", "");
                if (name.empty()) continue;
                Input::ClearActionMapping(name);
                if (act.contains("keys") && act["keys"].is_array()) {
                    for (const auto& k : act["keys"]) {
                        std::string keyStr = k.get<std::string>();
                        if (keyStr.find("GamepadButton") == 0 || keyStr.find("Gamepad_") == 0) {
                            Input::AddGamepadActionMapping(name, ParseGamepadButton(keyStr));
                        } else {
                            KeyCode kc = ParseKeyCode(keyStr);
                            if (kc != KeyCode::Unknown) {
                                Input::AddActionMapping(name, kc);
                            }
                        }
                    }
                }
            }
        }

        if (j.contains("axes") && j["axes"].is_array()) {
            for (const auto& axis : j["axes"]) {
                std::string name = axis.value("name", "");
                if (name.empty()) continue;
                Input::ClearAxisMapping(name);
                std::string posStr = axis.value("positive", "");
                std::string negStr = axis.value("negative", "");
                std::string gpAxisStr = axis.value("gamepad_axis", "None");
                float scale = axis.value("scale", 1.0f);

                KeyCode posKey = ParseKeyCode(posStr);
                KeyCode negKey = ParseKeyCode(negStr);
                if (posKey != KeyCode::Unknown || negKey != KeyCode::Unknown) {
                    Input::AddAxisMapping(name, posKey, negKey);
                }
                if (gpAxisStr != "None" && !gpAxisStr.empty()) {
                    Input::AddGamepadAxisMapping(name, ParseGamepadAxis(gpAxisStr), scale);
                }
            }
        }
    }

    std::string ProjectManager::ResolveProjectInputConfigPath(const std::string& projectDir) {
        std::filesystem::path root(projectDir);
        std::filesystem::path inputPath = root / "Content" / "ProjectInput.input";
        std::filesystem::path jsonPath = root / "Config" / "InputMappings.json";
        std::filesystem::path iniPath = root / "Config" / "DefaultInput.ini";

        if (std::filesystem::exists(inputPath)) {
            return inputPath.string();
        }
        if (std::filesystem::exists(jsonPath)) {
            return jsonPath.string();
        }
        if (std::filesystem::exists(iniPath)) {
            return iniPath.string();
        }

        SetupDefaultInputProfile(projectDir);
        return inputPath.string();
    }

}
