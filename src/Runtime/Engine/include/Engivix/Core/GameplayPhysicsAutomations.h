#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include <memory>
#include <vector>
#include <string>

namespace Engivix {

    struct PhysicsPropSettings {
        float Density = 150.0f; // kg/m^3 for standard wood/plastic props
        float MinMass = 1.0f;
        float MaxMass = 1000.0f;
        float Friction = 0.6f;
        float Restitution = 0.2f;
        std::string DefaultImpactSound = "EngineContent/Sounds/Impact_Wood.wav";
        EPhysicalSurface SurfaceType = EPhysicalSurface::Wood;
    };

    struct CharacterSetupSettings {
        std::string CharacterName = "BP_ThirdPersonCharacter";
        glm::vec3 SpawnPosition = { 0.0f, 1.0f, 0.0f };
        float Mass = 75.0f;
        float MoveSpeed = 5.5f;
        float SprintSpeed = 9.5f;
        float CapsuleRadius = 0.4f;
        float CapsuleHeight = 1.8f;
        float SpringArmLength = 3.5f;
        glm::vec3 CameraSocketOffset = { 0.0f, 1.6f, 0.0f };
        std::string MovementBlueprintName = "BP_ThirdPersonCharacter";
        std::string MovementScriptName = "ThirdPersonCharacterScript";
        std::string BlueprintAssetPath = "";
        bool UseSkeletalMesh = false;
        std::string SkeletalMeshPath = "EngineContent/models/Characters/Mannequin/EngivixMannequin.glb";
        std::string IdleAnimPath = "";
        std::string WalkAnimPath = "";
        std::string RunAnimPath = "";
        std::string JumpAnimPath = "";

        // HUD / UI
        bool EnableHUD = true;
        std::string HUDAssetPath = "";
    };

    struct FirstPersonSetupSettings {
        std::string RigName = "FirstPersonRig";
        glm::vec3 SpawnPosition = { 0.0f, 1.0f, 0.0f };
        float Mass = 75.0f;
        float MoveSpeed = 6.0f;
        float SprintSpeed = 11.0f;
        float CapsuleRadius = 0.4f;
        float CapsuleHeight = 1.8f;
        float EyeHeight = 1.65f;
        std::string ScriptName = "FirstPersonRigScript";
    };

    struct VehicleSetupSettings {
        std::string VehicleName = "VehicleRig";
        glm::vec3 SpawnPosition = { 0.0f, 1.0f, 0.0f };
        float Mass = 1400.0f;
        float MaxSpeed = 48.0f;
        float Acceleration = 16.0f;
        float BrakeForce = 22.0f;
        std::string ScriptName = "VehicleRigScript";
    };

    struct TargetDummySettings {
        std::string Name = "TargetDummy";
        glm::vec3 SpawnPosition = { -2.5f, 1.5f, 8.5f };
        float MaxHealth = 150.0f;
        float MaxPoise = 70.0f;
        float CapsuleRadius = 0.4f;
        float CapsuleHeight = 1.8f;
        bool IsPatrol = false;
        bool EnableCombatAI = false;
        float AggroRadius = 12.0f;
        float AttackDamage = 25.0f;
        std::vector<glm::vec3> PatrolWaypoints = {};
        std::string MeshPath = "EngineContent/models/Cylinder.glb";
        std::string MaterialPath = "EngineContent/materials/Default.exmat";
        bool EnableHealthBar = true;
        std::string ImpactSound = "EngineContent/Sounds/Impact_Wood.wav";
        EPhysicalSurface SurfaceType = EPhysicalSurface::Wood;
    };

    struct PlaygroundSetupSettings {
        glm::vec3 Origin = { 0.0f, 0.0f, 0.0f };
        bool IncludeStairs = true;
        bool IncludeElevatedTerrace = true;
        bool IncludeSlopeRamp = true;
        bool IncludeJumpingPlatforms = true;
        bool IncludePushableCrates = true;
        bool IncludeObstacles = true;
        bool IncludeTargetDummy = true;
        bool IncludeCombatEnemy = true;
        bool IncludeMovingPlatforms = true;
        bool IncludeCrouchTunnel = true;
        std::string MeshPath = "EngineContent/models/Cube.glb";
        std::string MaterialPath = "EngineContent/materials/Default.exmat";
    };

