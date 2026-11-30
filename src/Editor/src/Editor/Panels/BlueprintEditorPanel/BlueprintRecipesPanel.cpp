#include "BlueprintRecipesPanel.h"
#include "BlueprintEditorPanel.h"
#include "Editor/EditorUI.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Core/UUID.h"
#include "Engivix/Core/AssetManager.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphNode.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Editor/GraphNodes/Commands/GraphCommands.h"
#include "Engivix/Core/CommandHistory.h"

#include <filesystem>
#include <fstream>
#include <algorithm>

namespace Engivix {

    BlueprintRecipesManager& BlueprintRecipesManager::Get() {
        static BlueprintRecipesManager s_Instance;
        return s_Instance;
    }

    BlueprintRecipesManager::BlueprintRecipesManager() {
        PopulateBuiltinRecipes();
        LoadCustomRecipes();
    }

    const std::vector<BlueprintRecipe>& BlueprintRecipesManager::GetAllRecipes() {
        return m_Recipes;
    }

    const BlueprintRecipe* BlueprintRecipesManager::FindRecipe(const std::string& id) {
        for (const auto& r : m_Recipes) {
            if (r.Id == id) return &r;
        }
        return nullptr;
    }

    void BlueprintRecipesManager::RegisterRecipe(const BlueprintRecipe& recipe) {
        for (auto& r : m_Recipes) {
            if (r.Id == recipe.Id) {
                r = recipe;
                return;
            }
        }
        m_Recipes.push_back(recipe);
    }

