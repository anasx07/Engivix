#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/Gameplay/FirstPersonRigScript.h"
#include "Engivix/Gameplay/VehicleRigScript.h"
#include "Engivix/Gameplay/TargetDummyScript.h"
#include "Engivix/Gameplay/MovingPlatformScript.h"
#include "Engivix/AI/BehaviorTree.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>

namespace Engivix {

    class ConvertPhysicsPropCommand : public ICommand {
    public:
        ConvertPhysicsPropCommand(std::shared_ptr<Scene> scene, entt::entity entity, const PhysicsPropSettings& settings)
            : m_Scene(scene), m_Entity(entity), m_Settings(settings) {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                m_HadRigidbody = m_Scene->GetRegistry().all_of<RigidbodyComponent>(m_Entity);
                if (m_HadRigidbody) m_OldRigidbody = m_Scene->GetRegistry().get<RigidbodyComponent>(m_Entity);

                m_HadBoxCollider = m_Scene->GetRegistry().all_of<BoxColliderComponent>(m_Entity);
                if (m_HadBoxCollider) m_OldBoxCollider = m_Scene->GetRegistry().get<BoxColliderComponent>(m_Entity);

                m_HadAudioSource = m_Scene->GetRegistry().all_of<AudioSourceComponent>(m_Entity);
                if (m_HadAudioSource) m_OldAudioSource = m_Scene->GetRegistry().get<AudioSourceComponent>(m_Entity);

                m_HadImpactSound = m_Scene->GetRegistry().all_of<PhysicsImpactSoundComponent>(m_Entity);
                if (m_HadImpactSound) m_OldImpactSound = m_Scene->GetRegistry().get<PhysicsImpactSoundComponent>(m_Entity);

                m_HadPhysicalMaterial = m_Scene->GetRegistry().all_of<PhysicalMaterialComponent>(m_Entity);
                if (m_HadPhysicalMaterial) m_OldPhysicalMaterial = m_Scene->GetRegistry().get<PhysicalMaterialComponent>(m_Entity);
            }
        }

        void Execute() override {
            if (!m_Scene || !m_Scene->GetRegistry().valid(m_Entity)) return;

            Entity entity{ m_Entity, m_Scene.get() };

            // 1. RigidbodyComponent (Dynamic)
            if (!entity.HasComponent<RigidbodyComponent>()) {
                entity.AddComponent<RigidbodyComponent>();
            }
            auto& rb = entity.GetComponent<RigidbodyComponent>();
            rb.Type = RigidbodyComponent::BodyType::Dynamic;
            rb.GravityEnabled = true;
            rb.LinearDamping = 0.05f;
            rb.AngularDamping = 0.05f;

            // 2. Auto-Collision fitting
            glm::vec3 halfExtents = { 0.5f, 0.5f, 0.5f };
            if (entity.HasComponent<TransformComponent>()) {
                halfExtents = glm::max(glm::abs(entity.GetComponent<TransformComponent>().Scale) * 0.5f, glm::vec3(0.05f));
            }

            if (!entity.HasComponent<BoxColliderComponent>() &&
                !entity.HasComponent<SphereColliderComponent>() &&
                !entity.HasComponent<CapsuleColliderComponent>() &&
                !entity.HasComponent<MeshColliderComponent>()) {
                auto& box = entity.AddComponent<BoxColliderComponent>();
                box.Size = halfExtents;
                box.Offset = glm::vec3(0.0f);
                box.Friction = m_Settings.Friction;
                box.Restitution = m_Settings.Restitution;
            } else if (entity.HasComponent<BoxColliderComponent>()) {
                halfExtents = entity.GetComponent<BoxColliderComponent>().Size;
            }

            // 3. Physical Mass calculation from volume and density
            float mass = GameplayPhysicsAutomations::CalculateAutoMass(
                halfExtents, m_Settings.Density, m_Settings.MinMass, m_Settings.MaxMass
            );
            rb.Mass = mass;

            // 4. Sound FX on impact automation
            if (!entity.HasComponent<AudioSourceComponent>()) {
                auto& asc = entity.AddComponent<AudioSourceComponent>();
                asc.SoundPath = m_Settings.DefaultImpactSound;
                asc.Is3D = true;
                asc.Volume = 0.85f;
                asc.MinDistance = 1.0f;
                asc.MaxDistance = 25.0f;
                asc.IsLooping = false;
                asc.IsPlaying = false;
            }

            if (!entity.HasComponent<PhysicsImpactSoundComponent>()) {
                auto& impact = entity.AddComponent<PhysicsImpactSoundComponent>();
                impact.SoundPath = m_Settings.DefaultImpactSound;
                impact.SurfaceType = m_Settings.SurfaceType;
                impact.MinImpactVelocity = 1.0f;
                impact.MaxImpactVelocity = 15.0f;
                impact.VolumeScale = 1.0f;
                impact.Cooldown = 0.12f;
            }

            if (!entity.HasComponent<PhysicalMaterialComponent>()) {
                auto& pm = entity.AddComponent<PhysicalMaterialComponent>();
                pm.SurfaceType = m_Settings.SurfaceType;
                pm.Friction = m_Settings.Friction;
                pm.Restitution = m_Settings.Restitution;
                pm.Density = m_Settings.Density;
            }
        }

        void Undo() override {
            if (!m_Scene || !m_Scene->GetRegistry().valid(m_Entity)) return;

            Entity entity{ m_Entity, m_Scene.get() };

            if (!m_HadRigidbody) {
                entity.RemoveComponent<RigidbodyComponent>();
            } else {
                entity.GetComponent<RigidbodyComponent>() = m_OldRigidbody;
            }

            if (!m_HadBoxCollider) {
                entity.RemoveComponent<BoxColliderComponent>();
            } else {
                entity.GetComponent<BoxColliderComponent>() = m_OldBoxCollider;
            }

            if (!m_HadAudioSource) {
                entity.RemoveComponent<AudioSourceComponent>();
            } else {
                entity.GetComponent<AudioSourceComponent>() = m_OldAudioSource;
            }

            if (!m_HadImpactSound) {
                entity.RemoveComponent<PhysicsImpactSoundComponent>();
            } else {
                entity.GetComponent<PhysicsImpactSoundComponent>() = m_OldImpactSound;
            }

            if (!m_HadPhysicalMaterial) {
                entity.RemoveComponent<PhysicalMaterialComponent>();
            } else {
                entity.GetComponent<PhysicalMaterialComponent>() = m_OldPhysicalMaterial;
            }
        }

    private:
        std::shared_ptr<Scene> m_Scene;
        entt::entity m_Entity;
        PhysicsPropSettings m_Settings;

        bool m_HadRigidbody = false;
        RigidbodyComponent m_OldRigidbody;

        bool m_HadBoxCollider = false;
        BoxColliderComponent m_OldBoxCollider;

        bool m_HadAudioSource = false;
        AudioSourceComponent m_OldAudioSource;

        bool m_HadImpactSound = false;
        PhysicsImpactSoundComponent m_OldImpactSound;

