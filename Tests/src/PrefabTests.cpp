#include <gtest/gtest.h>
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Core/Archive.h"
#include "Engivix/Core/DerivedDataCache.h"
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

    TEST_F(PrefabSystemTest, PrefabVariant_InheritsBaseAndMergesSparseOverrides) {
        const std::string variantPath = "test_heavy_crate_variant.exprefab";

        // 1. Create base prefab with Mass=15.0, LinearDamping=0.05
        Entity baseCrate = m_Scene->CreateEntity("BP_BaseCrate");
        auto& rb = baseCrate.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 15.0f;
        rb.LinearDamping = 0.05f;
        ASSERT_TRUE(PrefabManager::CreatePrefabFromEntity(baseCrate, m_TestPrefabPath));

        // 2. Create Variant overriding ONLY Mass=45.0
        nlohmann::json variantOverrides;
        variantOverrides["RigidbodyComponent"]["Mass"] = 45.0f;
        ASSERT_TRUE(PrefabManager::CreatePrefabVariant(m_TestPrefabPath, variantPath, variantOverrides));

        Entity variantInst = PrefabManager::InstantiatePrefab(m_Scene.get(), variantPath, glm::vec3(4.0f, 0.0f, 0.0f));
        ASSERT_TRUE(variantInst);
        ASSERT_TRUE(variantInst.HasComponent<RigidbodyComponent>());
        EXPECT_FLOAT_EQ(variantInst.GetComponent<RigidbodyComponent>().Mass, 45.0f);
        EXPECT_FLOAT_EQ(variantInst.GetComponent<RigidbodyComponent>().LinearDamping, 0.05f);

        // 3. Update base prefab LinearDamping=0.40 -> propagates into Variant while keeping Variant Mass=45.0!
        baseCrate.GetComponent<RigidbodyComponent>().LinearDamping = 0.40f;
        PrefabSerializer::Serialize(baseCrate, m_TestPrefabPath);
        EXPECT_GE(PrefabManager::PropagatePrefabChanges(m_Scene.get(), m_TestPrefabPath), 1u);

        EXPECT_FLOAT_EQ(variantInst.GetComponent<RigidbodyComponent>().Mass, 45.0f);
        EXPECT_FLOAT_EQ(variantInst.GetComponent<RigidbodyComponent>().LinearDamping, 0.40f);

        std::error_code ec;
        std::filesystem::remove(variantPath, ec);
    }

    TEST_F(PrefabSystemTest, PrefabInstance_PropertyOverridesSurviveBaseSyncAndRevert) {
        Entity baseCrate = m_Scene->CreateEntity("BP_OverrideCrate");
        auto& rb = baseCrate.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 10.0f;
        rb.LinearDamping = 0.10f;
        ASSERT_TRUE(PrefabManager::CreatePrefabFromEntity(baseCrate, m_TestPrefabPath));

        Entity inst = PrefabManager::InstantiatePrefab(m_Scene.get(), m_TestPrefabPath, glm::vec3(2.0f, 1.0f, 0.0f));
        ASSERT_TRUE(inst);
        ASSERT_TRUE(PrefabManager::SetPropertyOverride(inst, "RigidbodyComponent", "Mass", 99.0f));

        // Modify base prefab -> instance keeps Mass=99.0 override, picks up LinearDamping=0.55
        baseCrate.GetComponent<RigidbodyComponent>().LinearDamping = 0.55f;
        PrefabSerializer::Serialize(baseCrate, m_TestPrefabPath);
        ASSERT_TRUE(PrefabManager::SyncPrefabInstance(inst));

        EXPECT_FLOAT_EQ(inst.GetComponent<RigidbodyComponent>().Mass, 99.0f);
        EXPECT_FLOAT_EQ(inst.GetComponent<RigidbodyComponent>().LinearDamping, 0.55f);

        // Revert clears overrides and restores base Mass=10.0
        ASSERT_TRUE(PrefabManager::RevertToPrefab(inst));
        EXPECT_FLOAT_EQ(inst.GetComponent<RigidbodyComponent>().Mass, 10.0f);
        EXPECT_FLOAT_EQ(inst.GetComponent<RigidbodyComponent>().LinearDamping, 0.55f);
    }

    TEST(DerivedDataCacheTests, ContentAddressedStoreLoadAndInvalidate) {
        const std::string testDir = "test_engivix_ddc_temp";
        DerivedDataCache::SetCacheDirectory(testDir);
        DerivedDataCache::ResetStats();
        DerivedDataCache::ClearBucket("shaders");

        const std::string payloadA = "cooked_shader_blob_v1";
        const uint64_t hashA = DerivedDataCache::ComputeStringHash(payloadA);
        EXPECT_NE(hashA, 0u);
        EXPECT_FALSE(DerivedDataCache::Contains("shaders", hashA));

        std::vector<uint8_t> loaded;
        EXPECT_FALSE(DerivedDataCache::TryLoad("shaders", hashA, loaded));
        EXPECT_EQ(DerivedDataCache::GetStats().Misses, 1u);

        EXPECT_TRUE(DerivedDataCache::Store("shaders", hashA, payloadA.data(), payloadA.size()));
        EXPECT_TRUE(DerivedDataCache::Contains("shaders", hashA));
        EXPECT_TRUE(DerivedDataCache::TryLoad("shaders", hashA, loaded));
        EXPECT_EQ(DerivedDataCache::GetStats().Hits, 1u);
        EXPECT_EQ(std::string(loaded.begin(), loaded.end()), payloadA);

        // Different content -> different hash -> cache miss
        const uint64_t hashB = DerivedDataCache::ComputeStringHash("cooked_shader_blob_v2");
        EXPECT_NE(hashA, hashB);
        EXPECT_FALSE(DerivedDataCache::Contains("shaders", hashB));

        DerivedDataCache::ClearBucket("shaders");
        std::error_code ec;
        std::filesystem::remove_all(testDir, ec);
    }

}
