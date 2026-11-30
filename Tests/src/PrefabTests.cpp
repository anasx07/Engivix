#include <gtest/gtest.h>
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Core/Archive.h"
#include <filesystem>
#include <fstream>

namespace Engivix {

    class PrefabSystemTest : public ::testing::Test {
    protected:
        void SetUp() override {
            m_Scene = std::make_shared<Scene>();
            m_TestPrefabPath = "test_physics_crate.exprefab";
            m_TestLevelPath = "test_prefab_level.exlvl";
            m_TestHierarchyPrefabPath = "test_hierarchy_crate.exprefab";
        }

        void TearDown() override {
            m_Scene.reset();
            std::error_code ec;
            std::filesystem::remove(m_TestPrefabPath, ec);
            std::filesystem::remove(m_TestLevelPath, ec);
            std::filesystem::remove(m_TestHierarchyPrefabPath, ec);
        }

        std::shared_ptr<Scene> m_Scene;
        std::string m_TestPrefabPath;
        std::string m_TestLevelPath;
        std::string m_TestHierarchyPrefabPath;
    };

    TEST_F(PrefabSystemTest, CreatePrefabFromEntity) {
        Entity crate = m_Scene->CreateEntity("BP_PhysicsCrate");
        auto& tc = crate.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(1.0f, 2.0f, 3.0f);

        auto& rb = crate.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 15.0f;
        rb.LinearDamping = 0.05f;

        auto& bc = crate.AddComponent<BoxColliderComponent>();
        bc.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        bool success = PrefabManager::CreatePrefabFromEntity(crate, m_TestPrefabPath);
        EXPECT_TRUE(success);
        EXPECT_TRUE(std::filesystem::exists(m_TestPrefabPath));

        // The entity should now have PrefabComponent attached
        EXPECT_TRUE(crate.HasComponent<PrefabComponent>());
        auto& pc = crate.GetComponent<PrefabComponent>();
        EXPECT_EQ(pc.PrefabPath, m_TestPrefabPath);
        EXPECT_EQ(pc.PrefabName, "BP_PhysicsCrate");
        EXPECT_TRUE(pc.IsSynchronized);
    }

    TEST_F(PrefabSystemTest, InstantiatePrefabMultipleInstancesDifferentPositions) {
        // First create the prefab template
        Entity crate = m_Scene->CreateEntity("BP_PhysicsCrate");
        auto& rb = crate.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 15.0f;

        auto& bc = crate.AddComponent<BoxColliderComponent>();
        bc.Size = glm::vec3(1.0f, 1.0f, 1.0f);
        PrefabManager::CreatePrefabFromEntity(crate, m_TestPrefabPath);

        // Instantiate two separate instances at different positions
        Entity instance1 = PrefabManager::InstantiatePrefab(
            m_Scene.get(),
            m_TestPrefabPath,
            glm::vec3(0.0f, 0.0f, 0.0f)
        );

        Entity instance2 = PrefabManager::InstantiatePrefab(
            m_Scene.get(),
            m_TestPrefabPath,
            glm::vec3(10.0f, 5.0f, 2.0f)
        );

        EXPECT_TRUE(instance1);
        EXPECT_TRUE(instance2);
        EXPECT_NE(instance1.GetUUID(), instance2.GetUUID());

        // Check positions
        EXPECT_EQ(instance1.GetComponent<TransformComponent>().Translation, glm::vec3(0.0f, 0.0f, 0.0f));
        EXPECT_EQ(instance2.GetComponent<TransformComponent>().Translation, glm::vec3(10.0f, 5.0f, 2.0f));

        // Check components inherited from prefab
        EXPECT_TRUE(instance1.HasComponent<RigidbodyComponent>());
        EXPECT_TRUE(instance2.HasComponent<RigidbodyComponent>());
        EXPECT_FLOAT_EQ(instance1.GetComponent<RigidbodyComponent>().Mass, 15.0f);
        EXPECT_FLOAT_EQ(instance2.GetComponent<RigidbodyComponent>().Mass, 15.0f);
        EXPECT_TRUE(instance1.HasComponent<BoxColliderComponent>());
        EXPECT_TRUE(instance2.HasComponent<BoxColliderComponent>());
    }

    TEST_F(PrefabSystemTest, PropagatePrefabChangesModifiesAllInstancesWhilePreservingTransforms) {
        // Create initial prefab with mass = 15.0kg
        Entity crate = m_Scene->CreateEntity("BP_PhysicsCrate");
        auto& rb = crate.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 15.0f;
        PrefabManager::CreatePrefabFromEntity(crate, m_TestPrefabPath);

        // Instantiate 2 instances
        Entity c1 = PrefabManager::InstantiatePrefab(m_Scene.get(), m_TestPrefabPath, glm::vec3(1.0f, 0.0f, 0.0f));
        Entity c2 = PrefabManager::InstantiatePrefab(m_Scene.get(), m_TestPrefabPath, glm::vec3(10.0f, 0.0f, 0.0f));

        // Modify the original entity mass to 10.0kg and save back to prefab
        crate.GetComponent<RigidbodyComponent>().Mass = 10.0f;
        crate.GetComponent<RigidbodyComponent>().LinearDamping = 0.35f;
        PrefabSerializer::Serialize(crate, m_TestPrefabPath);

        // Propagate changes to all instances in scene
        uint32_t updated = PrefabManager::PropagatePrefabChanges(m_Scene.get(), m_TestPrefabPath);
        EXPECT_GE(updated, 2u);

        // Verify both instances received the updated mass = 10.0kg
        EXPECT_FLOAT_EQ(c1.GetComponent<RigidbodyComponent>().Mass, 10.0f);
        EXPECT_FLOAT_EQ(c2.GetComponent<RigidbodyComponent>().Mass, 10.0f);
        EXPECT_FLOAT_EQ(c1.GetComponent<RigidbodyComponent>().LinearDamping, 0.35f);
        EXPECT_FLOAT_EQ(c2.GetComponent<RigidbodyComponent>().LinearDamping, 0.35f);

        // Verify local transforms were preserved!
        EXPECT_EQ(c1.GetComponent<TransformComponent>().Translation, glm::vec3(1.0f, 0.0f, 0.0f));
        EXPECT_EQ(c2.GetComponent<TransformComponent>().Translation, glm::vec3(10.0f, 0.0f, 0.0f));
    }

