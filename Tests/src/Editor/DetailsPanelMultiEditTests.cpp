#include <gtest/gtest.h>
#include "Editor/Panels/DetailsPanel/DetailCustomizationRegistry.h"
#include "Editor/Panels/DetailsPanel/DetailCustomizations.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include <algorithm>
#include <string>
#include <vector>

using namespace Engivix;
using namespace Engivix::UI;

namespace {

    template<typename TWidget>
    void CollectWidgets(const Ref<SWidget>& root, std::vector<Ref<TWidget>>& out) {
        if (!root) return;
        if (auto typed = dynamic_pointer_cast<TWidget>(root)) {
            out.push_back(typed);
        }
        root->onVisitChildren([&](Ref<SWidget> child) {
            CollectWidgets<TWidget>(child, out);
        });
    }

    inline void ForceConstructTree(const Ref<SWidget>& root) {
        if (root) {
            root->computeDesiredSize();
        }
    }

    bool ContainsText(const Ref<SWidget>& root, const std::string& needle) {
        std::vector<Ref<STextBlock>> textBlocks;
        CollectWidgets(root, textBlocks);
        for (const auto& tb : textBlocks) {
            if (tb->getText().find(needle) != std::string::npos) return true;
        }
        std::vector<Ref<SLabel>> labels;
        CollectWidgets(root, labels);
        for (const auto& lbl : labels) {
            if (lbl->getText().find(needle) != std::string::npos) return true;
        }
        return false;
    }

    std::vector<std::string> GetCommonRegistryComponentNames(const std::shared_ptr<Scene>& scene, const std::vector<entt::entity>& entities) {
        DetailCustomizationRegistry::InitDefaultCustomizations();
        std::vector<std::string> names;
        for (const auto& entry : DetailCustomizationRegistry::GetEntries()) {
            bool allHave = std::all_of(entities.begin(), entities.end(), [&](entt::entity e) {
                return entry.HasComponent(Entity(e, scene.get()));
            });
            if (allHave) {
                names.push_back(entry.ComponentName);
            }
        }
        return names;
    }

}

TEST(DetailsPanelMultiEditTests, CommonComponentIntersectionFiltersMismatchedComponents) {
    auto scene = std::make_shared<Scene>();
    Entity e1 = scene->CreateEntity("CubeA");
    e1.AddComponent<DirectionalLightComponent>();
    e1.AddComponent<BoxColliderComponent>();

    Entity e2 = scene->CreateEntity("SphereB");
    e2.AddComponent<DirectionalLightComponent>();
    e2.AddComponent<SphereColliderComponent>();

    auto common = GetCommonRegistryComponentNames(scene, { e1.GetHandle(), e2.GetHandle() });
    auto hasName = [&](const std::string& name) {
        return std::find(common.begin(), common.end(), name) != common.end();
    };

    EXPECT_TRUE(hasName("Transform"));
    EXPECT_TRUE(hasName("Tag"));
    EXPECT_TRUE(hasName("Directional Light"));
    EXPECT_FALSE(hasName("Box Collider"));
    EXPECT_FALSE(hasName("Sphere Collider"));
}