    class ENGIVIX_API GameplayPhysicsAutomations {
    public:
        // Converts an existing entity into a full Physics Prop
        static bool ConvertToPhysicsProp(
            std::shared_ptr<Scene> scene,
            entt::entity entity,
            const PhysicsPropSettings& settings = PhysicsPropSettings{},
            bool createUndo = true
        );

        // Converts a list of entities into Physics Props
        static std::vector<entt::entity> ConvertEntitiesToPhysicsProps(
            std::shared_ptr<Scene> scene,
            const std::vector<entt::entity>& entities,
            const PhysicsPropSettings& settings = PhysicsPropSettings{}
        );

        // Ensures the BP_ThirdPersonCharacter.exbp asset exists in project or content directory,
        // creates and registers it if not, and returns its file path and AssetHandle.
        static std::string EnsureThirdPersonBlueprintAsset(
            const std::string& preferredDirectory = "",
            AssetHandle* outHandle = nullptr
        );

        // Returns the default JSON specification for the player HUD (HealthBar, StaminaBar, Crosshair)
        static std::string GetDefaultPlayerHUDJSON();

        // Ensures the PlayerHUD.exui asset exists on disk and returns its path
        static std::string EnsurePlayerHUDAsset(const std::string& preferredPath = "");

        // Exports a complete self-contained Third-Person project template (template.json,
        // Content/Blueprints/BP_ThirdPersonCharacter.exbp, Content/UI/PlayerHUD.exui,
        // and Content/Levels/Default.exlvl) into templateRootDir.
        static bool ExportThirdPersonTemplate(const std::string& templateRootDir);

        // 1. Sets up a Third-Person Character Rig with AAA Camera, Movement, GAS, and Footsteps
        static Entity SetupThirdPersonCharacter(
            std::shared_ptr<Scene> scene,
            const CharacterSetupSettings& settings = CharacterSetupSettings{},
            bool createUndo = true
        );

        // 2. Sets up a First-Person Rig with Head-bob, FOV Kick, GAS, and Footsteps
        static Entity SetupFirstPersonRig(
            std::shared_ptr<Scene> scene,
            const FirstPersonSetupSettings& settings = FirstPersonSetupSettings{},
            bool createUndo = true
        );

        // 3. Sets up a 4-Wheel Physics Vehicle Rig with Engine Sound, Chase Camera, and GAS
        static Entity SetupVehicleRig(
            std::shared_ptr<Scene> scene,
            const VehicleSetupSettings& settings = VehicleSetupSettings{},
            bool createUndo = true
        );

        // 4. Sets up a Platformer Playground (Stairs, Elevated Terrace, Slope Ramp, Jump Platforms, Pushable Crates, Hurdles)
        static void SetupPlatformerPlayground(
            std::shared_ptr<Scene> scene,
            const PlaygroundSetupSettings& settings = PlaygroundSetupSettings{},
            bool createUndo = true
        );

        // 5. Sets up an Interactive Target Dummy or Patrol AI with Combat, Hurtboxes, Health Bar, and Crate Physics Reactions
        static Entity SetupTargetDummy(
            std::shared_ptr<Scene> scene,
            const TargetDummySettings& settings = TargetDummySettings{},
            bool createUndo = true
        );

        // Legacy / Quick Alias for Third-Person
        static Entity SetupPlayerCharacter(
            std::shared_ptr<Scene> scene,
            const CharacterSetupSettings& settings = CharacterSetupSettings{},
            bool createUndo = true
        ) {
            return SetupThirdPersonCharacter(scene, settings, createUndo);
        }

        // Calculates estimated mass from box half-extents and physical density
        static float CalculateAutoMass(const glm::vec3& boxHalfExtents, float density = 150.0f, float minMass = 1.0f, float maxMass = 1000.0f);
    };

}