    TEST_F(PrefabSystemTest, ApplyInstanceToPrefabAndRevert) {
        // Create initial prefab with mass = 15.0kg
        Entity crate = m_Scene->CreateEntity("BP_PhysicsCrate");
        auto& rb = crate.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 15.0f;
        PrefabManager::CreatePrefabFromEntity(crate, m_TestPrefabPath);

        Entity c1 = PrefabManager::InstantiatePrefab(m_Scene.get(), m_TestPrefabPath, glm::vec3(2.0f, 0.0f, 0.0f));
        Entity c2 = PrefabManager::InstantiatePrefab(m_Scene.get(), m_TestPrefabPath, glm::vec3(8.0f, 0.0f, 0.0f));

        // 1. Apply Instance to Prefab: Modify c1 and apply back to the prefab asset
        c1.GetComponent<RigidbodyComponent>().Mass = 25.0f;
        bool applied = PrefabManager::ApplyInstanceToPrefab(c1);
        EXPECT_TRUE(applied);

        // Verify c2 automatically received 25.0f because changes were propagated!
        EXPECT_FLOAT_EQ(c2.GetComponent<RigidbodyComponent>().Mass, 25.0f);

        // 2. Revert to Prefab: Manually alter c2 to 999.0f, then revert
        c2.GetComponent<RigidbodyComponent>().Mass = 999.0f;
        EXPECT_FLOAT_EQ(c2.GetComponent<RigidbodyComponent>().Mass, 999.0f);

        bool reverted = PrefabManager::RevertToPrefab(c2);
        EXPECT_TRUE(reverted);
        EXPECT_FLOAT_EQ(c2.GetComponent<RigidbodyComponent>().Mass, 25.0f);
    }

    TEST_F(PrefabSystemTest, PrefabHierarchyChildrenOmittedFromSceneSerialization) {
        // Create a root crate with a child visual mesh / light
        Entity rootCrate = m_Scene->CreateEntity("BP_CompositeCrate");
        auto& rb = rootCrate.AddComponent<RigidbodyComponent>();
        rb.Mass = 12.0f;

        Entity childLight = m_Scene->CreateEntity("CratePointLight");
        auto& lightComp = childLight.AddComponent<PointLightComponent>();
        lightComp.Intensity = 5.0f;
        m_Scene->ParentEntity(childLight, rootCrate);

        // Create prefab from this hierarchy
        bool success = PrefabManager::CreatePrefabFromEntity(rootCrate, m_TestHierarchyPrefabPath);
        EXPECT_TRUE(success);

        // Clean current scene and instantiate into a clean scene
        auto cleanScene = std::make_shared<Scene>();
        Entity spawnedRoot = PrefabManager::InstantiatePrefab(
            cleanScene.get(),
            m_TestHierarchyPrefabPath,
            glm::vec3(5.0f, 1.0f, 2.0f)
        );

        EXPECT_TRUE(spawnedRoot);
        EXPECT_TRUE(spawnedRoot.HasComponent<PrefabComponent>());
        auto& pc = spawnedRoot.GetComponent<PrefabComponent>();
        EXPECT_EQ(pc.InstanceChildren.size(), 1u);

        entt::entity childHandle = pc.InstanceChildren[0];
        EXPECT_TRUE(cleanScene->GetRegistry().valid(childHandle));
        Entity childEntity{ childHandle, cleanScene.get() };
        EXPECT_TRUE(childEntity.HasComponent<PrefabChildComponent>());
        EXPECT_EQ(childEntity.GetComponent<PrefabChildComponent>().PrefabRoot, spawnedRoot.GetHandle());

        // Serialize the scene to .exlvl
        SceneSerializer serializer(cleanScene);
        serializer.Serialize(m_TestLevelPath);

        // Inspect serialized scene JSON: the child entity MUST NOT be written to the scene!
        auto ar = Archive::OpenRead(m_TestLevelPath);
        ASSERT_TRUE(ar && ar->IsValid());
        const auto& lvlJson = ar->Raw();
        ASSERT_TRUE(lvlJson.contains("entities"));

        bool foundChildInLevel = false;
        size_t entityCount = lvlJson["entities"].size();
        for (const auto& entJson : lvlJson["entities"]) {
            if (entJson.contains("TagComponent") && entJson["TagComponent"].contains("Tag")) {
                if (entJson["TagComponent"]["Tag"] == "CratePointLight") {
                    foundChildInLevel = true;
                }
            }
        }
        // PrefabChildComponent entities are filtered out!
        EXPECT_FALSE(foundChildInLevel);
        EXPECT_EQ(entityCount, 1u); // Only root spawnedRoot is serialized

        // Rebuild/sync scene: child is reconstructed dynamically
        spawnedRoot.GetComponent<PrefabComponent>().IsSynchronized = false;
        cleanScene->RebuildPrefabInstances();
        EXPECT_EQ(spawnedRoot.GetComponent<PrefabComponent>().InstanceChildren.size(), 1u);
    }

}