TEST(DetailsPanelMultiEditTests, TransformMultiEdit_RelativeDelta_MixedIndicator_And_UndoRedo) {
    ServiceRegistry registry;
    auto cmdHistory = registry.CreateService<CommandHistory>();
    auto scene = std::make_shared<Scene>();
    Entity e1 = scene->CreateEntity("ActorA");
    Entity e2 = scene->CreateEntity("ActorB");

    e1.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 10.0f, 0.0f);
    e2.GetComponent<TransformComponent>().Translation = glm::vec3(10.0f, 20.0f, 0.0f);

    auto container = SNew(SVerticalBox).widget;
    TransformCustomization cust;
    cust.CustomizeDetailsMulti({ e1.GetHandle(), e2.GetHandle() }, scene, nullptr, container);
    ForceConstructTree(container);

    EXPECT_TRUE(ContainsText(container, "Transform (2 selected)"));
    EXPECT_TRUE(ContainsText(container, "Location *"));

    std::vector<Ref<SVectorInput>> vecInputs;
    CollectWidgets(container, vecInputs);
    ASSERT_GE(vecInputs.size(), 3u);

    auto locInput = vecInputs[0];
    std::vector<Ref<SNumberField>> axes;
    CollectWidgets(locInput, axes);
    ASSERT_EQ(axes.size(), 3u);
    EXPECT_NEAR(axes[0]->getValue(), 5.0f, 1e-3f); // Average X of 0 and 10

    // Preview drag frames should move both relatively without flooding CommandHistory
    axes[0]->previewValue(6.0f);
    axes[0]->previewValue(7.0f);
    EXPECT_EQ(CommandHistory::GetUndoCount(), 0u);
    EXPECT_NEAR(e1.GetComponent<TransformComponent>().Translation.x, 2.0f, 1e-3f);
    EXPECT_NEAR(e2.GetComponent<TransformComponent>().Translation.x, 12.0f, 1e-3f);
    // Non-edited Y axis must keep per-entity spacing untouched
    EXPECT_NEAR(e1.GetComponent<TransformComponent>().Translation.y, 10.0f, 1e-3f);
    EXPECT_NEAR(e2.GetComponent<TransformComponent>().Translation.y, 20.0f, 1e-3f);

    // Commit pushes exactly 1 CompositeCommand onto Undo stack
    axes[0]->commitValue(7.0f);
    EXPECT_EQ(CommandHistory::GetUndoCount(), 1u);

    // Undo restores both entities cleanly
    CommandHistory::Undo();
    EXPECT_NEAR(e1.GetComponent<TransformComponent>().Translation.x, 0.0f, 1e-3f);
    EXPECT_NEAR(e2.GetComponent<TransformComponent>().Translation.x, 10.0f, 1e-3f);

    // Redo re-applies to both
    CommandHistory::Redo();
    EXPECT_NEAR(e1.GetComponent<TransformComponent>().Translation.x, 2.0f, 1e-3f);
    EXPECT_NEAR(e2.GetComponent<TransformComponent>().Translation.x, 12.0f, 1e-3f);

    // Reset button sets both to 0 and records Undo command
    std::vector<Ref<SButton>> buttons;
    CollectWidgets(container, buttons);
    Ref<SButton> resetLocBtn;
    for (const auto& btn : buttons) {
        if (btn->getTooltip() == "Reset Location to (0, 0, 0)") {
            resetLocBtn = btn;
            break;
        }
    }
    ASSERT_NE(resetLocBtn, nullptr);
    resetLocBtn->click(); // Reset Location
    EXPECT_EQ(CommandHistory::GetUndoCount(), 2u);
    EXPECT_NEAR(e1.GetComponent<TransformComponent>().Translation.x, 0.0f, 1e-3f);
    EXPECT_NEAR(e2.GetComponent<TransformComponent>().Translation.x, 0.0f, 1e-3f);
    EXPECT_NEAR(e2.GetComponent<TransformComponent>().Translation.y, 0.0f, 1e-3f);

    CommandHistory::Undo();
    EXPECT_NEAR(e1.GetComponent<TransformComponent>().Translation.x, 2.0f, 1e-3f);
    EXPECT_NEAR(e2.GetComponent<TransformComponent>().Translation.x, 12.0f, 1e-3f);
    EXPECT_NEAR(e2.GetComponent<TransformComponent>().Translation.y, 20.0f, 1e-3f);
}

TEST(DetailsPanelMultiEditTests, GenericReflectionMultiEdit_PointLight_LiveDragCommitAndUndo) {
    ServiceRegistry registry;
    auto cmdHistory = registry.CreateService<CommandHistory>();
    auto scene = std::make_shared<Scene>();
    Entity e1 = scene->CreateEntity("Light1");
    Entity e2 = scene->CreateEntity("Light2");
    Entity e3 = scene->CreateEntity("Light3");

    e1.AddComponent<PointLightComponent>().Intensity = 12.5f;
    e2.AddComponent<PointLightComponent>().Intensity = 25.0f;
    e3.AddComponent<PointLightComponent>().Intensity = 37.5f;

    auto container = SNew(SVerticalBox).widget;
    PointLightCustomization cust;
    cust.CustomizeDetailsMulti({ e1.GetHandle(), e2.GetHandle(), e3.GetHandle() }, scene, nullptr, container);
    ForceConstructTree(container);

    EXPECT_TRUE(ContainsText(container, "PointLightComponent (3 selected)"));
    EXPECT_TRUE(ContainsText(container, "Intensity *"));

    std::vector<Ref<SNumberField>> numFields;
    CollectWidgets(container, numFields);
    ASSERT_GE(numFields.size(), 1u);

    // Find Intensity field (matches baseline entity 1's 12.5f)
    Ref<SNumberField> intensityField;
    for (const auto& nf : numFields) {
        if (std::abs(nf->getValue() - 12.5f) < 1e-3f) {
            intensityField = nf;
            break;
        }
    }
    ASSERT_NE(intensityField, nullptr);

    // Live slider drag frames should update all 3 lights WITHOUT pushing Undo commands
    intensityField->previewValue(4.5f);
    intensityField->previewValue(6.0f);
    intensityField->previewValue(8.0f);
    EXPECT_EQ(CommandHistory::GetUndoCount(), 0u);
    EXPECT_FLOAT_EQ(e1.GetComponent<PointLightComponent>().Intensity, 8.0f);
    EXPECT_FLOAT_EQ(e2.GetComponent<PointLightComponent>().Intensity, 8.0f);
    EXPECT_FLOAT_EQ(e3.GetComponent<PointLightComponent>().Intensity, 8.0f);

    // Drag release / commit pushes exactly 1 undoable CompositeCommand
    intensityField->commitValue(8.0f);
    EXPECT_EQ(CommandHistory::GetUndoCount(), 1u);

    CommandHistory::Undo();
    EXPECT_FLOAT_EQ(e1.GetComponent<PointLightComponent>().Intensity, 12.5f);
    EXPECT_FLOAT_EQ(e2.GetComponent<PointLightComponent>().Intensity, 25.0f);
    EXPECT_FLOAT_EQ(e3.GetComponent<PointLightComponent>().Intensity, 37.5f);

    CommandHistory::Redo();
    EXPECT_FLOAT_EQ(e1.GetComponent<PointLightComponent>().Intensity, 8.0f);
    EXPECT_FLOAT_EQ(e2.GetComponent<PointLightComponent>().Intensity, 8.0f);
    EXPECT_FLOAT_EQ(e3.GetComponent<PointLightComponent>().Intensity, 8.0f);
}

