#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/KeyCodes.h"
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace Engivix {

    struct ENG_EDITOR_SUPPORT_API ProjectValidationReport {
        bool Valid = false;
        std::string ProjectPath;
        std::string ProjectName;
        std::string Language;
        std::string StartupLevel;
        int CheckedFiles = 0;
        std::vector<std::string> Errors;
        std::vector<std::string> Warnings;

        nlohmann::json ToJson() const;
    };

    struct ENG_EDITOR_SUPPORT_API PlaytestInputEvent {
        enum class ActionType { Key, MouseButton, MouseMove };
        ActionType Type = ActionType::Key;
        KeyCode Code = KeyCode::Unknown;
        int StartFrame = 0;
        int EndFrame = 0;
        float MouseX = 0.0f;
        float MouseY = 0.0f;
    };

    struct ENG_EDITOR_SUPPORT_API HeadlessPlaytestRequest {
        std::string ProjectPath;
        std::string LevelOverride;
        int Frames = 60;
        float FixedDeltaTime = 1.0f / 60.0f;
        std::vector<PlaytestInputEvent> Inputs;
    };

    struct ENG_EDITOR_SUPPORT_API PlaytestEntitySnapshot {
        uint32_t EntityID = 0;
        std::string Tag;
        glm::vec3 Position{0.0f};
        glm::vec3 WorldPosition{0.0f};
        glm::vec3 Rotation{0.0f};
        glm::vec3 Scale{1.0f};
        glm::vec3 Forward{0.0f, 0.0f, -1.0f};
        glm::vec3 Up{0.0f, 1.0f, 0.0f};
        glm::vec3 LinearVelocity{0.0f};
        bool HasCamera = false;
        bool IsPrimaryCamera = false;
        std::string ProjectionType;
        float FovDeg = 0.0f;
        float OrthoSize = 0.0f;
        float NearClip = 0.0f;
        float FarClip = 0.0f;
        bool HasScript = false;
        bool ScriptError = false;
        bool HasPhysicsBody = false;
        bool HasMeshRenderer = false;
    };

    struct ENG_EDITOR_SUPPORT_API HeadlessPlaytestReport {
        bool Success = false;
        std::string ProjectPath;
        std::string LoadedLevel;
        int SimulatedFrames = 0;
        float SimulatedSeconds = 0.0f;
        size_t EntityCountStart = 0;
        size_t EntityCountEnd = 0;
        bool HasPrimaryCamera = false;
        std::vector<std::string> Errors;
        std::vector<std::string> Warnings;
        std::vector<std::string> ScreenMessages;
        std::vector<PlaytestEntitySnapshot> Entities;

        nlohmann::json ToJson() const;
    };

    struct ENG_EDITOR_SUPPORT_API CreateProjectRequest {
        std::string ParentDir;
        std::string ProjectName;
        std::string TemplateName = "Empty";
        std::string Mode = "3D";
    };

    struct ENG_EDITOR_SUPPORT_API CreateProjectReport {
        bool Success = false;
        std::string ProjectPath;
        std::string ProjectDir;
        std::string TemplateUsed;
        std::vector<std::string> Errors;

        nlohmann::json ToJson() const;
    };

    struct ENG_EDITOR_SUPPORT_API PackageProjectRequest {
        std::string ProjectPath;
        std::string OutputDir;
        std::string BinDirOverride;
        std::string BuildConfiguration; // "", "Development", "Shipping", "Both"
        bool SkipValidation = false;
    };

    struct ENG_EDITOR_SUPPORT_API PackageProjectReport {
        bool Success = false;
        std::string ProjectPath;
        std::string OutputDir;
        std::string ExecutablePath;
        std::string Configuration;
        size_t CopiedFiles = 0;
        size_t PrewarmedShaders = 0;
        std::vector<std::string> PakArchives;
        std::vector<std::string> Errors;

        nlohmann::json ToJson() const;
    };

    class ENG_EDITOR_SUPPORT_API AIProjectToolkit {
    public:
        static nlohmann::json DumpSchemaJson();
        static bool WriteSchemaToFile(const std::string& outputPath);

        static CreateProjectReport CreateProject(const CreateProjectRequest& request);
        static ProjectValidationReport ValidateProject(const std::string& projectPath);

        static std::vector<PlaytestInputEvent> ParseInputSpec(const std::string& spec);
        static HeadlessPlaytestReport RunHeadlessPlaytest(const HeadlessPlaytestRequest& request);

        static PackageProjectReport PackageProject(const PackageProjectRequest& request);

        /// Installs or updates modular project-level AI skills (.agents/skills/<name>/SKILL.md)
        /// and AGENTS.md inside projectDir. Returns number of skill directories installed.
        static size_t InstallProjectAISkills(
            const std::filesystem::path& projectDir,
            const std::string& projectName,
            const std::string& language = "Lua",
            bool overwriteExisting = true
        );
    };

}