    void BlueprintRecipesManager::PopulateBuiltinRecipes() {
        m_Recipes.clear();

        // ====================================================================
        // Recipe 1: Smooth Sprint & Stamina Consumption (Movement / AAA)
        // ====================================================================
        {
            BlueprintRecipe r;
            r.Id = "recipe_sprint_stamina";
            r.Title = "Smooth Sprint & Stamina Consumption";
            r.Category = "Movement";
            r.Subtitle = "Regulates stamina drain during sprint & smooth speed lerp";
            r.Description = "Monitors LeftShift input to toggle sprinting. Depletes stamina at 20/s while running, smoothly recovers when walking, and clamps stamina between 0 and MaxStamina.";
            r.Difficulty = "Essential";
            r.Icon = "zap";
            r.AccentColor = { 0.10f, 0.65f, 0.40f, 1.0f }; // Emerald

            r.Variables = {
                { "CurrentStamina", BlueprintVariableType::Float, "100.0", "Current player stamina points" },
                { "MaxStamina", BlueprintVariableType::Float, "100.0", "Maximum stamina capacity" },
                { "IsSprinting", BlueprintVariableType::Bool, "false", "Whether the character is actively sprinting" },
                { "WalkSpeed", BlueprintVariableType::Float, "5.5", "Base walk speed in m/s" },
                { "SprintSpeed", BlueprintVariableType::Float, "10.0", "Sprint speed in m/s" }
            };

            r.Components = {
                { "CharacterController", ComponentType::CollisionCapsule, "Physics movement controller" },
                { "AudioSource", ComponentType::Audio, "Plays sprint/footstep sound FX" }
            };

            r.InputBindings = { "LeftShift (Sprint)" };

            r.Nodes = {
                { "n_key", "input_key_pressed", "Is Key Pressed (LeftShift)", {0, 50}, {}, {{"Key", "LeftShift"}} },
                { "n_get_stamina", "get_var", "Get CurrentStamina", {0, 180}, {{"variableId", "CurrentStamina"}}, {} },
                { "n_chk_stamina", "math_greater", "Stamina > 5.0", {240, 180}, {}, {{"B", "5.0"}} },
                { "n_and", "logical_and", "Can Sprint?", {440, 100}, {}, {} },
                { "n_branch", "branch", "Branch (Sprinting)", {640, 50}, {}, {} },
                { "n_set_sprint_t", "set_var", "Set IsSprinting (True)", {860, 20}, {{"variableId", "IsSprinting"}}, {{"Value", "true"}} },
                { "n_set_sprint_f", "set_var", "Set IsSprinting (False)", {860, 180}, {{"variableId", "IsSprinting"}}, {{"Value", "false"}} },
                { "n_drain", "math_subtract", "Drain Stamina", {1100, 20}, {}, {{"B", "0.33"}} },
                { "n_set_stamina_drain", "set_var", "Save Stamina (Drain)", {1320, 20}, {{"variableId", "CurrentStamina"}}, {} },
                { "n_recover", "math_add", "Recover Stamina", {1100, 180}, {}, {{"B", "0.45"}} },
                { "n_clamp", "math_clamp", "Clamp Stamina", {1320, 180}, {}, {{"Min", "0.0"}, {"Max", "100.0"}} },
                { "n_set_stamina_rec", "set_var", "Save Stamina (Recover)", {1540, 180}, {{"variableId", "CurrentStamina"}}, {} }
            };

            r.Links = {
                { "n_get_stamina", "Value", "n_chk_stamina", "A" },
                { "n_key", "Return", "n_and", "A" },
                { "n_chk_stamina", "Return", "n_and", "B" },
                { "n_and", "Return", "n_branch", "Condition" },
                { "n_branch", "True", "n_set_sprint_t", "Exec" },
                { "n_branch", "False", "n_set_sprint_f", "Exec" },
                { "n_set_sprint_t", "Exec", "n_set_stamina_drain", "Exec" },
                { "n_get_stamina", "Value", "n_drain", "A" },
                { "n_drain", "Return", "n_set_stamina_drain", "Value" },
                { "n_set_sprint_f", "Exec", "n_set_stamina_rec", "Exec" },
                { "n_get_stamina", "Value", "n_recover", "A" },
                { "n_recover", "Return", "n_clamp", "Value" },
                { "n_clamp", "Return", "n_set_stamina_rec", "Value" }
            };

            m_Recipes.push_back(r);
        }

        // ====================================================================
        // Recipe 2: Advanced Double Jump with Ground Reset (Movement)
        // ====================================================================
        {
            BlueprintRecipe r;
            r.Id = "recipe_double_jump";
            r.Title = "Advanced Double Jump with Ground Reset";
            r.Category = "Movement";
            r.Subtitle = "Multi-jump platformer logic with ground contact detection";
            r.Description = "Enables double jumping on Space press. Counts current air jumps, performs physics impulse jump, and automatically resets the jump counter back to zero when grounded.";
            r.Difficulty = "Intermediate";
            r.Icon = "activity";
            r.AccentColor = { 0.20f, 0.55f, 0.90f, 1.0f }; // Sapphire Blue

            r.Variables = {
                { "CurrentJumps", BlueprintVariableType::Int, "0", "Number of jumps executed since last grounded" },
                { "MaxJumps", BlueprintVariableType::Int, "2", "Total allowed jumps (2 = double jump)" },
                { "JumpVelocity", BlueprintVariableType::Float, "7.5", "Vertical jump impulse velocity" }
            };

            r.Components = {
                { "CharacterController", ComponentType::CollisionCapsule, "Physics character virtual controller" },
                { "AudioSource", ComponentType::Audio, "Plays jump sound effect" }
            };

            r.InputBindings = { "Space (Jump)" };

            r.Nodes = {
                { "n_key", "input_key_just_pressed", "Is Key Just Pressed (Space)", {0, 50}, {}, {{"Key", "Space"}} },
                { "n_get_jumps", "get_var", "Get CurrentJumps", {0, 180}, {{"variableId", "CurrentJumps"}}, {} },
                { "n_get_max", "get_var", "Get MaxJumps", {0, 280}, {{"variableId", "MaxJumps"}}, {} },
                { "n_cmp", "math_less", "CurrentJumps < MaxJumps", {240, 200}, {}, {} },
                { "n_branch", "branch", "Branch (Can Jump?)", {460, 50}, {}, {} },
                { "n_jump", "character_jump", "Jump Character", {680, 30}, {}, {{"JumpSpeed", "7.5"}} },
                { "n_add", "math_add", "Increment Jumps", {900, 140}, {}, {{"B", "1.0"}} },
                { "n_set_jumps", "set_var", "Set CurrentJumps", {1120, 30}, {{"variableId", "CurrentJumps"}}, {} },
                { "n_ground_chk", "character_is_supported", "Is Character Grounded?", {680, 260}, {}, {} },
                { "n_ground_br", "branch", "Branch (Grounded Reset)", {920, 260}, {}, {} },
                { "n_reset_jumps", "set_var", "Reset Jumps = 0", {1140, 260}, {{"variableId", "CurrentJumps"}}, {{"Value", "0"}} }
            };

            r.Links = {
                { "n_get_jumps", "Value", "n_cmp", "A" },
                { "n_get_max", "Value", "n_cmp", "B" },
                { "n_cmp", "Return", "n_branch", "Condition" },
                { "n_branch", "True", "n_jump", "Exec" },
                { "n_jump", "Exec", "n_set_jumps", "Exec" },
                { "n_get_jumps", "Value", "n_add", "A" },
                { "n_add", "Return", "n_set_jumps", "Value" },
                { "n_ground_chk", "Return", "n_ground_br", "Condition" },
                { "n_ground_br", "True", "n_reset_jumps", "Exec" }
            };

            m_Recipes.push_back(r);
        }

        // ====================================================================
        // Recipe 3: Smooth Aim & Camera Zoom (Camera / Shooter)
        // ====================================================================
        {
            BlueprintRecipe r;
            r.Id = "recipe_camera_zoom";
            r.Title = "Smooth Aim & Camera Zoom (ADS)";
            r.Category = "Camera";
            r.Subtitle = "Right-click smooth camera framing & spring arm lerping";
            r.Description = "Toggles Aim-Down-Sights (ADS) camera framing when Right Mouse Button is held. Smoothly interpolates spring arm distance between 3.5m (idle) and 1.8m (aiming) with exponential damping.";
            r.Difficulty = "Intermediate";
            r.Icon = "camera";
            r.AccentColor = { 0.55f, 0.25f, 0.85f, 1.0f }; // Purple

            r.Variables = {
                { "IsAiming", BlueprintVariableType::Bool, "false", "Whether right-click zoom is active" },
                { "DefaultArmLength", BlueprintVariableType::Float, "3.5", "Standard camera distance" },
                { "ZoomArmLength", BlueprintVariableType::Float, "1.8", "Zoomed aim distance" },
                { "CurrentArmLength", BlueprintVariableType::Float, "3.5", "Smoothed spring arm distance" }
            };

            r.Components = {
                { "CameraSpringArm", ComponentType::Camera, "Spring arm controlling camera distance" },
                { "Camera", ComponentType::Camera, "Main viewport camera" }
            };

            r.InputBindings = { "Right Mouse Button (Aim)" };

            r.Nodes = {
                { "n_mouse", "input_mouse_down", "Right Mouse Down", {0, 50}, {}, {{"Button", "1"}} },
                { "n_set_aim", "set_var", "Set IsAiming", {240, 50}, {{"variableId", "IsAiming"}}, {} },
                { "n_get_def", "get_var", "Get DefaultArmLength", {240, 180}, {{"variableId", "DefaultArmLength"}}, {} },
                { "n_get_zoom", "get_var", "Get ZoomArmLength", {240, 280}, {{"variableId", "ZoomArmLength"}}, {} },
                { "n_select", "select", "Select Target Distance", {480, 160}, {}, {} },
                { "n_get_curr", "get_var", "Get CurrentArmLength", {480, 300}, {{"variableId", "CurrentArmLength"}}, {} },
                { "n_interp", "math_finterp_to", "FInterp To (Smooth Zoom)", {720, 120}, {}, {{"InterpSpeed", "8.0"}} },
                { "n_set_curr", "set_var", "Set CurrentArmLength", {960, 50}, {{"variableId", "CurrentArmLength"}}, {} }
            };

            r.Links = {
                { "n_mouse", "Return", "n_set_aim", "Value" },
                { "n_mouse", "Return", "n_select", "Index" },
                { "n_get_def", "Value", "n_select", "A" },
                { "n_get_zoom", "Value", "n_select", "B" },
                { "n_get_curr", "Value", "n_interp", "Current" },
                { "n_select", "Return", "n_interp", "Target" },
                { "n_interp", "Return", "n_set_curr", "Value" }
            };

            m_Recipes.push_back(r);
        }

        // ====================================================================
        // Recipe 4: Health Regeneration with Safety Delay (Combat)
        // ====================================================================
        {
            BlueprintRecipe r;
            r.Id = "recipe_health_regen";
            r.Title = "Health Regeneration with Safety Delay";
            r.Category = "Combat";
            r.Subtitle = "Automatic health recovery after a configurable damage delay";
            r.Description = "Executes on Event Tick to check if enough safety time has passed since last taking damage. If health is below MaxHealth, regenerates health at 12/s and safely clamps to MaxHealth.";
            r.Difficulty = "Essential";
            r.Icon = "heart";
            r.AccentColor = { 0.85f, 0.20f, 0.20f, 1.0f }; // Crimson Red

            r.Variables = {
                { "CurrentHealth", BlueprintVariableType::Float, "100.0", "Current health points" },
                { "MaxHealth", BlueprintVariableType::Float, "100.0", "Maximum health cap" },
                { "RegenRate", BlueprintVariableType::Float, "12.0", "Health points regenerated per second" },
                { "TimeSinceLastDamage", BlueprintVariableType::Float, "5.0", "Elapsed seconds since last taking damage" },
                { "RegenDelay", BlueprintVariableType::Float, "3.0", "Required seconds of safety before regeneration begins" }
            };

            r.Nodes = {
                { "n_tick", "event_tick", "Event Tick", {0, 50}, {}, {} },
                { "n_time", "get_var", "Get TimeSinceDamage", {0, 180}, {{"variableId", "TimeSinceLastDamage"}}, {} },
                { "n_delay", "get_var", "Get RegenDelay", {0, 280}, {{"variableId", "RegenDelay"}}, {} },
                { "n_cmp_delay", "math_greater", "Time > Delay?", {240, 200}, {}, {} },
                { "n_branch_delay", "branch", "Branch (Safe to Regen)", {460, 50}, {}, {} },
                { "n_hp", "get_var", "Get CurrentHealth", {460, 200}, {{"variableId", "CurrentHealth"}}, {} },
                { "n_max_hp", "get_var", "Get MaxHealth", {460, 300}, {{"variableId", "MaxHealth"}}, {} },
                { "n_cmp_hp", "math_less", "Health < MaxHealth?", {680, 220}, {}, {} },
                { "n_branch_hp", "branch", "Branch (Need Regen?)", {680, 50}, {}, {} },
                { "n_rate", "get_var", "Get RegenRate", {680, 320}, {{"variableId", "RegenRate"}}, {} },
                { "n_delta", "math_multiply", "Regen per Frame", {900, 260}, {}, {} },
                { "n_add_hp", "math_add", "CurrentHP + Regen", {1120, 200}, {}, {} },
                { "n_clamp", "math_clamp", "Clamp Health", {1340, 200}, {}, {{"Min", "0.0"}} },
                { "n_set_hp", "set_var", "Save CurrentHealth", {1560, 50}, {{"variableId", "CurrentHealth"}}, {} }
            };

            r.Links = {
                { "n_tick", "Exec", "n_branch_delay", "Exec" },
                { "n_time", "Value", "n_cmp_delay", "A" },
                { "n_delay", "Value", "n_cmp_delay", "B" },
                { "n_cmp_delay", "Return", "n_branch_delay", "Condition" },
                { "n_branch_delay", "True", "n_branch_hp", "Exec" },
                { "n_hp", "Value", "n_cmp_hp", "A" },
                { "n_max_hp", "Value", "n_cmp_hp", "B" },
                { "n_cmp_hp", "Return", "n_branch_hp", "Condition" },
                { "n_branch_hp", "True", "n_set_hp", "Exec" },
                { "n_tick", "Delta Seconds", "n_delta", "A" },
                { "n_rate", "Value", "n_delta", "B" },
                { "n_hp", "Value", "n_add_hp", "A" },
                { "n_delta", "Return", "n_add_hp", "B" },
                { "n_add_hp", "Return", "n_clamp", "Value" },
                { "n_max_hp", "Value", "n_clamp", "Max" },
                { "n_clamp", "Return", "n_set_hp", "Value" }
            };

            m_Recipes.push_back(r);
        }

        // ====================================================================
        // Recipe 5: Raycast Interaction & Detection (Interaction)
        // ====================================================================
        {
            BlueprintRecipe r;
            r.Id = "recipe_raycast_interact";
            r.Title = "Raycast Interaction & Detection";
            r.Category = "Interaction";
            r.Subtitle = "Projects forward ray from actor to detect interactive objects";
            r.Description = "Listens for 'E' key press to project a forward vector from the actor by InteractDistance (3.5m). Triggers notification and interaction handling when focused on an interactive target.";
            r.Difficulty = "Intermediate";
            r.Icon = "crosshair";
            r.AccentColor = { 0.85f, 0.50f, 0.15f, 1.0f }; // Amber / Orange

            r.Variables = {
                { "InteractDistance", BlueprintVariableType::Float, "3.5", "Maximum interaction ray distance in meters" },
                { "HasInteractTarget", BlueprintVariableType::Bool, "false", "Whether a valid interactable object is targeted" }
            };

            r.InputBindings = { "E (Interact)" };

            r.Nodes = {
                { "n_key", "input_key_just_pressed", "Is Key Just Pressed (E)", {0, 50}, {}, {{"Key", "E"}} },
                { "n_branch", "branch", "Branch (Key Pressed?)", {240, 50}, {}, {} },
                { "n_get_loc", "entity_get_location", "Get Actor Location", {0, 180}, {}, {} },
                { "n_get_rot", "entity_get_rotation", "Get Actor Rotation", {0, 300}, {}, {} },
                { "n_fwd", "math_get_forward_vector", "Get Forward Vector", {240, 300}, {}, {} },
                { "n_dist", "get_var", "Get InteractDistance", {240, 420}, {{"variableId", "InteractDistance"}}, {} },
                { "n_scale", "math_multiply", "Forward * Distance", {460, 320}, {}, {} },
                { "n_target", "math_add", "Target Ray Endpoint", {680, 200}, {}, {} },
                { "n_print", "print_string", "Print Interaction", {900, 50}, {}, {{"In String", "Interacted with front target!"}} }
            };

            r.Links = {
                { "n_key", "Return", "n_branch", "Condition" },
                { "n_branch", "True", "n_print", "Exec" },
                { "n_get_rot", "Rotation", "n_fwd", "Rotation" },
                { "n_fwd", "Return", "n_scale", "A" },
                { "n_dist", "Value", "n_scale", "B" },
                { "n_get_loc", "Location", "n_target", "A" },
                { "n_scale", "Return", "n_target", "B" }
            };

            m_Recipes.push_back(r);
        }

        // ====================================================================
        // Recipe 6: Gameplay Ability Cooldown (Combat / GAS)
        // ====================================================================
        {
            BlueprintRecipe r;
            r.Id = "recipe_gas_ability_cooldown";
            r.Title = "Gameplay Ability Cooldown Gate";
            r.Category = "Combat";
            r.Subtitle = "Ability cooldown gate with timer delay and automatic recharge";
            r.Description = "Provides a clean cooldown gate pattern for character abilities. Checks cooldown lockout, fires the ability, locks activation, counts down duration, and safely resets state.";
            r.Difficulty = "Advanced";
            r.Icon = "shield";
            r.AccentColor = { 0.15f, 0.70f, 0.85f, 1.0f }; // Cyan

            r.Variables = {
                { "IsAbilityOnCooldown", BlueprintVariableType::Bool, "false", "Cooldown lockout flag" },
                { "CooldownDuration", BlueprintVariableType::Float, "2.5", "Ability recharge duration in seconds" }
            };

            r.Nodes = {
                { "n_event", "custom_event", "Event UseAbility", {0, 50}, {{"EventName", "UseAbility"}}, {} },
                { "n_get_cd", "get_var", "Get IsOnCooldown", {0, 180}, {{"variableId", "IsAbilityOnCooldown"}}, {} },
                { "n_not", "logical_not", "NOT (Is Ready)", {240, 180}, {}, {} },
                { "n_branch", "branch", "Branch (Can Cast?)", {460, 50}, {}, {} },
                { "n_set_cd_t", "set_var", "Lock Cooldown (True)", {680, 30}, {{"variableId", "IsAbilityOnCooldown"}}, {{"Value", "true"}} },
                { "n_print_cast", "print_string", "Print Fired", {900, 30}, {}, {{"In String", "Ability Activated!"}} },
                { "n_delay", "timer_delay", "Cooldown Delay", {1140, 30}, {}, {{"Duration", "2.5"}} },
                { "n_set_cd_f", "set_var", "Unlock Cooldown (False)", {1380, 30}, {{"variableId", "IsAbilityOnCooldown"}}, {{"Value", "false"}} },
                { "n_print_ready", "print_string", "Print Ready", {1600, 30}, {}, {{"In String", "Ability Ready!"}} }
            };

            r.Links = {
                { "n_event", "Exec", "n_branch", "Exec" },
                { "n_get_cd", "Value", "n_not", "A" },
                { "n_not", "Return", "n_branch", "Condition" },
                { "n_branch", "True", "n_set_cd_t", "Exec" },
                { "n_set_cd_t", "Exec", "n_print_cast", "Exec" },
                { "n_print_cast", "Exec", "n_delay", "Exec" },
                { "n_delay", "Completed", "n_set_cd_f", "Exec" },
                { "n_set_cd_f", "Exec", "n_print_ready", "Exec" }
            };

            m_Recipes.push_back(r);
        }
    }