TEST(DetailsPanelMultiEditTests, BlueprintMultiEdit_SharedAssetPropertyOverrides_And_UndoRedo) {
    ServiceRegistry registry;
    auto cmdHistory = registry.CreateService<CommandHistory>();

    auto bpAsset = CreateRef<BlueprintAsset>();
    bpAsset->Handle = UUID();
    BlueprintVariable speedVar;
    speedVar.Id = UUID();
    speedVar.Name = "Speed";
    speedVar.Type = BlueprintVariableType::Float;
    speedVar.DefaultValue = "10.0";
    speedVar.IsInstanceEditable = true;
    bpAsset->Variables.push_back(speedVar);

    AssetHandle bpHandle = bpAsset->Handle;
    ASSERT_NE(static_cast<uint64_t>(bpHandle), 0u);
    AssetManager::AddAssetToCache(bpHandle, bpAsset);

    auto scene = std::make_shared<Scene>();
    Entity e1 = scene->CreateEntity("Enemy1");
    Entity e2 = scene->CreateEntity("Enemy2");

    auto& bc1 = e1.AddComponent<BlueprintComponent>();
    bc1.BlueprintAsset = bpHandle;
    bc1.PropertyOverrides["Speed"] = 12.0f;

    auto& bc2 = e2.AddComponent<BlueprintComponent>();
    bc2.BlueprintAsset = bpHandle;
    bc2.PropertyOverrides["Speed"] = 20.0f;

    auto container = SNew(SVerticalBox).widget;
    BlueprintCustomization cust;
    cust.CustomizeDetailsMulti({ e1.GetHandle(), e2.GetHandle() }, scene, nullptr, container);

    EXPECT_TRUE(ContainsText(container, "Blueprint (2 selected)"));
    EXPECT_TRUE(ContainsText(container, "Speed *"));

    std::vector<Ref<SNumberField>> fields;
    CollectWidgets(container, fields);
    ASSERT_EQ(fields.size(), 1u);

    fields[0]->previewValue(35.0f);
    EXPECT_EQ(CommandHistory::GetUndoCount(), 0u);
    EXPECT_FLOAT_EQ(std::get<float>(e1.GetComponent<BlueprintComponent>().PropertyOverrides["Speed"]), 35.0f);
    EXPECT_FLOAT_EQ(std::get<float>(e2.GetComponent<BlueprintComponent>().PropertyOverrides["Speed"]), 35.0f);

    fields[0]->commitValue(35.0f);
    EXPECT_EQ(CommandHistory::GetUndoCount(), 1u);

    CommandHistory::Undo();
    EXPECT_FLOAT_EQ(std::get<float>(e1.GetComponent<BlueprintComponent>().PropertyOverrides["Speed"]), 12.0f);
    EXPECT_FLOAT_EQ(std::get<float>(e2.GetComponent<BlueprintComponent>().PropertyOverrides["Speed"]), 20.0f);

    CommandHistory::Redo();
    EXPECT_FLOAT_EQ(std::get<float>(e1.GetComponent<BlueprintComponent>().PropertyOverrides["Speed"]), 35.0f);
    EXPECT_FLOAT_EQ(std::get<float>(e2.GetComponent<BlueprintComponent>().PropertyOverrides["Speed"]), 35.0f);
}
