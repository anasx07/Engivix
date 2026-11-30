#pragma once

#include "Engivix/Core.h"
#include "BlueprintEditorPanel.h"
#include "Engivix/Core/BlueprintAsset.h"
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

namespace Engivix::UI {
    class SWidget;
    class Graph;
    class SGraphNode;
}

namespace Engivix {

    struct RecipeVariable {
        std::string Name;
        BlueprintVariableType Type = BlueprintVariableType::Float;
        std::string DefaultValue = "0.0";
        std::string Description;
    };

    struct RecipeComponent {
        std::string Name;
        ComponentType Type = ComponentType::StaticMesh;
        std::string Description;
    };

    struct RecipeNodeDef {
        std::string Id;
        std::string Type;
        std::string Title;
        glm::vec2 Position = { 0.0f, 0.0f };
        std::unordered_map<std::string, std::string> Properties;
        std::vector<std::pair<std::string, std::string>> PinDefaults; // PinName -> DefaultValue
    };

    struct RecipeLinkDef {
        std::string StartNodeId;
        std::string StartPinName;
        std::string EndNodeId;
        std::string EndPinName;
    };

    struct BlueprintRecipe {
        std::string Id;
        std::string Title;
        std::string Category = "General"; // Movement, Combat, Camera, Interaction, Custom
        std::string Subtitle;
        std::string Description;
        std::string Difficulty = "Intermediate"; // Essential, Intermediate, Advanced
        std::string Icon = "zap";
        glm::vec4 AccentColor = { 0.12f, 0.58f, 0.95f, 1.0f };

        std::vector<RecipeVariable> Variables;
        std::vector<RecipeComponent> Components;
        std::vector<std::string> InputBindings;
        std::vector<RecipeNodeDef> Nodes;
        std::vector<RecipeLinkDef> Links;
    };

    class ENG_BLUEPRINT_EDITOR_API BlueprintRecipesManager {
    public:
        static BlueprintRecipesManager& Get();

        const std::vector<BlueprintRecipe>& GetAllRecipes();
        const BlueprintRecipe* FindRecipe(const std::string& id);
        void RegisterRecipe(const BlueprintRecipe& recipe);
        void LoadCustomRecipes();
        bool SaveCustomRecipe(const BlueprintRecipe& recipe);

        // Core Operations
        static void ExecuteRecipeDrop(
            std::shared_ptr<BlueprintEditorPanel::State> state,
            const BlueprintRecipe& recipe,
            const glm::vec2& dropPos,
            const std::unordered_map<std::string, std::string>& varRemapping = {}
        );

        static void ShowRecipeSetupAssistant(
            std::shared_ptr<BlueprintEditorPanel::State> state,
            const BlueprintRecipe& recipe,
            const glm::vec2& dropPos
        );

        static void ShowSaveSelectionDialog(
            std::shared_ptr<BlueprintEditorPanel::State> state,
            const std::vector<Ref<Engivix::UI::SGraphNode>>& selectedNodes
        );

        static Ref<Engivix::UI::SWidget> BuildRecipesPanel(const std::shared_ptr<BlueprintEditorPanel::State>& state);

    private:
        BlueprintRecipesManager();
        void PopulateBuiltinRecipes();

        std::vector<BlueprintRecipe> m_Recipes;
        bool m_Initialized = false;
    };

}