    void BlueprintRecipesManager::LoadCustomRecipes() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Recipes",
            "Saved/Recipes"
        };

        for (const auto& dirPath : searchPaths) {
            if (!std::filesystem::exists(dirPath)) continue;

            for (const auto& entry : std::filesystem::directory_iterator(dirPath)) {
                if (entry.is_regular_file() && entry.path().extension() == ".json") {
                    try {
                        std::ifstream in(entry.path());
                        if (!in.is_open()) continue;
                        nlohmann::json j;
                        in >> j;

                        BlueprintRecipe r;
                        r.Id = j.value("id", entry.path().stem().string());
                        r.Title = j.value("title", "Custom Recipe");
                        r.Category = j.value("category", "Custom");
                        r.Subtitle = j.value("subtitle", "");
                        r.Description = j.value("description", "");
                        r.Difficulty = j.value("difficulty", "Intermediate");
                        r.Icon = j.value("icon", "book-open");
                        if (j.contains("color")) {
                            r.AccentColor = { j["color"][0], j["color"][1], j["color"][2], j["color"][3] };
                        }

                        if (j.contains("variables")) {
                            for (const auto& vJson : j["variables"]) {
                                RecipeVariable v;
                                v.Name = vJson.value("name", "");
                                v.DefaultValue = vJson.value("default", "0.0");
                                v.Description = vJson.value("desc", "");
                                std::string t = vJson.value("type", "Float");
                                if (t == "Int") v.Type = BlueprintVariableType::Int;
                                else if (t == "Bool") v.Type = BlueprintVariableType::Bool;
                                else if (t == "String") v.Type = BlueprintVariableType::String;
                                else if (t == "Vector3") v.Type = BlueprintVariableType::Vector3;
                                else v.Type = BlueprintVariableType::Float;
                                r.Variables.push_back(v);
                            }
                        }

                        if (j.contains("components")) {
                            for (const auto& cJson : j["components"]) {
                                RecipeComponent c;
                                c.Name = cJson.value("name", "");
                                c.Type = static_cast<ComponentType>(cJson.value("type", 0));
                                c.Description = cJson.value("desc", "");
                                r.Components.push_back(c);
                            }
                        }

                        if (j.contains("inputBindings")) {
                            for (const auto& b : j["inputBindings"]) {
                                r.InputBindings.push_back(b.get<std::string>());
                            }
                        }

                        if (j.contains("nodes")) {
                            for (const auto& nJson : j["nodes"]) {
                                RecipeNodeDef node;
                                node.Id = nJson.value("id", "");
                                node.Type = nJson.value("type", "");
                                node.Title = nJson.value("title", "");
                                node.Position = { nJson.value("x", 0.0f), nJson.value("y", 0.0f) };
                                if (nJson.contains("properties")) {
                                    node.Properties = nJson["properties"].get<std::unordered_map<std::string, std::string>>();
                                }
                                if (nJson.contains("pinDefaults")) {
                                    for (const auto& pdJson : nJson["pinDefaults"]) {
                                        std::string pName = pdJson.value("pin", "");
                                        std::string pVal = pdJson.value("value", "");
                                        if (!pName.empty()) {
                                            node.PinDefaults.push_back({ pName, pVal });
                                        }
                                    }
                                }
                                r.Nodes.push_back(node);
                            }
                        }

                        if (j.contains("links")) {
                            for (const auto& lJson : j["links"]) {
                                RecipeLinkDef l;
                                l.StartNodeId = lJson.value("startNode", "");
                                l.StartPinName = lJson.value("startPin", "");
                                l.EndNodeId = lJson.value("endNode", "");
                                l.EndPinName = lJson.value("endPin", "");
                                r.Links.push_back(l);
                            }
                        }

                        RegisterRecipe(r);
                    } catch (...) {}
                }
            }
        }
    }

    bool BlueprintRecipesManager::SaveCustomRecipe(const BlueprintRecipe& recipe) {
        try {
            std::string outDir = "EngineContent/Recipes";
            if (!std::filesystem::exists(outDir)) {
                std::filesystem::create_directories(outDir);
            }

            nlohmann::json j;
            j["id"] = recipe.Id;
            j["title"] = recipe.Title;
            j["category"] = recipe.Category;
            j["subtitle"] = recipe.Subtitle;
            j["description"] = recipe.Description;
            j["difficulty"] = recipe.Difficulty;
            j["icon"] = recipe.Icon;
            j["color"] = { recipe.AccentColor.r, recipe.AccentColor.g, recipe.AccentColor.b, recipe.AccentColor.a };

            j["variables"] = nlohmann::json::array();
            for (const auto& v : recipe.Variables) {
                nlohmann::json vj;
                vj["name"] = v.Name;
                vj["default"] = v.DefaultValue;
                vj["desc"] = v.Description;
                std::string typeStr = "Float";
                if (v.Type == BlueprintVariableType::Int) typeStr = "Int";
                else if (v.Type == BlueprintVariableType::Bool) typeStr = "Bool";
                else if (v.Type == BlueprintVariableType::String) typeStr = "String";
                else if (v.Type == BlueprintVariableType::Vector3) typeStr = "Vector3";
                vj["type"] = typeStr;
                j["variables"].push_back(vj);
            }

            j["components"] = nlohmann::json::array();
            for (const auto& c : recipe.Components) {
                nlohmann::json cj;
                cj["name"] = c.Name;
                cj["type"] = static_cast<int>(c.Type);
                cj["desc"] = c.Description;
                j["components"].push_back(cj);
            }

            j["inputBindings"] = recipe.InputBindings;

            j["nodes"] = nlohmann::json::array();
            for (const auto& n : recipe.Nodes) {
                nlohmann::json nj;
                nj["id"] = n.Id;
                nj["type"] = n.Type;
                nj["title"] = n.Title;
                nj["x"] = n.Position.x;
                nj["y"] = n.Position.y;
                nj["properties"] = n.Properties;

                nj["pinDefaults"] = nlohmann::json::array();
                for (const auto& pd : n.PinDefaults) {
                    nj["pinDefaults"].push_back({ {"pin", pd.first}, {"value", pd.second} });
                }
                j["nodes"].push_back(nj);
            }

            j["links"] = nlohmann::json::array();
            for (const auto& l : recipe.Links) {
                nlohmann::json lj;
                lj["startNode"] = l.StartNodeId;
                lj["startPin"] = l.StartPinName;
                lj["endNode"] = l.EndNodeId;
                lj["endPin"] = l.EndPinName;
                j["links"].push_back(lj);
            }

            std::string filePath = outDir + "/" + recipe.Id + ".json";
            std::ofstream out(filePath);
            if (!out.is_open()) return false;
            out << std::setw(4) << j << std::endl;

            Get().RegisterRecipe(recipe);
            return true;
        } catch (...) {
            return false;
        }
    }

    void BlueprintRecipesManager::ExecuteRecipeDrop(
        std::shared_ptr<BlueprintEditorPanel::State> state,
        const BlueprintRecipe& recipe,
        const glm::vec2& dropPos,
        const std::unordered_map<std::string, std::string>& varRemapping
    ) {
        if (!state) return;
        Ref<Engivix::UI::Graph> targetGraph = nullptr;
        Ref<Engivix::UI::SGraphPanel> graphPanel = state->GraphPanel.lock();
        if (graphPanel) {
            targetGraph = graphPanel->getGraph();
        }
        if (!targetGraph) {
            targetGraph = state->BlueprintGraph;
        }
        if (!targetGraph) return;

        std::unordered_map<std::string, std::string> idMap;
        std::vector<Ref<Engivix::UI::GraphNode>> createdNodes;

        float minX = std::numeric_limits<float>::max();
        float maxX = -std::numeric_limits<float>::max();
        float minY = std::numeric_limits<float>::max();
        float maxY = -std::numeric_limits<float>::max();

        // 1. Create Nodes
        for (const auto& nodeDef : recipe.Nodes) {
            auto node = NodeRegistry<BlueprintDomain>::Get().CreateNode(nodeDef.Type);
            if (!node) {
                node = CreateRef<Engivix::UI::GraphNode>("", nodeDef.Title);
                node->nodeType = nodeDef.Type;
            }

            std::string newId = "node_" + std::to_string((uint64_t)UUID());
            idMap[nodeDef.Id] = newId;

            node->id = newId;
            node->title = nodeDef.Title;
            node->position = dropPos + nodeDef.Position;

            // Update bounds
            minX = std::min(minX, node->position.x);
            maxX = std::max(maxX, node->position.x + 180.0f);
            minY = std::min(minY, node->position.y);
            maxY = std::max(maxY, node->position.y + 100.0f);

            // Copy and adapt properties (including variable remapping)
            node->properties = nodeDef.Properties;
            if (node->properties.contains("variableId")) {
                std::string originalVar = node->properties["variableId"];
                auto it = varRemapping.find(originalVar);
                if (it != varRemapping.end()) {
                    node->properties["variableId"] = it->second;
                }
                node->variableId = node->properties["variableId"];
            }

            // Pin defaults
            for (const auto& pinDef : nodeDef.PinDefaults) {
                for (auto& pin : node->inputPins) {
                    if (pin->name == pinDef.first) {
                        pin->defaultValue = pinDef.second;
                    }
                }
            }

            createdNodes.push_back(node);
        }

        // 2. Prepare Enclosing Colored Comment Box
        Ref<Engivix::UI::GraphNode> commentNode = nullptr;
        if (!createdNodes.empty() && minX < maxX) {
            std::string commentId = "comment_" + std::to_string((uint64_t)UUID());
            commentNode = CreateRef<Engivix::UI::GraphNode>(commentId, "[Recipe] " + recipe.Title);
            commentNode->isComment = true;
            commentNode->position = { minX - 35.0f, minY - 55.0f };
            commentNode->size = { (maxX - minX) + 70.0f, (maxY - minY) + 90.0f };
            commentNode->color = recipe.AccentColor;
        }

        // 3. Build Compound Undo Command
        auto compoundCmd = std::make_shared<Engivix::UI::CompoundEditCommand>("Install Recipe: " + recipe.Title);

        for (const auto& node : createdNodes) {
            compoundCmd->AddCommand(std::make_shared<Engivix::UI::CreateNodeCommand>(targetGraph.get(), node));
        }

        if (commentNode) {
            compoundCmd->AddCommand(std::make_shared<Engivix::UI::CreateNodeCommand>(targetGraph.get(), commentNode));
        }

        // 4. Resolve Links
        for (const auto& linkDef : recipe.Links) {
            auto startIt = idMap.find(linkDef.StartNodeId);
            auto endIt = idMap.find(linkDef.EndNodeId);
            if (startIt == idMap.end() || endIt == idMap.end()) continue;

            Ref<Engivix::UI::GraphNode> startNode = nullptr;
            Ref<Engivix::UI::GraphNode> endNode = nullptr;
            for (const auto& n : createdNodes) {
                if (n->id == startIt->second) startNode = n;
                if (n->id == endIt->second) endNode = n;
            }
            if (!startNode || !endNode) continue;

            Engivix::UI::GraphPin* startPin = nullptr;
            for (auto& p : startNode->outputPins) {
                if (p->name == linkDef.StartPinName) { startPin = p.get(); break; }
            }
            if (!startPin && !startNode->outputPins.empty()) startPin = startNode->outputPins[0].get();

            Engivix::UI::GraphPin* endPin = nullptr;
            for (auto& p : endNode->inputPins) {
                if (p->name == linkDef.EndPinName) { endPin = p.get(); break; }
            }
            if (!endPin && !endNode->inputPins.empty()) endPin = endNode->inputPins[0].get();

            if (startPin && endPin) {
                compoundCmd->AddCommand(std::make_shared<Engivix::UI::ConnectPinsCommand>(targetGraph.get(), startPin, endPin, true));
            }
        }

        // 5. Execute compound command
        Engivix::CommandHistory::ExecuteCommand(compoundCmd);

        // 6. Refresh Graph Panel & Selection
        if (graphPanel) {
            graphPanel->syncNodeWidgets();
            graphPanel->clearSelection();
            for (auto& widget : graphPanel->getNodeWidgets()) {
                for (auto& cn : createdNodes) {
                    if (widget->getNode() && widget->getNode()->id == cn->id) {
                        graphPanel->selectNode(widget, true);
                    }
                }
            }
        }

        state->MarkDirty();
        ENG_CORE_INFO("[Blueprint Recipes] Installed Blueprint Recipe: {}", recipe.Title);
    }

    void BlueprintRecipesManager::ShowRecipeSetupAssistant(
        std::shared_ptr<BlueprintEditorPanel::State> state,
        const BlueprintRecipe& recipe,
        const glm::vec2& dropPos
    ) {
        if (!state) return;

        // Check missing variables
        std::vector<RecipeVariable> missingVars;
        std::vector<std::string> existingVarNames;

        if (state->CurrentBlueprint) {
            for (const auto& ev : state->CurrentBlueprint->Variables) {
                existingVarNames.push_back(ev.Name);
            }

            for (const auto& rv : recipe.Variables) {
                bool found = false;
                for (const auto& ev : state->CurrentBlueprint->Variables) {
                    if (ev.Name == rv.Name) {
                        found = true;
                        break;
                    }
                }
                if (!found) missingVars.push_back(rv);
            }
        }

        // Check missing components
        std::vector<RecipeComponent> missingComps;
        if (state->CurrentBlueprint) {
            for (const auto& rc : recipe.Components) {
                bool found = false;
                for (const auto& ec : state->CurrentBlueprint->Components) {
                    if (ec.Type == rc.Type || ec.Name == rc.Name) {
                        found = true;
                        break;
                    }
                }
                if (!found) missingComps.push_back(rc);
            }
        }

        // Fast path: if nothing is missing, drop directly!
        if (missingVars.empty() && missingComps.empty()) {
            ExecuteRecipeDrop(state, recipe, dropPos, {});
            return;
        }

        // Open Recipe Doctor Dialog
        using namespace Engivix::UI;
        Ref<SFormDialog> dialog;
        SAssignNew(dialog, SFormDialog);
        dialog->construct();
        dialog->title("Recipe Setup Assistant: " + recipe.Title).size({540, 480});

        auto remappingPtr = std::make_shared<std::unordered_map<std::string, std::string>>();
        auto varsToCreatePtr = std::make_shared<std::vector<RecipeVariable>>(missingVars);
        auto compsToCreatePtr = std::make_shared<std::vector<RecipeComponent>>(missingComps);

        // Header Description
        auto descText = SNew(STextBlock)
            .text(recipe.Description)
            .fontSize(12.5f)
            .color(glm::vec4(0.75f, 0.75f, 0.80f, 1.0f));
        dialog->addWidgetSection(descText);

        // Components Section
        if (!missingComps.empty()) {
            auto compListVBox = SNew(SVerticalBox).spacing(4)
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        SNew(SIcon).iconName("alert-triangle").size(14.0f).color(glm::vec4(1.0f, 0.75f, 0.3f, 1.0f))
                    ]
                    + hSlot().autoWidth().vCenter()[
                        SNew(STextBlock)
                            .text("Missing Recommended Components:")
                            .bold()
                            .fontSize(12.0f)
                            .color(glm::vec4(1.0f, 0.75f, 0.3f, 1.0f))
                    ]
                ];

            for (const auto& mc : missingComps) {
                *compListVBox << vSlot().autoHeight()[
                    SNew(STextBlock)
                        .text("- " + mc.Name + ": " + mc.Description)
                        .fontSize(11.5f)
                        .color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
                ];
            }

            auto compBanner = SNew(SBorder)
                .backgroundColor(glm::vec4(0.25f, 0.16f, 0.08f, 1.0f))
                .borderColor(glm::vec4(0.85f, 0.5f, 0.1f, 1.0f))
                .cornerRadius(4)
                .p(6)[compListVBox];

            auto autoConfigContent = SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().autoWidth().vCenter()[
                    SNew(SIcon).iconName("wand-sparkles").size(13.0f).color(glm::vec4(1.0f, 0.85f, 0.3f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    SNew(STextBlock).text("Auto-Configure Missing Components").fontSize(12.0f).bold()
                ];

            auto autoConfigBtnBuilder = SNew(SButton)
                .padding(16, 7)
                .cornerRadius(5.0f)
                .color(glm::vec4(0.24f, 0.22f, 0.18f, 1.0f))[autoConfigContent];
            Ref<SButton> pAutoConfigBtn = autoConfigBtnBuilder.widget;
            pAutoConfigBtn->onClicked([state, compsToCreatePtr, pAutoConfigBtn]() {
                if (state && state->CurrentBlueprint) {
                    for (const auto& c : *compsToCreatePtr) {
                        BlueprintAsset::BlueprintComponentNode node;
                        node.Id = UUID();
                        node.Name = c.Name;
                        node.Type = c.Type;
                        state->CurrentBlueprint->Components.push_back(node);
                    }
                    compsToCreatePtr->clear();
                    if (state->ComponentsContainer) {
                        state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
                    }
                    auto configuredContent = SNew(SHorizontalBox).spacing(5).vCenter()
                        + hSlot().autoWidth().vCenter()[
                            SNew(SIcon).iconName("check").size(13.0f).color(glm::vec4(0.3f, 0.9f, 0.4f, 1.0f))
                        ]
                        + hSlot().autoWidth().vCenter()[
                            SNew(STextBlock).text("Components Configured Successfully!").fontSize(12.0f).bold().color(glm::vec4(0.3f, 0.9f, 0.4f, 1.0f))
                        ];
                    pAutoConfigBtn->setContent(configuredContent);
                }
            });

            dialog->addWidgetSection(compBanner);
            dialog->addWidgetSection(pAutoConfigBtn);
        }

        // Variables Section
        if (!missingVars.empty()) {
            auto varHeader = SNew(STextBlock)
                .text("Required Variables (Select to Auto-Create or Remap):")
                .bold()
                .fontSize(12.0f)
                .color(glm::vec4(0.4f, 0.8f, 1.0f, 1.0f));
            dialog->addWidgetSection(varHeader);

            for (size_t i = 0; i < missingVars.size(); ++i) {
                const auto& v = missingVars[i];
                std::string typeStr = "Float";
                if (v.Type == BlueprintVariableType::Int) typeStr = "Int";
                else if (v.Type == BlueprintVariableType::Bool) typeStr = "Bool";
                else if (v.Type == BlueprintVariableType::String) typeStr = "String";
                else if (v.Type == BlueprintVariableType::Vector3) typeStr = "Vector3";

                auto row = SNew(SHorizontalBox).spacing(8).vCenter();
                auto chk = SNew(SCheckbox).label(v.Name + " (" + typeStr + ") - Default: " + v.DefaultValue).isChecked(true);
                *row << hSlot().fill().vCenter()[chk];

                if (!existingVarNames.empty()) {
                    auto mapCombo = SNew(SComboBox);
                    mapCombo->addItem("Create New");
                    for (const auto& evn : existingVarNames) {
                        mapCombo->addItem("Map to: " + evn);
                    }
                    mapCombo->selectIndex(0);
                    std::string varKey = v.Name;
                    mapCombo->onSelectionChanged([remappingPtr, varKey, existingVarNames](int idx, const FComboBoxItem&) {
                        if (idx > 0 && idx - 1 < (int)existingVarNames.size()) {
                            (*remappingPtr)[varKey] = existingVarNames[idx - 1];
                        } else {
                            remappingPtr->erase(varKey);
                        }
                    });
                    *row << hSlot().autoWidth().vCenter()[mapCombo];
                }

                dialog->addWidgetSection(row);
            }
        }

        // Action Buttons
        WeakRef<SFormDialog> weakDialog = dialog;
        dialog->addAction("Cancel", [weakDialog]() mutable {
            if (auto d = weakDialog.lock()) d->close(false);
        });

        dialog->addAction("Apply & Drop into Graph", [weakDialog, weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), recipe, dropPos, varsToCreatePtr, compsToCreatePtr, remappingPtr]() mutable {
            auto state = weakState.lock();
            if (state && state->CurrentBlueprint) {
                // 1. Create components if user didn't click the auto-configure button yet
                for (const auto& c : *compsToCreatePtr) {
                    BlueprintAsset::BlueprintComponentNode node;
                    node.Id = UUID();
                    node.Name = c.Name;
                    node.Type = c.Type;
                    state->CurrentBlueprint->Components.push_back(node);
                }
                if (!compsToCreatePtr->empty() && state->ComponentsContainer) {
                    state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
                }

                // 2. Create missing variables that weren't remapped
                for (const auto& mv : *varsToCreatePtr) {
                    if (remappingPtr->find(mv.Name) != remappingPtr->end()) {
                        continue; // User mapped to existing variable
                    }
                    BlueprintVariable v;
                    v.Id = UUID();
                    v.Name = mv.Name;
                    v.Type = mv.Type;
                    v.DefaultValue = mv.DefaultValue;
                    v.Tooltip = mv.Description;
                    v.Category = recipe.Category;
                    state->CurrentBlueprint->Variables.push_back(v);
                }

                if (state->VariablesContainer) {
                    state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
                }

                // 3. Drop into graph
                ExecuteRecipeDrop(state, recipe, dropPos, *remappingPtr);
            }
            if (auto d = weakDialog.lock()) d->close(true);
        });

        dialog->show();
    }

    void BlueprintRecipesManager::ShowSaveSelectionDialog(
        std::shared_ptr<BlueprintEditorPanel::State> state,
        const std::vector<Ref<Engivix::UI::SGraphNode>>& selectedNodes
    ) {
        if (!state || selectedNodes.empty()) return;

        using namespace Engivix::UI;
        Ref<SFormDialog> dialog;
        SAssignNew(dialog, SFormDialog);
        dialog->construct();
        dialog->title("Save Selection as Blueprint Recipe").size({420, 320});

        auto titlePtr = std::make_shared<std::string>("Custom Logic Recipe");
        auto categoryPtr = std::make_shared<std::string>("Custom");
        auto descPtr = std::make_shared<std::string>("Custom reusable node assembly.");

        auto titleInput = SNew(SEditableText)
            .text("Custom Logic Recipe")
            .onTextChanged([titlePtr](const std::string& t){ *titlePtr = t; });

        auto catCombo = SNew(SComboBox);
        catCombo->addItem("Custom");
        catCombo->addItem("Movement");
        catCombo->addItem("Combat");
        catCombo->addItem("Camera");
        catCombo->addItem("Interaction");
        catCombo->addItem("Utility");
        catCombo->selectIndex(0);
        catCombo->onSelectionChanged([categoryPtr](int, const FComboBoxItem& item){ *categoryPtr = item.label; });

        auto descInput = SNew(SEditableText)
            .text("Custom reusable node assembly.")
            .onTextChanged([descPtr](const std::string& d){ *descPtr = d; });

        dialog->addInputSection("Recipe Title:", titleInput);
        dialog->addInputSection("Category:", catCombo);
        dialog->addInputSection("Description:", descInput);

        WeakRef<SFormDialog> weakDialog = dialog;
        dialog->addAction("Cancel", [weakDialog]() mutable {
            if (auto d = weakDialog.lock()) d->close(false);
        });
        dialog->addAction("Save Recipe", [weakDialog, weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), selectedNodes, titlePtr, categoryPtr, descPtr]() mutable {
            auto state = weakState.lock();
            if (!state) {
                if (auto d = weakDialog.lock()) d->close(false);
                return;
            }

            BlueprintRecipe r;
            r.Id = "custom_recipe_" + std::to_string((uint64_t)UUID());
            r.Title = titlePtr->empty() ? "Custom Recipe" : *titlePtr;
            r.Category = categoryPtr->empty() ? "Custom" : *categoryPtr;
            r.Description = *descPtr;
            r.Difficulty = "Custom";
            r.Icon = "book-open";
            r.AccentColor = { 0.15f, 0.70f, 0.45f, 1.0f };

            Ref<Engivix::UI::Graph> activeGraph = nullptr;
            if (auto activePanel = state->GraphPanel.lock()) {
                activeGraph = activePanel->getGraph();
            }
            if (!activeGraph && !selectedNodes.empty() && selectedNodes[0]->getNode()) {
                const std::string& firstNodeId = selectedNodes[0]->getNode()->id;
                if (state->BlueprintGraph && state->BlueprintGraph->findNodeById(firstNodeId)) {
                    activeGraph = state->BlueprintGraph;
                } else if (state->ConstructionGraph && state->ConstructionGraph->findNodeById(firstNodeId)) {
                    activeGraph = state->ConstructionGraph;
                } else {
                    for (const auto& [funcName, funcGraph] : state->FunctionGraphs) {
                        if (funcGraph && funcGraph->findNodeById(firstNodeId)) {
                            activeGraph = funcGraph;
                            break;
                        }
                    }
                }
            }
            if (!activeGraph) {
                activeGraph = state->BlueprintGraph;
            }

            glm::vec2 originPos = selectedNodes[0]->getNode() ? selectedNodes[0]->getNode()->position : glm::vec2(0.0f);

            std::unordered_map<std::string, bool> varNames;

            // Extract nodes
            for (size_t i = 0; i < selectedNodes.size(); ++i) {
                auto node = selectedNodes[i]->getNode();
                if (!node || node->isComment) continue;

                RecipeNodeDef nd;
                nd.Id = node->id;
                nd.Type = node->nodeType;
                nd.Title = node->title;
                nd.Position = node->position - originPos;
                nd.Properties = node->properties;

                if (!node->variableId.empty()) {
                    nd.Properties["variableId"] = node->variableId;
                    varNames[node->variableId] = true;
                } else if (node->properties.contains("variableId") && !node->properties.at("variableId").empty()) {
                    varNames[node->properties.at("variableId")] = true;
                }

                // Extract pin defaults
                for (const auto& pin : node->inputPins) {
                    if (!pin->defaultValue.empty() && !pin->isConnected()) {
                        nd.PinDefaults.push_back({ pin->name, pin->defaultValue });
                    }
                }

                // Extract input bindings if key node
                if (node->nodeType.find("input_") == 0) {
                    std::string key = node->properties.contains("Key") ? node->properties.at("Key") : "";
                    if (!key.empty()) {
                        std::string bindingName = key + " (Action)";
                        if (std::find(r.InputBindings.begin(), r.InputBindings.end(), bindingName) == r.InputBindings.end()) {
                            r.InputBindings.push_back(bindingName);
                        }
                    }
                }

                // Extract referenced components
                if (state->CurrentBlueprint) {
                    for (const auto& comp : state->CurrentBlueprint->Components) {
                        if (node->title.find(comp.Name) != std::string::npos || 
                            (node->properties.contains("ComponentName") && node->properties.at("ComponentName") == comp.Name)) {
                            bool alreadyAdded = false;
                            for (const auto& existingComp : r.Components) {
                                if (existingComp.Name == comp.Name) { alreadyAdded = true; break; }
                            }
                            if (!alreadyAdded) {
                                r.Components.push_back({ comp.Name, comp.Type, "Component referenced by recipe" });
                            }
                        }
                    }
                }

                r.Nodes.push_back(nd);
            }

            // Extract internal links between selected nodes from active graph
            for (const auto& nd : r.Nodes) {
                auto* node = activeGraph ? activeGraph->findNodeById(nd.Id) : nullptr;
                if (!node) continue;

                for (const auto& pin : node->outputPins) {
                    for (const auto& link : pin->links) {
                        if (link && link->endPin && link->endPin->node) {
                            std::string targetNodeId = link->endPin->node->id;
                            bool isTargetSelected = false;
                            for (const auto& other : r.Nodes) {
                                if (other.Id == targetNodeId) {
                                    isTargetSelected = true;
                                    break;
                                }
                            }
                            if (isTargetSelected) {
                                r.Links.push_back({ nd.Id, pin->name, targetNodeId, link->endPin->name });
                            }
                        }
                    }
                }
            }

            // Extract variables (matching by Name or UUID)
            if (state->CurrentBlueprint) {
                std::unordered_map<std::string, std::string> idToNameMap;
                for (const auto& kv : varNames) {
                    for (const auto& bpVar : state->CurrentBlueprint->Variables) {
                        std::string idStr = std::to_string((uint64_t)bpVar.Id);
                        if (bpVar.Name == kv.first || idStr == kv.first) {
                            r.Variables.push_back({ bpVar.Name, bpVar.Type, bpVar.DefaultValue, bpVar.Tooltip });
                            idToNameMap[kv.first] = bpVar.Name;
                            break;
                        }
                    }
                }

                // Canonicalize variableId to portable variable Name in recipe node definitions
                for (auto& nd : r.Nodes) {
                    if (nd.Properties.contains("variableId")) {
                        auto it = idToNameMap.find(nd.Properties["variableId"]);
                        if (it != idToNameMap.end()) {
                            nd.Properties["variableId"] = it->second;
                        }
                    }
                }
            }

            BlueprintRecipesManager::Get().SaveCustomRecipe(r);

            if (state->RecipesContainer) {
                state->RecipesContainer->setContent(BuildRecipesPanel(state));
            }

            ENG_CORE_INFO("[Blueprint Recipes] Recipe '{}' saved to library!", r.Title);

            if (auto d = weakDialog.lock()) d->close(true);
        });

        dialog->show();
    }

    Ref<Engivix::UI::SWidget> BlueprintRecipesManager::BuildRecipesPanel(const std::shared_ptr<BlueprintEditorPanel::State>& state) {
        using namespace Engivix::UI;
        auto panel = SNew(SVerticalBox).spacing(8).p(8);

        // Header Title
        *panel << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(8).vCenter()
            + hSlot().autoWidth().vCenter()[
                SNew(SIcon).iconName("book-open").size(18.0f).color(glm::vec4(0.2f, 0.7f, 1.0f, 1.0f))
            ]
            + hSlot().fill().vCenter()[
                SNew(STextBlock).text("BLUEPRINT RECIPES").bold().fontSize(14.5f).color(glm::vec4(0.95f, 0.95f, 0.98f, 1.0f))
            ]
        ];

        // Subtitle
        *panel << vSlot().autoHeight()[
            SNew(STextBlock).text("Drop-in verified gameplay node assemblies").fontSize(12.0f).color(glm::vec4(0.65f, 0.65f, 0.70f, 1.0f))
        ];

        // Separator
        *panel << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(glm::vec4(0.22f, 0.22f, 0.26f, 1.0f)).heightOverride(1.0f)[SNew(SSpacer).height(1)]
        ];

        // Search Box
        auto searchBox = SNew(SEditableText)
            .placeholder("Search Recipes...")
            .text(state->RecipeSearchQuery)
            .onTextChanged([state](const std::string& txt) {
                state->RecipeSearchQuery = txt;
                if (state->RecipesContainer) {
                    state->RecipesContainer->setContent(BuildRecipesPanel(state));
                }
            });
        *panel << vSlot().autoHeight().p(0, 3, 0, 3)[searchBox];

        // Category Filter Pills
        std::vector<std::string> categories = { "All", "Movement", "Combat", "Camera", "Interaction", "Custom" };
        auto catHBox = SNew(SHorizontalBox).spacing(5);
        for (const auto& cat : categories) {
            bool isActive = (state->SelectedRecipeCategory == cat);
            glm::vec4 btnBg = isActive ? glm::vec4(0.15f, 0.45f, 0.85f, 1.0f) : glm::vec4(0.16f, 0.16f, 0.19f, 0.9f);

            auto catBtn = SNew(SButton)
                .text(cat)
                .fontSize(11.5f)
                .padding(8, 5)
                .color(btnBg)
                .onClicked([state, cat]() {
                    state->SelectedRecipeCategory = cat;
                    if (state->RecipesContainer) {
                        state->RecipesContainer->setContent(BuildRecipesPanel(state));
                    }
                });
            *catHBox << hSlot().autoWidth()[catBtn];
        }
        *panel << vSlot().autoHeight()[catHBox];

        // Scrollbox of Recipe Cards
        auto cardsList = SNew(SVerticalBox).spacing(10);

        auto matchesQuery = [](const std::string& text, const std::string& query) {
            if (query.empty()) return true;
            auto it = std::search(
                text.begin(), text.end(),
                query.begin(), query.end(),
                [](char ch1, char ch2) { return std::tolower(ch1) == std::tolower(ch2); }
            );
            return (it != text.end());
        };

        const auto& recipes = Get().GetAllRecipes();
        int matchingCount = 0;

        for (const auto& r : recipes) {
            if (state->SelectedRecipeCategory != "All" && r.Category != state->SelectedRecipeCategory) {
                continue;
            }

            if (!matchesQuery(r.Title, state->RecipeSearchQuery) &&
                !matchesQuery(r.Subtitle, state->RecipeSearchQuery) &&
                !matchesQuery(r.Description, state->RecipeSearchQuery)) {
                continue;
            }

            matchingCount++;

            // Recipe Card Widget
            auto cardBox = SNew(SVerticalBox).spacing(8).p(12);

            // Card Top Row: Category pill + Complexity pill + Node Count
            auto topRow = SNew(SHorizontalBox).spacing(6).vCenter();
            auto catBadge = SNew(SBorder)
                .backgroundColor(r.AccentColor * glm::vec4(0.35f, 0.35f, 0.35f, 1.0f))
                .borderColor(r.AccentColor)
                .borderThickness(1.0f)
                .cornerRadius(4)
                .p(8, 3)[
                    SNew(STextBlock).text(r.Category).fontSize(11.0f).bold().color(r.AccentColor)
                ];

            auto diffBadge = SNew(SBorder)
                .backgroundColor(glm::vec4(0.18f, 0.18f, 0.22f, 1.0f))
                .cornerRadius(4)
                .p(8, 3)[
                    SNew(STextBlock).text(r.Difficulty).fontSize(11.0f).bold().color(glm::vec4(0.75f, 0.75f, 0.8f, 1.0f))
                ];

            *topRow << hSlot().autoWidth().vCenter()[catBadge];
            *topRow << hSlot().autoWidth().vCenter()[diffBadge];
            *topRow << hSlot().fill().vCenter()[SNew(SSpacer)];

            // Node count chip
            char nodeCountBuf[32];
            snprintf(nodeCountBuf, sizeof(nodeCountBuf), "%d Nodes", (int)r.Nodes.size());
            *topRow << hSlot().autoWidth().vCenter()[
                SNew(STextBlock).text(nodeCountBuf).fontSize(12.0f).bold().color(glm::vec4(0.65f, 0.65f, 0.7f, 1.0f))
            ];

            *cardBox << vSlot().autoHeight()[topRow];

            // Card Title Row
            auto titleRow = SNew(SHorizontalBox).spacing(8).vCenter();
            auto iconWidget = SNew(SIcon).iconName(r.Icon).size(20.0f).color(r.AccentColor);
            auto titleLabel = SNew(STextBlock).text(r.Title).bold().fontSize(14.5f).color(glm::vec4(0.96f, 0.96f, 0.98f, 1.0f));
            *titleRow << hSlot().autoWidth().vCenter()[iconWidget];
            *titleRow << hSlot().fill().vCenter()[titleLabel];
            *cardBox << vSlot().autoHeight()[titleRow];

            // Subtitle
            if (!r.Subtitle.empty()) {
                *cardBox << vSlot().autoHeight()[
                    SNew(STextBlock).text(r.Subtitle).fontSize(12.0f).color(glm::vec4(0.75f, 0.75f, 0.80f, 1.0f))
                ];
            }

            // Requirements summary chip rows (split into 2 rows when both variables/keys and components exist)
            auto reqContainer = SNew(SVerticalBox).spacing(5);
            auto reqRow1 = SNew(SHorizontalBox).spacing(6).vCenter();
            auto reqRow2 = SNew(SHorizontalBox).spacing(6).vCenter();
            bool hasRow2 = false;

            if (!r.Variables.empty()) {
                char varBuf[32];
                snprintf(varBuf, sizeof(varBuf), "%d Vars", (int)r.Variables.size());
                auto varChip = SNew(SHorizontalBox).spacing(5).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        SNew(SIcon).iconName("variable").size(12.0f).color(glm::vec4(0.5f, 0.75f, 0.95f, 1.0f))
                    ]
                    + hSlot().autoWidth().vCenter()[
                        SNew(STextBlock).text(varBuf).fontSize(11.5f).color(glm::vec4(0.65f, 0.85f, 1.0f, 1.0f))
                    ];

                *reqRow1 << hSlot().autoWidth()[
                    SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.18f, 0.25f, 1.0f)).cornerRadius(4).p(7, 3)[varChip]
                ];
            }

            for (const auto& inKey : r.InputBindings) {
                auto keyChip = SNew(SHorizontalBox).spacing(5).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        SNew(SIcon).iconName("keyboard").size(12.0f).color(glm::vec4(0.95f, 0.75f, 0.45f, 1.0f))
                    ]
                    + hSlot().autoWidth().vCenter()[
                        SNew(STextBlock).text(inKey).fontSize(11.5f).color(glm::vec4(1.0f, 0.82f, 0.55f, 1.0f))
                    ];

                *reqRow1 << hSlot().autoWidth()[
                    SNew(SBorder).backgroundColor(glm::vec4(0.24f, 0.18f, 0.12f, 1.0f)).cornerRadius(4).p(7, 3)[keyChip]
                ];
            }

            for (const auto& c : r.Components) {
                auto compChip = SNew(SHorizontalBox).spacing(5).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        SNew(SIcon).iconName("box").size(12.0f).color(glm::vec4(0.45f, 0.85f, 0.55f, 1.0f))
                    ]
                    + hSlot().autoWidth().vCenter()[
                        SNew(STextBlock).text(c.Name).fontSize(11.5f).color(glm::vec4(0.55f, 0.92f, 0.65f, 1.0f))
                    ];

                if (!r.Variables.empty() || !r.InputBindings.empty()) {
                    hasRow2 = true;
                    *reqRow2 << hSlot().autoWidth()[
                        SNew(SBorder).backgroundColor(glm::vec4(0.14f, 0.22f, 0.16f, 1.0f)).cornerRadius(4).p(7, 3)[compChip]
                    ];
                } else {
                    *reqRow1 << hSlot().autoWidth()[
                        SNew(SBorder).backgroundColor(glm::vec4(0.14f, 0.22f, 0.16f, 1.0f)).cornerRadius(4).p(7, 3)[compChip]
                    ];
                }
            }

            *reqContainer << vSlot().autoHeight()[reqRow1];
            if (hasRow2) {
                *reqContainer << vSlot().autoHeight()[reqRow2];
            }
            *cardBox << vSlot().autoHeight()[reqContainer];

            // Action Buttons Row: [Drop into Graph] & [Doctor]
            auto actionsRow = SNew(SHorizontalBox).spacing(8).vCenter();

            auto dropContent = SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().autoWidth().vCenter()[SNew(SIcon).iconName("download").size(15.0f).color(glm::vec4(1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Drop into Graph").fontSize(13.0f).bold().color(glm::vec4(1.0f))];

            auto dropBtn = SNew(SButton)
                .padding(10, 8)
                .color(glm::vec4(0.14f, 0.42f, 0.75f, 1.0f))
                .onClicked([state, r]() {
                    glm::vec2 spawnPos = { 120.0f, 160.0f };
                    if (state && state->BlueprintGraph && !state->BlueprintGraph->getNodes().empty()) {
                        float maxNodeX = 0.0f;
                        for (const auto& n : state->BlueprintGraph->getNodes()) {
                            if (n) maxNodeX = std::max(maxNodeX, n->position.x + 240.0f);
                        }
                        spawnPos.x = maxNodeX + 60.0f;
                        spawnPos.y = 120.0f;
                    }
                    ShowRecipeSetupAssistant(state, r, spawnPos);
                })
                [dropContent];

            auto doctorContent = SNew(SHorizontalBox).spacing(5).vCenter()
                + hSlot().autoWidth().vCenter()[SNew(SIcon).iconName("stethoscope").size(14.0f).color(glm::vec4(0.4f, 0.85f, 1.0f, 1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Doctor").fontSize(12.5f).bold().color(glm::vec4(0.9f, 0.92f, 0.95f, 1.0f))];

            auto doctorBtn = SNew(SButton)
                .padding(10, 8)
                .color(glm::vec4(0.20f, 0.20f, 0.25f, 1.0f))
                .onClicked([state, r]() {
                    ShowRecipeSetupAssistant(state, r, { 200.0f, 200.0f });
                })
                [doctorContent];

            *actionsRow << hSlot().fill()[dropBtn];
            *actionsRow << hSlot().autoWidth()[doctorBtn];
            *cardBox << vSlot().autoHeight()[actionsRow];

            // Wrap Card in sleek stylized border with left accent line
            auto cardBorder = SNew(SBorder)
                .backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 1.0f))
                .borderColor(glm::vec4(0.24f, 0.24f, 0.28f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(7.0f)
                [cardBox];

            *cardsList << vSlot().autoHeight()[cardBorder];
        }

        if (matchingCount == 0) {
            *cardsList << vSlot().autoHeight().p(16)[
                SNew(STextBlock)
                    .text("No matching Blueprint recipes found.")
                    .fontSize(11)
                    .color(glm::vec4(0.55f, 0.55f, 0.55f, 1.0f))
            ];
        }

        auto scrollBox = SNew(SScrollBox)[cardsList];
        *panel << vSlot().fill()[scrollBox];

        return SNew(SBorder).backgroundColor(glm::vec4(0.09f, 0.09f, 0.11f, 1.0f)).cornerRadius(4)[panel];
    }

}