        bool m_HadPhysicalMaterial = false;
        PhysicalMaterialComponent m_OldPhysicalMaterial;
    };

    float GameplayPhysicsAutomations::CalculateAutoMass(
        const glm::vec3& boxHalfExtents, float density, float minMass, float maxMass
    ) {
        glm::vec3 dimensions = boxHalfExtents * 2.0f;
        float volume = dimensions.x * dimensions.y * dimensions.z;
        float mass = volume * density;
        return glm::clamp(mass, minMass, maxMass);
    }

    bool GameplayPhysicsAutomations::ConvertToPhysicsProp(
        std::shared_ptr<Scene> scene,
        entt::entity entity,
        const PhysicsPropSettings& settings,
        bool createUndo
    ) {
        if (!scene || !scene->GetRegistry().valid(entity)) return false;

        auto cmd = std::make_shared<ConvertPhysicsPropCommand>(scene, entity, settings);
        if (createUndo) {
            CommandHistory::ExecuteCommand(cmd);
        } else {
            cmd->Execute();
        }
        return true;
    }

    std::vector<entt::entity> GameplayPhysicsAutomations::ConvertEntitiesToPhysicsProps(
        std::shared_ptr<Scene> scene,
        const std::vector<entt::entity>& entities,
        const PhysicsPropSettings& settings
    ) {
        std::vector<entt::entity> converted;
        if (!scene || entities.empty()) return converted;

        std::vector<std::shared_ptr<ICommand>> commands;
        for (auto entID : entities) {
            if (scene->GetRegistry().valid(entID)) {
                commands.push_back(std::make_shared<ConvertPhysicsPropCommand>(scene, entID, settings));
                converted.push_back(entID);
            }
        }

        if (!commands.empty()) {
            auto composite = std::make_shared<CompositeCommand>(
                commands, "Convert " + std::to_string(commands.size()) + " Entities to Physics Props"
            );
            CommandHistory::ExecuteCommand(composite);
        }

        return converted;
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // 1. Third-Person Character Rig (AAA Camera, Movement, GAS & Footsteps)
    // ─────────────────────────────────────────────────────────────────────────────
    std::string GameplayPhysicsAutomations::EnsureThirdPersonBlueprintAsset(
        const std::string& preferredDirectory,
        AssetHandle* outHandle
    ) {
        std::filesystem::path bpDir;
        if (!preferredDirectory.empty()) {
            std::filesystem::path prefPath(preferredDirectory);
            if (prefPath.extension() == ".exbp") {
                bpDir = prefPath.parent_path();
            } else if (prefPath.filename() == "Content" || prefPath.filename() == "assets") {
                bpDir = prefPath / "Blueprints";
            } else {
                bpDir = prefPath;
            }
        } else {
            std::string projectRoot = VFS::GetActiveProjectRoot();
            if (!projectRoot.empty()) {
                bpDir = std::filesystem::path(projectRoot) / "Content" / "Blueprints";
            } else if (std::filesystem::exists("Content")) {
                bpDir = std::filesystem::path("Content") / "Blueprints";
            } else if (std::filesystem::exists("assets")) {
                bpDir = std::filesystem::path("assets") / "Blueprints";
            } else {
                bpDir = std::filesystem::path("Content") / "Blueprints";
            }
        }

        std::error_code ec;
        std::filesystem::create_directories(bpDir, ec);

        std::filesystem::path bpFilePath = bpDir / "BP_ThirdPersonCharacter.exbp";
        std::string bpPathStr = bpFilePath.lexically_normal().generic_string();

        Ref<BlueprintAsset> bpAsset = nullptr;

        // 1. Check if asset already exists on disk
        if (std::filesystem::exists(bpFilePath)) {
            bpAsset = CreateRef<BlueprintAsset>();
            if (BlueprintSerializer::Deserialize(bpPathStr, bpAsset)) {
                ENG_CORE_INFO("Found existing Third-Person Character Blueprint: {}", bpPathStr);
                // Sanitize camera components to ensure no 3D mesh is assigned to a camera
                bool modified = false;
                for (auto& comp : bpAsset->Components) {
                    if (comp.Type == ComponentType::Camera && (!comp.AssetPath.empty() || !comp.MaterialPath.empty())) {
                        comp.AssetPath = "";
                        comp.MaterialPath = "";
                        modified = true;
                    }
                }
                if (bpAsset->EditorData.find("character_sprint") == std::string::npos ||
                    bpAsset->EditorData.find("add_controller_yaw_input") == std::string::npos) {
                    bpAsset = nullptr; // trigger regeneration with full updated graph & variables
                } else if (modified) {
                    BlueprintSerializer::Serialize(bpPathStr, bpAsset);
                }
            } else {
                bpAsset = nullptr;
            }
        }

        // 2. If it does not exist, create the AAA Third-Person Character Blueprint
        if (!bpAsset) {
            bpAsset = CreateRef<BlueprintAsset>();
            bpAsset->BlueprintName = "BP_ThirdPersonCharacter";
            bpAsset->Version = 2;

            // Body: Cylinder
            BlueprintAsset::BlueprintComponentNode bodyNode;
            bodyNode.Id = UUID();
            bodyNode.Name = "Mesh_Body";
            bodyNode.Type = ComponentType::StaticMesh;
            bodyNode.AssetPath = "EngineContent/models/Cylinder.glb";
            bodyNode.MaterialPath = "EngineContent/materials/Default.exmat";
            bodyNode.Position = { 0.0f, 0.7f, 0.0f };
            bodyNode.Rotation = { 0.0f, 0.0f, 0.0f };
            bodyNode.Scale = { 0.7f, 1.1f, 0.7f };
            bodyNode.ParentId = 0;
            bpAsset->Components.push_back(bodyNode);

            // Head: Sphere
            BlueprintAsset::BlueprintComponentNode headNode;
            headNode.Id = UUID();
            headNode.Name = "Mesh_Head";
            headNode.Type = ComponentType::StaticMesh;
            headNode.AssetPath = "EngineContent/models/Sphere.glb";
            headNode.MaterialPath = "EngineContent/materials/Default.exmat";
            headNode.Position = { 0.0f, 1.45f, 0.0f };
            headNode.Rotation = { 0.0f, 0.0f, 0.0f };
            headNode.Scale = { 0.42f, 0.42f, 0.42f };
            headNode.ParentId = 0;
            bpAsset->Components.push_back(headNode);

            // Visor: Cube
            BlueprintAsset::BlueprintComponentNode visorNode;
            visorNode.Id = UUID();
            visorNode.Name = "Mesh_Visor";
            visorNode.Type = ComponentType::StaticMesh;
            visorNode.AssetPath = "EngineContent/models/Cube.glb";
            visorNode.MaterialPath = "EngineContent/materials/Default.exmat";
            visorNode.Position = { 0.0f, 1.45f, -0.22f };
            visorNode.Rotation = { 0.0f, 0.0f, 0.0f };
            visorNode.Scale = { 0.25f, 0.10f, 0.12f };
            visorNode.ParentId = 0;
            bpAsset->Components.push_back(visorNode);

            // Camera: Camera component (pure camera without static mesh)
            BlueprintAsset::BlueprintComponentNode camNode;
            camNode.Id = UUID();
            camNode.Name = "ThirdPerson_Camera";
            camNode.Type = ComponentType::Camera;
            camNode.AssetPath = "";
            camNode.MaterialPath = "";
            camNode.Position = { 0.0f, 1.6f, 3.5f };
            camNode.Rotation = { 0.0f, 0.0f, 0.0f };
            camNode.Scale = { 1.0f, 1.0f, 1.0f };
            camNode.ParentId = 0;
            bpAsset->Components.push_back(camNode);

            // Variables: Movement, Camera, Stats
            auto addVar = [&](const std::string& name, BlueprintVariableType type, const std::string& defVal, const std::string& cat, const std::string& tooltip) {
                BlueprintVariable var;
                var.Id = UUID();
                var.Name = name;
                var.Type = type;
                var.DefaultValue = defVal;
                var.Category = cat;
                var.Tooltip = tooltip;
                var.IsInstanceEditable = true;
                bpAsset->Variables.push_back(var);
            };

            addVar("WalkSpeed", BlueprintVariableType::Float, "5.5", "Movement", "Walking movement speed in m/s");
            addVar("SprintSpeed", BlueprintVariableType::Float, "9.5", "Movement", "Sprinting movement speed in m/s");
            addVar("JumpForce", BlueprintVariableType::Float, "7.5", "Movement", "Vertical jump impulse");
            addVar("CameraArmLength", BlueprintVariableType::Float, "3.5", "Camera", "Target camera spring arm distance");
            addVar("MouseSensitivity", BlueprintVariableType::Float, "0.18", "Camera", "Mouse look sensitivity");
            addVar("Health", BlueprintVariableType::Float, "100.0", "Stats", "Current character health points");
            addVar("Stamina", BlueprintVariableType::Float, "100.0", "Stats", "Current character stamina points");
            addVar("MaxStamina", BlueprintVariableType::Float, "100.0", "Stats", "Maximum character stamina points");
            addVar("IsSprinting", BlueprintVariableType::Bool, "false", "Movement", "Whether character is currently sprinting");

            for (const auto& comp : bpAsset->Components) {
                BlueprintVariable compVar;
                compVar.Id = UUID();
                compVar.Name = comp.Name;
                compVar.Type = BlueprintVariableType::Component;
                compVar.Category = "Components";
                bpAsset->Variables.push_back(compVar);
            }

            // Rich visual script graph with Movement, Jump & BeginPlay
            auto makeNode = [](const std::string& id, const std::string& type, const std::string& title, float x, float y,
                               const std::vector<std::pair<std::string, std::string>>& inPins,
                               const std::vector<std::pair<std::string, int>>& outPins) {
                nlohmann::json n;
                n["id"] = id;
                n["type"] = type;
                n["title"] = title;
                n["pos"] = { {"x", x}, {"y", y} };
                n["pos_x"] = x;
                n["pos_y"] = y;
                n["flags"] = {
                    {"isComment", false}, {"isReroute", false}, {"isPure", false},
                    {"isDev", false}, {"isExpanded", true}, {"hasBreakpoint", false}
                };
                n["inputPins"] = nlohmann::json::array();
                n["inputs"] = nlohmann::json::array();
                for (size_t i = 0; i < inPins.size(); ++i) {
                    nlohmann::json pin;
                    pin["id"] = id + "_in_" + std::to_string(i);
                    pin["name"] = inPins[i].first;
                    pin["defaultValue"] = inPins[i].second;
                    pin["direction"] = 0; // Input
                    pin["isSplit"] = false;
                    pin["isSubPin"] = false;
                    pin["isAdvanced"] = false;
                    n["inputPins"].push_back(pin);
                    n["inputs"].push_back(pin);
                }
                n["outputPins"] = nlohmann::json::array();
                n["outputs"] = nlohmann::json::array();
                for (size_t i = 0; i < outPins.size(); ++i) {
                    nlohmann::json pin;
                    pin["id"] = id + "_out_" + std::to_string(i);
                    pin["name"] = outPins[i].first;
                    pin["type"] = outPins[i].second;
                    pin["direction"] = 1; // Output
                    pin["isSplit"] = false;
                    pin["isSubPin"] = false;
                    pin["isAdvanced"] = false;
                    n["outputPins"].push_back(pin);
                    n["outputs"].push_back(pin);
                }
                return n;
            };

            auto makeLink = [](const std::string& startPin, const std::string& endPin) {
                nlohmann::json l;
                l["id"] = "link_" + startPin + "_" + endPin;
                l["startPin"] = startPin;
                l["endPin"] = endPin;
                return l;
            };

            nlohmann::json nodes = nlohmann::json::array();
            nlohmann::json links = nlohmann::json::array();

            // 1. BeginPlay Block
            nodes.push_back(makeNode("node_begin_play_1", "event_begin_play", "Event BeginPlay", 100.0f, 100.0f,
                {}, { {"Exec", 0} }));
            nodes.push_back(makeNode("node_print_ready", "print_string", "Print String", 380.0f, 100.0f,
                { {"Exec", ""}, {"In String", "BP_ThirdPersonCharacter ready!"}, {"Print to Screen", "true"}, {"Print to Log", "true"} },
                { {"Exec", 0} }));
            links.push_back(makeLink("node_begin_play_1_out_0", "node_print_ready_in_0"));

            // 2. Event Tick
            nodes.push_back(makeNode("node_tick_1", "event_tick", "Event Tick", 100.0f, 320.0f,
                {}, { {"Exec", 0}, {"Delta Seconds", 3} }));

            // 2b. Sprint & Stamina Block (LeftShift)
            nodes.push_back(makeNode("node_key_shift", "input_key_pressed", "Is Key Pressed", 100.0f, 500.0f,
                { {"Key", "LeftShift"} }, { {"Return", 1} }));
            nodes.push_back(makeNode("node_sprint_stamina", "character_sprint", "Update Sprint & Stamina", 380.0f, 320.0f,
                { {"Exec", ""}, {"Target", ""}, {"WantsSprint", "false"}, {"IsMoving", "true"},
                  {"WalkSpeed", "5.5"}, {"SprintSpeed", "9.5"}, {"DrainRate", "25.0"}, {"RegenRate", "20.0"}, {"DeltaTime", "0.016"} },
                { {"Exec", 0}, {"CurrentSpeed", 3}, {"IsSprinting", 1}, {"Stamina", 3}, {"StaminaRatio", 3} }));
            links.push_back(makeLink("node_tick_1_out_0", "node_sprint_stamina_in_0"));
            links.push_back(makeLink("node_key_shift_out_0", "node_sprint_stamina_in_2"));
            links.push_back(makeLink("node_tick_1_out_1", "node_sprint_stamina_in_8"));

            // 3. Forward Movement (W)
            nodes.push_back(makeNode("node_key_w", "input_key_pressed", "Is Key Pressed", 720.0f, 500.0f,
                { {"Key", "W"} }, { {"Return", 1} }));
            nodes.push_back(makeNode("node_branch_w", "branch", "Branch", 720.0f, 320.0f,
                { {"Exec", ""}, {"Condition", "false"} }, { {"True", 0}, {"False", 0} }));
            nodes.push_back(makeNode("node_move_fwd", "character_move", "Move Character Virtual", 980.0f, 250.0f,
                { {"Exec", ""}, {"Target", ""}, {"Velocity", "0,0,-5.5"}, {"Speed", "0.0"}, {"DeltaTime", "0.016"} }, { {"Exec", 0} }));
            links.push_back(makeLink("node_sprint_stamina_out_0", "node_branch_w_in_0"));
            links.push_back(makeLink("node_key_w_out_0", "node_branch_w_in_1"));
            links.push_back(makeLink("node_branch_w_out_0", "node_move_fwd_in_0"));
            links.push_back(makeLink("node_sprint_stamina_out_1", "node_move_fwd_in_3"));
            links.push_back(makeLink("node_tick_1_out_1", "node_move_fwd_in_4"));

            // 4. Backward Movement (S)
            nodes.push_back(makeNode("node_key_s", "input_key_pressed", "Is Key Pressed", 1260.0f, 500.0f,
                { {"Key", "S"} }, { {"Return", 1} }));
            nodes.push_back(makeNode("node_branch_s", "branch", "Branch", 1260.0f, 320.0f,
                { {"Exec", ""}, {"Condition", "false"} }, { {"True", 0}, {"False", 0} }));
            nodes.push_back(makeNode("node_move_bwd", "character_move", "Move Character Virtual", 1520.0f, 250.0f,
                { {"Exec", ""}, {"Target", ""}, {"Velocity", "0,0,5.5"}, {"Speed", "0.0"}, {"DeltaTime", "0.016"} }, { {"Exec", 0} }));
            links.push_back(makeLink("node_branch_w_out_1", "node_branch_s_in_0"));
            links.push_back(makeLink("node_key_s_out_0", "node_branch_s_in_1"));
            links.push_back(makeLink("node_branch_s_out_0", "node_move_bwd_in_0"));
            links.push_back(makeLink("node_sprint_stamina_out_1", "node_move_bwd_in_3"));
            links.push_back(makeLink("node_tick_1_out_1", "node_move_bwd_in_4"));

            // 5. Left Movement (A)
            nodes.push_back(makeNode("node_key_a", "input_key_pressed", "Is Key Pressed", 100.0f, 860.0f,
                { {"Key", "A"} }, { {"Return", 1} }));
            nodes.push_back(makeNode("node_branch_a", "branch", "Branch", 380.0f, 680.0f,
                { {"Exec", ""}, {"Condition", "false"} }, { {"True", 0}, {"False", 0} }));
            nodes.push_back(makeNode("node_move_left", "character_move", "Move Character Virtual", 640.0f, 620.0f,
                { {"Exec", ""}, {"Target", ""}, {"Velocity", "-5.5,0,0"}, {"Speed", "0.0"}, {"DeltaTime", "0.016"} }, { {"Exec", 0} }));
            links.push_back(makeLink("node_move_fwd_out_0", "node_branch_a_in_0"));
            links.push_back(makeLink("node_move_bwd_out_0", "node_branch_a_in_0"));
            links.push_back(makeLink("node_branch_s_out_1", "node_branch_a_in_0"));
            links.push_back(makeLink("node_key_a_out_0", "node_branch_a_in_1"));
            links.push_back(makeLink("node_branch_a_out_0", "node_move_left_in_0"));
            links.push_back(makeLink("node_sprint_stamina_out_1", "node_move_left_in_3"));
            links.push_back(makeLink("node_tick_1_out_1", "node_move_left_in_4"));

            // 6. Right Movement (D)
            nodes.push_back(makeNode("node_key_d", "input_key_pressed", "Is Key Pressed", 640.0f, 860.0f,
                { {"Key", "D"} }, { {"Return", 1} }));
            nodes.push_back(makeNode("node_branch_d", "branch", "Branch", 920.0f, 680.0f,
                { {"Exec", ""}, {"Condition", "false"} }, { {"True", 0}, {"False", 0} }));
            nodes.push_back(makeNode("node_move_right", "character_move", "Move Character Virtual", 1180.0f, 620.0f,
                { {"Exec", ""}, {"Target", ""}, {"Velocity", "5.5,0,0"}, {"Speed", "0.0"}, {"DeltaTime", "0.016"} }, { {"Exec", 0} }));
            links.push_back(makeLink("node_branch_a_out_1", "node_branch_d_in_0"));
            links.push_back(makeLink("node_key_d_out_0", "node_branch_d_in_1"));
            links.push_back(makeLink("node_branch_d_out_0", "node_move_right_in_0"));
            links.push_back(makeLink("node_sprint_stamina_out_1", "node_move_right_in_3"));
            links.push_back(makeLink("node_tick_1_out_1", "node_move_right_in_4"));

            // 7. Jump Block (Space)
            nodes.push_back(makeNode("node_key_space", "input_key_just_pressed", "Is Key Just Pressed", 100.0f, 1180.0f,
                { {"Key", "Space"} }, { {"Return", 1} }));
            nodes.push_back(makeNode("node_branch_jump", "branch", "Branch", 380.0f, 1040.0f,
                { {"Exec", ""}, {"Condition", "false"} }, { {"True", 0}, {"False", 0} }));
            nodes.push_back(makeNode("node_jump", "character_jump", "Jump Character Virtual", 640.0f, 1040.0f,
                { {"Exec", ""}, {"Target", ""}, {"JumpSpeed", "7.5"} }, { {"Exec", 0} }));
            links.push_back(makeLink("node_move_left_out_0", "node_branch_jump_in_0"));
            links.push_back(makeLink("node_move_right_out_0", "node_branch_jump_in_0"));
            links.push_back(makeLink("node_branch_d_out_1", "node_branch_jump_in_0"));
            links.push_back(makeLink("node_key_space_out_0", "node_branch_jump_in_1"));
            links.push_back(makeLink("node_branch_jump_out_0", "node_jump_in_0"));

            // 8. Camera Rotation / Look Block (Turn & LookUp)
            nodes.push_back(makeNode("node_axis_turn", "input_axis", "Get Axis Value", 100.0f, 1380.0f,
                { {"AxisName", "Turn"} }, { {"Return", 3} }));
            nodes.push_back(makeNode("node_yaw_input", "add_controller_yaw_input", "Add Controller Yaw Input", 380.0f, 1380.0f,
                { {"Exec", ""}, {"Val", "0.0"} }, { {"Exec", 0} }));
            nodes.push_back(makeNode("node_axis_lookup", "input_axis", "Get Axis Value", 100.0f, 1560.0f,
                { {"AxisName", "LookUp"} }, { {"Return", 3} }));
            nodes.push_back(makeNode("node_pitch_input", "add_controller_pitch_input", "Add Controller Pitch Input", 680.0f, 1380.0f,
                { {"Exec", ""}, {"Val", "0.0"} }, { {"Exec", 0} }));

            links.push_back(makeLink("node_branch_jump_out_1", "node_yaw_input_in_0"));
            links.push_back(makeLink("node_jump_out_0", "node_yaw_input_in_0"));
            links.push_back(makeLink("node_axis_turn_out_0", "node_yaw_input_in_1"));
            links.push_back(makeLink("node_yaw_input_out_0", "node_pitch_input_in_0"));
            links.push_back(makeLink("node_axis_lookup_out_0", "node_pitch_input_in_1"));

            nlohmann::json editorData;
            nlohmann::json mgJ;
            mgJ["Graph"] = { {"nodes", nodes}, {"links", links} };
            mgJ["nodes"] = nodes;
            mgJ["links"] = links;
            editorData["main_graph"] = mgJ;
            bpAsset->EditorData = editorData.dump(4);

            BlueprintSerializer::Serialize(bpPathStr, bpAsset);
            ENG_CORE_INFO("Created new Third-Person Character Blueprint: {}", bpPathStr);
        }

        // Register with AssetRegistry & AssetManager
        AssetMetadata meta;
        meta.FilePath = bpPathStr;
        meta.Type = AssetType::Blueprint;
        AssetRegistry::RegisterAsset(meta);

        AssetHandle handle = AssetManager::ImportAsset(bpPathStr);
        if (handle != 0 && bpAsset) {
            bpAsset->Handle = handle;
            AssetManager::AddAssetToCache(handle, bpAsset);
        }

        if (outHandle) *outHandle = handle;
        return bpPathStr;
    }

    std::string GameplayPhysicsAutomations::GetDefaultPlayerHUDJSON() {
        return R"({
    "Type": "CanvasPanel",
    "Name": "PlayerHUD",
    "Children": [
        {
            "Type": "Text",
            "Name": "HealthLabel",
            "Text": "HEALTH",
            "FontSize": 12.0,
            "Anchor": "BottomLeft",
            "Offset": [30.0, -85.0],
            "Size": [100.0, 18.0],
            "Color": [1.0, 0.35, 0.35, 1.0]
        },
        {
            "Type": "ProgressBar",
            "Name": "HealthBar",
            "Value": 1.0,
            "BindPath": "Player.HealthRatio",
            "Anchor": "BottomLeft",
            "Offset": [30.0, -65.0],
            "Size": [260.0, 16.0],
            "Color": [0.9, 0.2, 0.2, 1.0]
        },
        {
            "Type": "Text",
            "Name": "StaminaLabel",
            "Text": "STAMINA",
            "FontSize": 12.0,
            "Anchor": "BottomLeft",
            "Offset": [30.0, -42.0],
            "Size": [100.0, 18.0],
            "Color": [0.35, 0.95, 0.45, 1.0]
        },
        {
            "Type": "ProgressBar",
            "Name": "StaminaBar",
            "Value": 1.0,
            "BindPath": "Player.StaminaRatio",
            "Anchor": "BottomLeft",
            "Offset": [30.0, -22.0],
            "Size": [220.0, 12.0],
            "Color": [0.25, 0.85, 0.35, 1.0]
        },
        {
            "Type": "Image",
            "Name": "Crosshair",
            "TexturePath": "crosshair",
            "Anchor": "Center",
            "Offset": [-12.0, -12.0],
            "Size": [24.0, 24.0],
            "TintColor": [1.0, 1.0, 1.0, 0.85]
        }
    ]
})";
    }

    std::string GameplayPhysicsAutomations::EnsurePlayerHUDAsset(const std::string& preferredPath) {
        std::string hudPath = preferredPath;
        if (hudPath.empty()) {
            std::string projectRoot = VFS::GetActiveProjectRoot();
            if (!projectRoot.empty()) {
                hudPath = (std::filesystem::path(projectRoot) / "Content" / "UI" / "PlayerHUD.exui").lexically_normal().generic_string();
            } else {
                hudPath = "EngineContent/UI/PlayerHUD.exui";
            }
        }
        std::filesystem::path p(hudPath);
        if (!std::filesystem::exists(p)) {
            if (p.has_parent_path()) {
                std::filesystem::create_directories(p.parent_path());
            }
            std::ofstream out(hudPath);
            if (out.is_open()) {
                out << GetDefaultPlayerHUDJSON();
                out.close();
                ENG_CORE_INFO("Created default PlayerHUD asset: {}", hudPath);
            }
        }
        return hudPath;
    }

    Entity GameplayPhysicsAutomations::SetupThirdPersonCharacter(
        std::shared_ptr<Scene> scene,
        const CharacterSetupSettings& settings,
        bool createUndo
    ) {
        if (!scene) return {};

        // 1. Ensure Blueprint asset exists and retrieve its handle
        AssetHandle bpHandle = 0;
        std::string bpPath = EnsureThirdPersonBlueprintAsset(settings.BlueprintAssetPath, &bpHandle);

        std::vector<std::shared_ptr<ICommand>> createCmds;

        // 2. Root Character Entity
        Entity player = scene->CreateEntity(settings.CharacterName);
        auto& tc = player.GetComponent<TransformComponent>();
        tc.Translation = settings.SpawnPosition;
        createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, player.GetHandle()));

        // 3. CharacterControllerComponent & Capsule
        auto& cc = player.AddComponent<CharacterControllerComponent>();
        cc.Mass = settings.Mass;
        cc.MaxSlopeAngle = glm::radians(45.0f);
        cc.SpeedDown = 0.0f;

        auto& cap = player.AddComponent<CapsuleColliderComponent>();
        cap.Radius = settings.CapsuleRadius;
        cap.Height = settings.CapsuleHeight;
        cap.Offset = { 0.0f, settings.CapsuleHeight * 0.5f, 0.0f };
        cap.Friction = 0.5f;
        cap.Restitution = 0.0f;

        auto& cmc = player.AddComponent<CharacterMovementComponent>();
        cmc.WalkSpeed = settings.MoveSpeed;
        cmc.SprintSpeed = settings.SprintSpeed;
        cmc.JumpZVelocity = 7.5f;
        cmc.StandingHeight = settings.CapsuleHeight;
        cmc.CurrentCapsuleHeight = settings.CapsuleHeight;
        cmc.CapsuleRadius = settings.CapsuleRadius;
        cmc.MaxSlopeAngle = cc.MaxSlopeAngle;
        cmc.MaxStepHeight = cc.MaxStepHeight;
        cmc.StickToFloorDistance = cc.StickToFloorDistance;

        // 4. CameraSpringArmComponent
        auto& springArm = player.AddComponent<CameraSpringArmComponent>();
        springArm.TargetArmLength = settings.SpringArmLength;
        springArm.SocketOffset = settings.CameraSocketOffset;
        springArm.TargetOffset = { 0.0f, 0.0f, 0.0f }; // Centered framing for 3rd Person Character
        springArm.EnableCameraLag = true;
        springArm.CameraLagSpeed = 12.0f;
        springArm.DoCollisionTest = true;
        springArm.ProbeSize = 0.25f;

        // 5. PlayerControllerComponent
        auto& pctrl = player.AddComponent<PlayerControllerComponent>();
        pctrl.MoveSpeed = settings.MoveSpeed;
        pctrl.IsSprinting = false;

        // 6. Audio Source for Footsteps & Landing
        auto& asc = player.AddComponent<AudioSourceComponent>();
        asc.SoundPath = "EngineContent/Sounds/Footstep.wav";
        asc.Is3D = true;
        asc.Volume = 0.75f;
        asc.MinDistance = 1.0f;
        asc.MaxDistance = 25.0f;

        // 7. Gameplay Ability System (GAS) & Tags
        auto& tags = player.AddComponent<GameplayTagComponent>();
        tags.AddTag("State.Grounded");
        tags.AddTag("Character.ThirdPerson");

        auto& attrs = player.AddComponent<AttributeSetComponent>();
        attrs.SetBaseValue("Health", 100.0f);
        attrs.SetBaseValue("MaxHealth", 100.0f);
        attrs.SetBaseValue("Stamina", 100.0f);
        attrs.SetBaseValue("MaxStamina", 100.0f);
        attrs.SetBaseValue("WalkSpeed", settings.MoveSpeed);
        attrs.SetBaseValue("SprintSpeed", settings.SprintSpeed);
        attrs.SetBaseValue("JumpForce", 7.5f);

        player.AddComponent<AbilitySystemComponent>();

        // 8. Script Binding
        auto& nsc = player.AddComponent<NativeScriptComponent>();
        nsc.Bind<ThirdPersonCharacterScript>();
        nsc.ScriptName = settings.MovementScriptName;

        // 8b. Optional Skeletal Mesh & Animator Rig
        if (settings.UseSkeletalMesh) {
            auto& smc = player.AddComponent<SkeletalMeshComponent>();
            smc.MeshPath = settings.SkeletalMeshPath;
            auto& anim = player.AddComponent<AnimatorComponent>();
            if (nsc.Instance) {
                if (auto* tpScript = dynamic_cast<ThirdPersonCharacterScript*>(nsc.Instance)) {
                    tpScript->IdleAnimPath = settings.IdleAnimPath;
                    tpScript->WalkAnimPath = settings.WalkAnimPath;
                    tpScript->RunAnimPath = settings.RunAnimPath;
                    tpScript->JumpAnimPath = settings.JumpAnimPath;
                }
            }
        }

        // 9. BlueprintComponent binding & Dynamic Instantiation
        auto& bp = player.AddComponent<BlueprintComponent>();
        bp.BlueprintName = settings.MovementBlueprintName;
        bp.BlueprintAsset = bpHandle;
        bp.IsInstanced = false;

        // Dynamically instantiate child meshes & camera from BP_ThirdPersonCharacter.exbp
        scene->RebuildBlueprintInstances(player);

        // Ensure camera entity tag matches expected name if a custom character name was given
        std::string expectedCamTag = (settings.CharacterName == "BP_ThirdPersonCharacter" || settings.CharacterName == "ThirdPersonCharacter")
            ? "ThirdPerson_Camera"
            : (settings.CharacterName + "_Camera");
        for (auto childHandle : bp.SpawnedChildren) {
            if (scene->GetRegistry().valid(childHandle)) {
                Entity child(childHandle, scene.get());
                if (child.HasComponent<CameraComponent>()) {
                    child.GetComponent<TagComponent>().Tag = expectedCamTag;
                }
                createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, childHandle));
            }
        }

        // 10. HUD / UI Component (HealthBar, StaminaBar, Crosshair)
        if (settings.EnableHUD) {
            std::string hudFile = EnsurePlayerHUDAsset(settings.HUDAssetPath);
            auto& ui = player.AddComponent<UIComponent>();
            ui.Space = EUISpace::ScreenSpace;
            ui.AssetPath = (settings.HUDAssetPath.empty() && !VFS::GetActiveProjectRoot().empty())
                ? std::string("Content/UI/PlayerHUD.exui")
                : hudFile;
            ui.SerializedUI = GetDefaultPlayerHUDJSON();
        }

        if (createUndo) {
            auto composite = std::make_shared<CompositeCommand>(createCmds, "Setup Third-Person Character Blueprint");
            CommandHistory::ExecuteCommand(composite);
        }

        return player;
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // 2. First-Person Rig (Head-bob, FOV Kick, GAS & Footsteps)
    // ─────────────────────────────────────────────────────────────────────────────
    Entity GameplayPhysicsAutomations::SetupFirstPersonRig(
        std::shared_ptr<Scene> scene,
        const FirstPersonSetupSettings& settings,
        bool createUndo
    ) {
        if (!scene) return {};

        std::vector<std::shared_ptr<ICommand>> createCmds;

        // 1. Root Entity
        Entity player = scene->CreateEntity(settings.RigName);
        auto& tc = player.GetComponent<TransformComponent>();
        tc.Translation = settings.SpawnPosition;
        createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, player.GetHandle()));

        // 2. Physics & Capsule
        auto& cc = player.AddComponent<CharacterControllerComponent>();
        cc.Mass = settings.Mass;
        cc.MaxSlopeAngle = glm::radians(45.0f);
        cc.SpeedDown = 0.0f;

        auto& cap = player.AddComponent<CapsuleColliderComponent>();
        cap.Radius = settings.CapsuleRadius;
        cap.Height = settings.CapsuleHeight;
        cap.Offset = { 0.0f, settings.CapsuleHeight * 0.5f, 0.0f };
        cap.Friction = 0.5f;
        cap.Restitution = 0.0f;

        auto& cmc = player.AddComponent<CharacterMovementComponent>();
        cmc.WalkSpeed = settings.MoveSpeed;
        cmc.SprintSpeed = settings.SprintSpeed;
        cmc.JumpZVelocity = 7.5f;
        cmc.StandingHeight = settings.CapsuleHeight;
        cmc.CurrentCapsuleHeight = settings.CapsuleHeight;
        cmc.CapsuleRadius = settings.CapsuleRadius;
        cmc.MaxSlopeAngle = cc.MaxSlopeAngle;
        cmc.MaxStepHeight = cc.MaxStepHeight;
        cmc.StickToFloorDistance = cc.StickToFloorDistance;

        auto& pctrl = player.AddComponent<PlayerControllerComponent>();
        pctrl.MoveSpeed = settings.MoveSpeed;

        // 3. Child First-Person Camera at Eye Level
        Entity cameraEntity = scene->CreateEntity("FirstPerson_Camera");
        cameraEntity.SetParent(player);
        auto& camTc = cameraEntity.GetComponent<TransformComponent>();
        camTc.Translation = { 0.0f, settings.EyeHeight, 0.0f };

        auto& camComp = cameraEntity.AddComponent<CameraComponent>();
        camComp.Primary = true;
        camComp.ProjectionType = CameraProjectionType::Perspective;
        camComp.PerspFOV = glm::radians(72.0f);
        camComp.PerspNear = 0.05f;
        camComp.PerspFar = 1000.0f;
        createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, cameraEntity.GetHandle()));

        // 4. Audio Source
        auto& asc = player.AddComponent<AudioSourceComponent>();
        asc.SoundPath = "EngineContent/Sounds/Footstep.wav";
        asc.Is3D = true;
        asc.Volume = 0.75f;
        asc.MinDistance = 1.0f;
        asc.MaxDistance = 25.0f;

        // 5. GAS Integration
        auto& tags = player.AddComponent<GameplayTagComponent>();
        tags.AddTag("State.Grounded");
        tags.AddTag("Character.FirstPerson");

        auto& attrs = player.AddComponent<AttributeSetComponent>();
        attrs.SetBaseValue("Health", 100.0f);
        attrs.SetBaseValue("MaxHealth", 100.0f);
        attrs.SetBaseValue("Stamina", 100.0f);
        attrs.SetBaseValue("MaxStamina", 100.0f);
        attrs.SetBaseValue("WalkSpeed", settings.MoveSpeed);
        attrs.SetBaseValue("SprintSpeed", settings.SprintSpeed);
        attrs.SetBaseValue("JumpForce", 7.2f);

        player.AddComponent<AbilitySystemComponent>();

        // 6. Script Binding
        auto& nsc = player.AddComponent<NativeScriptComponent>();
        nsc.Bind<FirstPersonRigScript>();
        nsc.ScriptName = settings.ScriptName;

        if (createUndo) {
            auto composite = std::make_shared<CompositeCommand>(createCmds, "Setup First-Person Rig");
            CommandHistory::ExecuteCommand(composite);
        }

        return player;
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // 3. Vehicle Rig (4-Wheel Physics, Engine Audio & Chase Camera)
    // ─────────────────────────────────────────────────────────────────────────────
    Entity GameplayPhysicsAutomations::SetupVehicleRig(
        std::shared_ptr<Scene> scene,
        const VehicleSetupSettings& settings,
        bool createUndo
    ) {
        if (!scene) return {};

        std::vector<std::shared_ptr<ICommand>> createCmds;

        // 1. Root Vehicle Entity
        Entity car = scene->CreateEntity(settings.VehicleName);
        auto& tc = car.GetComponent<TransformComponent>();
        tc.Translation = settings.SpawnPosition + glm::vec3(0.0f, 0.2f, 0.0f);
        createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, car.GetHandle()));

        // 2. Dynamic Rigidbody & Box Collider
        auto& rb = car.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = settings.Mass;
        rb.LinearDamping = 0.15f;
        rb.AngularDamping = 0.6f;
        rb.GravityEnabled = true;

        auto& box = car.AddComponent<BoxColliderComponent>();
        box.Size = { 0.95f, 0.45f, 2.1f };
        box.Offset = { 0.0f, 0.5f, 0.0f };
        box.Friction = 0.8f;
        box.Restitution = 0.1f;

        // 3. Visual Chassis
        auto assignPrimMesh = [](Entity e, Ref<Mesh> mesh) {
            auto& mrc = e.AddComponent<MeshRendererComponent>();
            mrc.MeshCached = mesh;
            mrc.MeshCachedLoaded = true;
        };

        Entity chassis = scene->CreateEntity("Chassis_Body");
        chassis.SetParent(car);
        chassis.GetComponent<TransformComponent>().Translation = { 0.0f, 0.55f, 0.0f };
        chassis.GetComponent<TransformComponent>().Scale = { 1.85f, 0.6f, 4.0f };
        assignPrimMesh(chassis, Renderer3D::GetCubeMesh());
        createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, chassis.GetHandle()));

        Entity cabin = scene->CreateEntity("Chassis_Cabin");
        cabin.SetParent(car);
        cabin.GetComponent<TransformComponent>().Translation = { 0.0f, 1.05f, -0.2f };
        cabin.GetComponent<TransformComponent>().Scale = { 1.45f, 0.5f, 2.0f };
        assignPrimMesh(cabin, Renderer3D::GetCubeMesh());
        createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, cabin.GetHandle()));

        // 4. Four Visual Wheels
        auto createWheel = [&](const std::string& name, const glm::vec3& pos) {
            Entity wheel = scene->CreateEntity(name);
            wheel.SetParent(car);
            wheel.GetComponent<TransformComponent>().Translation = pos;
            wheel.GetComponent<TransformComponent>().Scale = { 0.28f, 0.35f, 0.35f };
            wheel.GetComponent<TransformComponent>().Rotation = { 0.0f, 0.0f, glm::radians(90.0f) };
            assignPrimMesh(wheel, Renderer3D::GetCylinderMesh());
            createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, wheel.GetHandle()));
        };

        createWheel("Wheel_FL", { -0.98f, 0.35f,  1.3f });
        createWheel("Wheel_FR", {  0.98f, 0.35f,  1.3f });
        createWheel("Wheel_RL", { -0.98f, 0.35f, -1.3f });
        createWheel("Wheel_RR", {  0.98f, 0.35f, -1.3f });

        // 5. Chase Camera Spring Arm & Child Camera
        auto& springArm = car.AddComponent<CameraSpringArmComponent>();
        springArm.TargetArmLength = 6.5f;
        springArm.SocketOffset = { 0.0f, 2.2f, 0.0f };
        springArm.EnableCameraLag = true;
        springArm.CameraLagSpeed = 6.0f;
        springArm.DoCollisionTest = true;
        springArm.ProbeSize = 0.3f;

        Entity cameraEntity = scene->CreateEntity("Vehicle_ChaseCamera");
        cameraEntity.SetParent(car);
        auto& camTc = cameraEntity.GetComponent<TransformComponent>();
        camTc.Translation = { 0.0f, 2.5f, -6.5f };

        auto& camComp = cameraEntity.AddComponent<CameraComponent>();
        camComp.Primary = true;
        camComp.ProjectionType = CameraProjectionType::Perspective;
        camComp.PerspFOV = glm::radians(60.0f);
        camComp.PerspNear = 0.1f;
        camComp.PerspFar = 1000.0f;
        createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, cameraEntity.GetHandle()));

        // 6. Audio Source for Engine Rumble
        auto& asc = car.AddComponent<AudioSourceComponent>();
        asc.SoundPath = "EngineContent/Sounds/Engine_Loop.wav";
        asc.IsLooping = true;
        asc.IsPlaying = true;
        asc.Is3D = true;
        asc.Volume = 0.85f;
        asc.MinDistance = 2.0f;
        asc.MaxDistance = 40.0f;

        // 7. GAS Integration
        auto& tags = car.AddComponent<GameplayTagComponent>();
        tags.AddTag("Vehicle.Idling");
        tags.AddTag("Vehicle.Car");

        auto& attrs = car.AddComponent<AttributeSetComponent>();
        attrs.SetBaseValue("Health", 500.0f);
        attrs.SetBaseValue("Fuel", 100.0f);
        attrs.SetBaseValue("Speed", 0.0f);
        attrs.SetBaseValue("EngineRPM", 850.0f);
        attrs.SetBaseValue("Gear", 1.0f);
        attrs.SetBaseValue("MaxSpeed", settings.MaxSpeed);
        attrs.SetBaseValue("Torque", 480.0f);

        car.AddComponent<AbilitySystemComponent>();

        // 8. Data-Driven Vehicle Component + Script Binding
        auto& vc = car.AddComponent<VehicleComponent>();
        vc.ApplyPreset(VehiclePreset::ArcadeRacer);
        if (settings.MaxSpeed > 0.0f) vc.MaxSpeed = settings.MaxSpeed;

        auto& nsc = car.AddComponent<NativeScriptComponent>();
        nsc.Bind<VehicleRigScript>();
        nsc.ScriptName = settings.ScriptName;

        if (createUndo) {
            auto composite = std::make_shared<CompositeCommand>(createCmds, "Setup Vehicle Rig");
            CommandHistory::ExecuteCommand(composite);
        }

        return car;
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // 4. Platformer Playground (Stairs, Elevated Terrace, Slope Ramp, Jump Platforms, Pushable Crates, Hurdles)
    // ─────────────────────────────────────────────────────────────────────────────
    void GameplayPhysicsAutomations::SetupPlatformerPlayground(
        std::shared_ptr<Scene> scene,
        const PlaygroundSetupSettings& settings,
        bool createUndo
    ) {
        if (!scene) return;

        std::vector<std::shared_ptr<ICommand>> createCmds;

        auto createStaticBlock = [&](const std::string& name, const glm::vec3& position, const glm::vec3& scale, const glm::vec3& rotation = glm::vec3(0.0f), EPhysicalSurface surface = EPhysicalSurface::Stone) -> Entity {
            Entity entity = scene->CreateEntity(name);
            auto& tc = entity.GetComponent<TransformComponent>();
            tc.Translation = position + settings.Origin;
            tc.Scale = scale;
            if (glm::length(rotation) > 0.0001f) {
                tc.SetRotation(rotation);
            }

            auto& mrc = entity.AddComponent<MeshRendererComponent>();
            mrc.MeshCached = Renderer3D::GetCubeMesh();
            mrc.MeshCachedLoaded = true;
            if (!settings.MeshPath.empty() && std::filesystem::exists(settings.MeshPath)) {
                mrc.MeshData = AssetManager::ImportAsset(settings.MeshPath);
            }
            if (!settings.MaterialPath.empty() && std::filesystem::exists(settings.MaterialPath)) {
                mrc.Material = AssetManager::ImportAsset(settings.MaterialPath);
            }

            auto& bc = entity.AddComponent<BoxColliderComponent>();
            bc.Size = glm::abs(scale) * 0.5f;
            bc.Offset = glm::vec3(0.0f);
            bc.Friction = 0.7f;
            bc.Restitution = 0.0f;

            auto& pm = entity.AddComponent<PhysicalMaterialComponent>(surface);
            pm.Friction = bc.Friction;
            pm.Restitution = bc.Restitution;

            auto& rb = entity.AddComponent<RigidbodyComponent>();
            rb.Type = RigidbodyComponent::BodyType::Static;
            rb.GravityEnabled = false;
            rb.Mass = 0.0f;

            createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, entity.GetHandle()));
            return entity;
        };

        auto createPushableCrate = [&](const std::string& name, const glm::vec3& position, const glm::vec3& scale, float mass = 15.0f, float friction = 0.5f) -> Entity {
            Entity entity = scene->CreateEntity(name);
            auto& tc = entity.GetComponent<TransformComponent>();
            tc.Translation = position + settings.Origin;
            tc.Scale = scale;

            auto& mrc = entity.AddComponent<MeshRendererComponent>();
            mrc.MeshCached = Renderer3D::GetCubeMesh();
            mrc.MeshCachedLoaded = true;
            if (!settings.MeshPath.empty() && std::filesystem::exists(settings.MeshPath)) {
                mrc.MeshData = AssetManager::ImportAsset(settings.MeshPath);
            }
            if (!settings.MaterialPath.empty() && std::filesystem::exists(settings.MaterialPath)) {
                mrc.Material = AssetManager::ImportAsset(settings.MaterialPath);
            }

            auto& bc = entity.AddComponent<BoxColliderComponent>();
            bc.Size = glm::abs(scale) * 0.5f;
            bc.Offset = glm::vec3(0.0f);
            bc.Friction = friction;
            bc.Restitution = 0.2f;

            auto& rb = entity.AddComponent<RigidbodyComponent>();
            rb.Type = RigidbodyComponent::BodyType::Dynamic;
            rb.GravityEnabled = true;
            rb.Mass = mass;
            rb.LinearDamping = 0.2f;
            rb.AngularDamping = 0.4f;
            rb.UseCCD = true;

            auto& pm = entity.AddComponent<PhysicalMaterialComponent>(EPhysicalSurface::Wood);
            pm.Friction = bc.Friction;
            pm.Restitution = bc.Restitution;
            pm.Density = 150.0f;

            // Optional sound on impact
            auto& asc = entity.AddComponent<AudioSourceComponent>();
            asc.SoundPath = "EngineContent/Sounds/Impact_Wood.wav";
            asc.Is3D = true;
            asc.Volume = 0.85f;
            asc.MinDistance = 1.0f;
            asc.MaxDistance = 25.0f;

            auto& impact = entity.AddComponent<PhysicsImpactSoundComponent>();
            impact.SoundPath = "EngineContent/Sounds/Impact_Wood.wav";
            impact.SurfaceType = EPhysicalSurface::Wood;
            impact.MinImpactVelocity = 0.8f;
            impact.MaxImpactVelocity = 15.0f;
            impact.VolumeScale = 1.0f;
            impact.Cooldown = 0.12f;

            createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, entity.GetHandle()));
            return entity;
        };

        // 0. Base Ground Floor (Dirt surface)
        createStaticBlock("Playground_Ground_Floor", { 0.0f, 0.0f, 0.0f }, { 60.0f, 0.4f, 60.0f }, glm::vec3(0.0f), EPhysicalSurface::Dirt);

        // 1. Staircase (8 Steps with riser 0.25m <= MaxStepHeight 0.45m - Stone surface)
        if (settings.IncludeStairs) {
            glm::vec3 stepScale = { 4.0f, 0.25f, 0.6f };
            for (int i = 0; i < 8; ++i) {
                float y = 1.625f + (float)i * 0.25f;
                float z = 4.0f + (float)i * 0.6f;
                createStaticBlock("Stair_Step_" + std::to_string(i + 1), { 0.0f, y, z }, stepScale, glm::vec3(0.0f), EPhysicalSurface::Stone);
            }
        }

        // 2. Elevated Terrace (Top platform at y = 3.5m - Stone surface)
        if (settings.IncludeElevatedTerrace) {
            createStaticBlock("Elevated_Terrace", { 0.0f, 3.3f, 11.5f }, { 8.0f, 0.4f, 6.0f }, glm::vec3(0.0f), EPhysicalSurface::Stone);
        }

        // 3. Slope Ramp (21.8 degree climbable ramp connecting terrace to ground - Metal surface)
        if (settings.IncludeSlopeRamp) {
            // Ramp spans from z = 3.5 (y = 1.5) to z = 8.5 (y = 3.5), rotated ~ -21.8 deg (-0.3805 rad)
            createStaticBlock("Incline_Ramp", { 4.5f, 2.5f, 6.0f }, { 2.5f, 0.25f, 5.385f }, { -0.3805f, 0.0f, 0.0f }, EPhysicalSurface::Metal);
        }

        // 4. Platforming Challenge (Ascending jump platforms - Wood surface)
        if (settings.IncludeJumpingPlatforms) {
            // Low starter platform
            createStaticBlock("Jump_Platform_1", { 8.5f, 2.2f, -1.0f }, { 3.0f, 0.4f, 3.0f }, glm::vec3(0.0f), EPhysicalSurface::Wood);
            // Mid-air platform
            createStaticBlock("Jump_Platform_2", { 13.0f, 2.9f, -1.0f }, { 2.5f, 0.4f, 2.5f }, glm::vec3(0.0f), EPhysicalSurface::Wood);
            // Sprint-Jump challenge platform
            createStaticBlock("Jump_Platform_3", { 18.5f, 3.7f, -1.0f }, { 2.2f, 0.4f, 2.2f }, glm::vec3(0.0f), EPhysicalSurface::Wood);
            // Summit goal island
            createStaticBlock("Jump_Platform_Goal", { 24.5f, 4.6f, -1.0f }, { 3.5f, 0.5f, 3.5f }, glm::vec3(0.0f), EPhysicalSurface::Wood);

            // Goal Summit Marker / Beacon
            Entity beacon = scene->CreateEntity("Summit_Beacon");
            auto& tc = beacon.GetComponent<TransformComponent>();
            tc.Translation = glm::vec3(24.5f, 5.6f, -1.0f) + settings.Origin;
            tc.Scale = { 0.6f, 1.5f, 0.6f };
            auto& mrc = beacon.AddComponent<MeshRendererComponent>();
            mrc.MeshCached = Renderer3D::GetCylinderMesh();
            mrc.MeshCachedLoaded = true;
            std::string cylinderPath = "EngineContent/models/Cylinder.glb";
            if (std::filesystem::exists(cylinderPath)) {
                mrc.MeshData = AssetManager::ImportAsset(cylinderPath);
            }
            if (!settings.MaterialPath.empty() && std::filesystem::exists(settings.MaterialPath)) {
                mrc.Material = AssetManager::ImportAsset(settings.MaterialPath);
            }
            createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, beacon.GetHandle()));
        }

        // 5. Pushable Physics Props (Crates)
        if (settings.IncludePushableCrates) {
            // Single ground pushable crate
            createPushableCrate("Pushable_Crate_Ground", { -2.5f, 2.0f, 1.0f }, { 1.0f, 1.0f, 1.0f }, 15.0f);

            // Stacked crates to knock over
            createPushableCrate("Pushable_Crate_Tower_Base", { -2.5f, 2.0f, 4.0f }, { 1.1f, 1.0f, 1.1f }, 18.0f);
            createPushableCrate("Pushable_Crate_Tower_Top", { -2.5f, 3.05f, 4.0f }, { 0.95f, 0.95f, 0.95f }, 12.0f);

            // Heavy obstacle crate
            createPushableCrate("Pushable_Crate_Heavy", { -2.5f, 2.2f, 7.0f }, { 1.4f, 1.4f, 1.4f }, 45.0f);

            // Terrace crate (kick it off the edge!)
            createPushableCrate("Pushable_Crate_Terrace", { 0.0f, 4.05f, 11.5f }, { 1.0f, 1.0f, 1.0f }, 15.0f);
        }

        // 6. Obstacles & Hurdles
        if (settings.IncludeObstacles) {
            // Low hurdle barriers (0.7m height - must jump over)
            createStaticBlock("Hurdle_Barrier_1", { -6.0f, 1.85f, 1.0f }, { 3.0f, 0.7f, 0.3f });
            createStaticBlock("Hurdle_Barrier_2", { -6.0f, 1.85f, 4.5f }, { 3.0f, 0.7f, 0.3f });

            // Slalom agility pillars
            createStaticBlock("Slalom_Pillar_1", { -6.0f, 2.5f, 8.0f }, { 0.6f, 2.0f, 0.6f });
            createStaticBlock("Slalom_Pillar_2", { -4.5f, 2.5f, 10.5f }, { 0.6f, 2.0f, 0.6f });
            createStaticBlock("Slalom_Pillar_3", { -6.0f, 2.5f, 13.0f }, { 0.6f, 2.0f, 0.6f });
        }

        // 7. Interactive Target Dummy (placed right in line with pushable crates)
        if (settings.IncludeTargetDummy) {
            TargetDummySettings dummySettings;
            dummySettings.Name = "InteractiveTargetDummy";
            dummySettings.SpawnPosition = glm::vec3(-2.5f, 2.0f, 9.5f) + settings.Origin;
            dummySettings.MaxHealth = 150.0f;
            dummySettings.MaxPoise = 70.0f;
            dummySettings.IsPatrol = false;
            dummySettings.EnableHealthBar = true;
            SetupTargetDummy(scene, dummySettings, false);
        }

        // 8. Active Combat Guard AI (on Elevated Terrace side, patrolling & ready to spar)
        if (settings.IncludeCombatEnemy) {
            TargetDummySettings enemySettings;
            enemySettings.Name = "CombatGuardAI";
            enemySettings.SpawnPosition = glm::vec3(1.5f, 4.1f, 11.5f) + settings.Origin;
            enemySettings.MaxHealth = 120.0f;
            enemySettings.MaxPoise = 60.0f;
            enemySettings.IsPatrol = true;
            enemySettings.EnableCombatAI = true;
            enemySettings.AggroRadius = 10.0f;
            enemySettings.AttackDamage = 20.0f;
            enemySettings.PatrolWaypoints = {
                glm::vec3(-2.0f, 4.1f, 10.0f) + settings.Origin,
                glm::vec3( 2.5f, 4.1f, 12.5f) + settings.Origin
            };
            enemySettings.EnableHealthBar = true;
            SetupTargetDummy(scene, enemySettings, false);
        }

        // 9. Kinematic Moving Platforms & Elevators (Metal surface - lifts player & dynamic cargo)
        if (settings.IncludeMovingPlatforms) {
            auto createKinematicPlatform = [&](const std::string& name, const glm::vec3& position, const glm::vec3& scale, const glm::vec3& endOffset, float speed, float waitSec) -> Entity {
                Entity entity = scene->CreateEntity(name);
                auto& tc = entity.GetComponent<TransformComponent>();
                tc.Translation = position + settings.Origin;
                tc.Scale = scale;

                auto& mrc = entity.AddComponent<MeshRendererComponent>();
                mrc.MeshCached = Renderer3D::GetCubeMesh();
                mrc.MeshCachedLoaded = true;
                if (!settings.MeshPath.empty() && std::filesystem::exists(settings.MeshPath)) {
                    mrc.MeshData = AssetManager::ImportAsset(settings.MeshPath);
                }
                if (!settings.MaterialPath.empty() && std::filesystem::exists(settings.MaterialPath)) {
                    mrc.Material = AssetManager::ImportAsset(settings.MaterialPath);
                }

                auto& bc = entity.AddComponent<BoxColliderComponent>();
                bc.Size = glm::abs(scale) * 0.5f;
                bc.Friction = 0.85f;
                bc.Restitution = 0.0f;

                auto& pm = entity.AddComponent<PhysicalMaterialComponent>(EPhysicalSurface::Metal);
                pm.Friction = bc.Friction;
                pm.Restitution = bc.Restitution;

                auto& rb = entity.AddComponent<RigidbodyComponent>();
                rb.Type = RigidbodyComponent::BodyType::Kinematic;
                rb.GravityEnabled = false;
                rb.Mass = 0.0f;

                auto& nsc = entity.AddComponent<NativeScriptComponent>();
                nsc.Bind<MovingPlatformScript>();
                nsc.ScriptName = "MovingPlatformScript";
                nsc.StoredVariables["EndOffset"] = endOffset;
                nsc.StoredVariables["Speed"] = speed;
                nsc.StoredVariables["WaitTimeAtEnds"] = waitSec;
                nsc.StoredVariables["PingPong"] = true;
                nsc.StoredVariables["Active"] = true;

                createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, entity.GetHandle()));
                return entity;
            };

            // Vertical Elevator lifting from Ground level up to Elevated_Terrace height
            createKinematicPlatform("Elevator_Platform", { -4.5f, 1.55f, 14.5f }, { 2.8f, 0.35f, 2.8f }, { 0.0f, 1.75f, 0.0f }, 1.6f, 1.0f);
            // Dynamic Cargo Crate riding on the elevator to showcase kinematic physics push
            if (settings.IncludePushableCrates) {
                createPushableCrate("Elevator_Cargo_Crate", { -4.5f, 2.3f, 14.5f }, { 0.9f, 0.9f, 0.9f }, 12.0f, 0.85f);
            }

            // Horizontal Shuttle Platform bridging toward Jumping Platforms
            createKinematicPlatform("Moving_Shuttle_Platform", { 4.5f, 2.2f, -1.0f }, { 2.4f, 0.35f, 2.4f }, { 2.2f, 0.0f, 0.0f }, 1.8f, 0.75f);
        }

        // 10. Low-Ceiling Crouch & Slide Tunnel (clearance 1.20m: Standing 1.80m blocked, Crouching 1.00m fits)
        if (settings.IncludeCrouchTunnel) {
            createStaticBlock("Crouch_Tunnel_Ceiling", { 0.0f, 1.55f, -4.5f }, { 3.2f, 0.30f, 4.0f }, glm::vec3(0.0f), EPhysicalSurface::Stone);
            createStaticBlock("Crouch_Tunnel_Wall_L",  { -1.75f, 0.85f, -4.5f }, { 0.30f, 1.30f, 4.0f }, glm::vec3(0.0f), EPhysicalSurface::Stone);
            createStaticBlock("Crouch_Tunnel_Wall_R",  {  1.75f, 0.85f, -4.5f }, { 0.30f, 1.30f, 4.0f }, glm::vec3(0.0f), EPhysicalSurface::Stone);
        }

        if (createUndo) {
            auto composite = std::make_shared<CompositeCommand>(createCmds, "Setup Platformer Playground");
            CommandHistory::ExecuteCommand(composite);
        }
    }

    Entity GameplayPhysicsAutomations::SetupTargetDummy(
        std::shared_ptr<Scene> scene,
        const TargetDummySettings& settings,
        bool createUndo
    ) {
        if (!scene) return Entity();

        std::vector<std::shared_ptr<ICommand>> createCmds;

        Entity dummy = scene->CreateEntity(settings.Name);
        auto& tc = dummy.GetComponent<TransformComponent>();
        tc.Translation = settings.SpawnPosition;
        tc.Scale = glm::vec3(1.0f);

        // 1. Mesh Renderer
        auto& mrc = dummy.AddComponent<MeshRendererComponent>();
        mrc.MeshCached = Renderer3D::GetCylinderMesh();
        mrc.MeshCachedLoaded = true;
        if (!settings.MeshPath.empty() && std::filesystem::exists(settings.MeshPath)) {
            mrc.MeshData = AssetManager::ImportAsset(settings.MeshPath);
        }
        if (!settings.MaterialPath.empty() && std::filesystem::exists(settings.MaterialPath)) {
            mrc.Material = AssetManager::ImportAsset(settings.MaterialPath);
        }

        // 2. Capsule Collider
        auto& cap = dummy.AddComponent<CapsuleColliderComponent>();
        cap.Radius = settings.CapsuleRadius;
        cap.Height = settings.CapsuleHeight;
        cap.Offset = { 0.0f, settings.CapsuleHeight * 0.5f, 0.0f };
        cap.Friction = 0.5f;
        cap.Restitution = 0.1f;

        // 3. Rigidbody
        auto& rb = dummy.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 75.0f;
        rb.LinearDamping = 0.3f;
        rb.AngularDamping = 0.5f;
        rb.FixedRotation = true; // Upright standing dummy
        rb.GravityEnabled = true;
        rb.UseCCD = true;

        // 4. Physical Material
        auto& pm = dummy.AddComponent<PhysicalMaterialComponent>(settings.SurfaceType);
        pm.Friction = cap.Friction;
        pm.Restitution = cap.Restitution;

        // 5. Combat Component
        auto& combat = dummy.AddComponent<CombatComponent>();
        combat.MaxHealth = settings.MaxHealth;
        combat.Health = settings.MaxHealth;
        combat.MaxPoise = settings.MaxPoise;
        combat.Poise = settings.MaxPoise;
        combat.PoiseRecoveryRate = 20.0f;
        combat.StaggerDuration = 0.85f;

        // 6. Hurtbox Component
        auto& hurtbox = dummy.AddComponent<HurtboxComponent>();
        hurtbox.Hurtboxes.clear();

        // Head (offset y = 0.0m -> with humanoid fallback at y = 1.65m, radius 0.22m, 2.0x headshot critical multiplier)
        HurtboxShape head;
        head.Name = "Head";
        head.BoneName = "";
        head.Part = EBodyPart::Head;
        head.LocalOffset = { 0.0f, 0.0f, 0.0f };
        head.Radius = 0.22f;
        head.Height = 0.0f;
        head.DamageMultiplier = 2.0f;
        head.PoiseDamageMultiplier = 2.5f;
        hurtbox.Hurtboxes.push_back(head);

        // Torso (offset y = 0.0m -> with humanoid fallback at y = 1.0m, radius 0.30m, height 0.5m, 1.0x standard multiplier)
        HurtboxShape torso;
        torso.Name = "Torso";
        torso.BoneName = "";
        torso.Part = EBodyPart::Torso;
        torso.LocalOffset = { 0.0f, 0.0f, 0.0f };
        torso.Radius = 0.30f;
        torso.Height = 0.5f;
        torso.DamageMultiplier = 1.0f;
        torso.PoiseDamageMultiplier = 1.0f;
        hurtbox.Hurtboxes.push_back(torso);

        // Legs (offset y = -0.15m -> with humanoid fallback at y = 0.30m, radius 0.22f, height 0.45m, 0.8x low-damage multiplier)
        HurtboxShape legs;
        legs.Name = "Legs";
        legs.BoneName = "";
        legs.Part = EBodyPart::LeftLeg;
        legs.LocalOffset = { 0.0f, -0.15f, 0.0f };
        legs.Radius = 0.22f;
        legs.Height = 0.45f;
        legs.DamageMultiplier = 0.8f;
        legs.PoiseDamageMultiplier = 0.8f;
        hurtbox.Hurtboxes.push_back(legs);

        // 7. Floating Health Bar
        if (settings.EnableHealthBar) {
            auto& hb = dummy.AddComponent<FloatingHealthBarComponent>();
            hb.HeightOffset = settings.CapsuleHeight + 0.3f;
            hb.BarWidth = 1.0f;
            hb.BarHeight = 0.08f;
            hb.ShowPoise = true;
        }

        // 8. Audio Source
        auto& asc = dummy.AddComponent<AudioSourceComponent>();
        asc.SoundPath = settings.ImpactSound;
        asc.Is3D = true;
        asc.Volume = 0.8f;

        // 9. Script Binding & Combat AI Components
        if (settings.EnableCombatAI) {
            dummy.AddComponent<BlackboardComponent>();
            dummy.AddComponent<BehaviorTreeComponent>();
            auto& tracer = dummy.AddComponent<MeleeWeaponTracerComponent>();
            tracer.BaseDamage = settings.AttackDamage;
            tracer.BasePoiseDamage = 35.0f;
            tracer.IsActive = false;
        }

        auto& nsc = dummy.AddComponent<NativeScriptComponent>();
        if (settings.EnableCombatAI) {
            nsc.Bind<CombatEnemyScript>();
            nsc.ScriptName = "CombatEnemyScript";
            nsc.StoredVariables["PatrolWaypoints"] = settings.PatrolWaypoints;
            nsc.StoredVariables["AggroRadius"] = settings.AggroRadius;
            nsc.StoredVariables["AttackDamage"] = settings.AttackDamage;
        } else if (settings.IsPatrol) {
            nsc.Bind<PatrolAIScript>();
            nsc.ScriptName = "PatrolAIScript";
            nsc.StoredVariables["PatrolWaypoints"] = settings.PatrolWaypoints;
        } else {
            nsc.Bind<TargetDummyScript>();
            nsc.ScriptName = "TargetDummyScript";
        }

        createCmds.push_back(std::make_shared<EntityCreateCommand>(scene, dummy.GetHandle()));

        if (createUndo) {
            auto composite = std::make_shared<CompositeCommand>(createCmds, "Setup Target Dummy");
            CommandHistory::ExecuteCommand(composite);
        }

        return dummy;
    }

    bool GameplayPhysicsAutomations::ExportThirdPersonTemplate(const std::string& templateRootDir) {
        if (templateRootDir.empty()) return false;

        std::filesystem::path root(templateRootDir);
        std::filesystem::path contentDir = root / "Content";
        std::filesystem::create_directories(contentDir / "Blueprints");
        std::filesystem::create_directories(contentDir / "Levels");
        std::filesystem::create_directories(contentDir / "UI");

        // Write template.json manifest
        {
            nlohmann::json manifest;
            manifest["name"] = "Third Person";
            manifest["description"] = "Third-person character rig, blueprint, HUD, and interactive platformer playground";
            manifest["mode"] = "3D";
            std::ofstream mf(root / "template.json");
            if (!mf.is_open()) return false;
            mf << manifest.dump(4) << "\n";
        }

        struct ScopedProjectRootRestore {
            std::string PrevRoot;
            explicit ScopedProjectRootRestore(const std::string& tempRoot)
                : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(tempRoot);
            }
            ~ScopedProjectRootRestore() {
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } guard(root.lexically_normal().generic_string());

        auto scene = std::make_shared<Scene>();

        // Ensure directional sun lighting exists in the showcase level
        Entity sun = scene->CreateEntity("Sun_DirectionalLight");
        sun.GetComponent<TransformComponent>().Translation = { 0.0f, 12.0f, 0.0f };
        sun.GetComponent<TransformComponent>().Rotation = { -0.65f, 0.75f, 0.0f };
        auto& dlc = sun.AddComponent<DirectionalLightComponent>();
        dlc.Intensity = 1.25f;

        PlaygroundSetupSettings pgSettings;
        SetupPlatformerPlayground(scene, pgSettings, false);

        CharacterSetupSettings charSettings;
        charSettings.SpawnPosition = { 0.0f, 1.2f, 0.0f };
        Entity player = SetupThirdPersonCharacter(scene, charSettings, false);
        if (!player) return false;

        std::filesystem::path levelPath = contentDir / "Levels" / "Default.exlvl";
        SceneSerializer serializer(scene);
        serializer.Serialize(levelPath.lexically_normal().generic_string());

        return std::filesystem::exists(root / "template.json")
            && std::filesystem::exists(contentDir / "Blueprints" / "BP_ThirdPersonCharacter.exbp")
            && std::filesystem::exists(contentDir / "UI" / "PlayerHUD.exui")
            && std::filesystem::exists(levelPath);
    }

}
