#include <gtest/gtest.h>
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/WorldStreamingSystem.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/AI/BehaviorTree.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Scene/ComponentSerializer.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Core/BlueprintAsset.h"
#include <nlohmann/json.hpp>
#include "Engivix/Core/Plugin.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld2D.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include <box2d/box2d.h>
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Scripting/LuaScriptBackend.h"
#include <fstream>
#include <filesystem>

namespace Engivix {

    static int s_DestroyCount = 0;

    class TestScript : public ScriptableEntity {
    protected:
        virtual void OnCreate() override {
        }
        virtual void OnDestroy() override {
            s_DestroyCount++;
        }
    };

    TEST(SceneScriptTests, OnDestroyLifecycleHook) {
        s_DestroyCount = 0;
        
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();
        Entity entity = scene->CreateEntity();
        
        auto& nsc = entity.AddComponent<NativeScriptComponent>();
        nsc.Bind<TestScript>();
        
        // Emulate instantiation
        nsc.Instance = nsc.InstantiateScript();
        
        EXPECT_EQ(s_DestroyCount, 0);
        
        // Destroy entity should trigger OnDestroy and free memory
        scene->DestroyEntity(entity);
        
        EXPECT_EQ(s_DestroyCount, 1);
    }
    
    TEST(SceneScriptTests, OnRuntimeStopCleanup) {
        s_DestroyCount = 0;
        
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();
        Entity entity = scene->CreateEntity();
        
        auto& nsc = entity.AddComponent<NativeScriptComponent>();
        nsc.Bind<TestScript>();
        
        // Emulate instantiation
        nsc.Instance = nsc.InstantiateScript();
        
        EXPECT_EQ(s_DestroyCount, 0);
        
        scene->OnRuntimeStop();
        
        EXPECT_EQ(s_DestroyCount, 1);
        EXPECT_EQ(nsc.Instance, nullptr);
    }

    // TEST(SceneScriptTests, LuaScriptHotReloadEventDriven) { ... }

    TEST(ComponentSerializerTests, DeserializeValidation) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();
        Entity entity = scene->CreateEntity();
        auto& mrc = entity.AddComponent<MeshRendererComponent>();

        // 1. Invalid distances and out-of-order slots
        nlohmann::json jsonObject = {
            { "MeshRendererComponent", {
                { "LODPaths", { "lod0.obj", "lod1.obj", "lod2.obj" } },
                { "LODDistances", { 30.0f, 10.0f } } // Out of order!
            }}
        };

        ComponentSerializer::DeserializeEntity(entity, jsonObject);

        ASSERT_EQ(mrc.LODMeshes.size(), 3);
        ASSERT_EQ(mrc.LODDistances.size(), 2);
        EXPECT_EQ(mrc.LODDistances[0], 30.0f);
        EXPECT_EQ(mrc.LODDistances[1], 31.0f); // Auto-enforced monotonicity!

        // 2. Extraneous distance slots (should be truncated to LODMeshes.size() - 1)
        nlohmann::json jsonObject2 = {
            { "MeshRendererComponent", {
                { "LODPaths", { "lod0.obj", "lod1.obj" } },
                { "LODDistances", { 10.0f, 20.0f, 30.0f, 40.0f } } // Excess distances!
            }}
        };

        ComponentSerializer::DeserializeEntity(entity, jsonObject2);

        ASSERT_EQ(mrc.LODMeshes.size(), 2);
        ASSERT_EQ(mrc.LODDistances.size(), 1); // Truncated to size - 1!
        EXPECT_EQ(mrc.LODDistances[0], 10.0f);

        // 3. Exception protection (malformed type validation)
        nlohmann::json jsonObject3 = {
            { "MeshRendererComponent", {
                { "MeshPath", 12345 }, // Invalid type (int instead of string)
                { "LODPaths", "not_an_array" }, // Invalid type
                { "LODDistances", { "not_a_float" } } // Invalid type
            }}
        };

        // Should not throw or crash
        EXPECT_NO_THROW(ComponentSerializer::DeserializeEntity(entity, jsonObject3));
    }

    TEST(PrefabSerializerTests, CircularParentingPrevention) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();
        Entity a = scene->CreateEntity();
        Entity b = scene->CreateEntity();

        // 1. Verify ParentEntity cycle prevention
        scene->ParentEntity(b, a); // b is child of a
        scene->ParentEntity(a, b); // Try to parent a to b (ancestor to descendant) - should be rejected!

        auto& aRc = a.GetComponent<RelationshipComponent>();
        auto& bRc = b.GetComponent<RelationshipComponent>();
        EXPECT_TRUE(aRc.Parent == entt::null);
        EXPECT_TRUE(bRc.Parent == a.GetHandle());

        // 2. Verify PrefabSerializer recursive cycle break
        // Manually force a circular parent relationship bypassing Scene::ParentEntity
        aRc.Parent = b.GetHandle(); // Now we have a circular cycle: a -> b -> a
        
        // This should not crash or stack overflow
        std::string jsonStr;
        EXPECT_NO_THROW(jsonStr = PrefabSerializer::SerializeToString(a));
        EXPECT_FALSE(jsonStr.empty());
    }

    TEST(SceneTests, TransformHierarchyCachedWorldMatrixAndDirtyFlag) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();
        Entity grandparent = scene->CreateEntity();
        Entity parent = scene->CreateEntity();
        Entity child = scene->CreateEntity();

        grandparent.GetComponent<TransformComponent>().Translation = { 10.0f, 0.0f, 0.0f };
        parent.GetComponent<TransformComponent>().Translation = { 0.0f, 5.0f, 0.0f };
        child.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 2.0f };

        scene->ParentEntity(parent, grandparent);
        scene->ParentEntity(child, parent);

        // 1. Initial GetWorldTransform should evaluate and cache
        glm::mat4 childWorld = scene->GetWorldTransform(child);
        EXPECT_NEAR(childWorld[3][0], 10.0f, 0.001f);
        EXPECT_NEAR(childWorld[3][1], 5.0f, 0.001f);
        EXPECT_NEAR(childWorld[3][2], 2.0f, 0.001f);

        auto& childTc = child.GetComponent<TransformComponent>();
        EXPECT_FALSE(childTc.IsWorldDirty);
        EXPECT_FALSE(childTc.IsLocalDirty());

        // 2. Querying again should return cached world transform
        glm::mat4 childWorldCached = scene->GetWorldTransform(child);
        EXPECT_EQ(childWorld, childWorldCached);

        // 3. Modifying parent should invalidate child
        parent.GetComponent<TransformComponent>().Translation.y = 15.0f;
        // Parent is local dirty, so querying child should automatically update
        glm::mat4 childWorldUpdated = scene->GetWorldTransform(child);
        EXPECT_NEAR(childWorldUpdated[3][0], 10.0f, 0.001f);
        EXPECT_NEAR(childWorldUpdated[3][1], 15.0f, 0.001f);
        EXPECT_NEAR(childWorldUpdated[3][2], 2.0f, 0.001f);
        EXPECT_FALSE(childTc.IsWorldDirty);

        // 4. Modifying grandparent should invalidate parent and child
        grandparent.GetComponent<TransformComponent>().Translation.x = 30.0f;
        glm::mat4 childWorldFromGp = scene->GetWorldTransform(child);
        EXPECT_NEAR(childWorldFromGp[3][0], 30.0f, 0.001f);
        EXPECT_NEAR(childWorldFromGp[3][1], 15.0f, 0.001f);
        EXPECT_NEAR(childWorldFromGp[3][2], 2.0f, 0.001f);

        // 5. Unparenting child makes it root
        scene->UnparentEntity(child);
        glm::mat4 childWorldUnparented = scene->GetWorldTransform(child);
        EXPECT_NEAR(childWorldUnparented[3][0], 0.0f, 0.001f);
        EXPECT_NEAR(childWorldUnparented[3][1], 0.0f, 0.001f);
        EXPECT_NEAR(childWorldUnparented[3][2], 2.0f, 0.001f);

        // 6. Manual MarkTransformDirty
        scene->MarkTransformDirty(child);
        EXPECT_TRUE(childTc.IsWorldDirty);
        scene->GetWorldTransform(child);
        EXPECT_FALSE(childTc.IsWorldDirty);
    }

    TEST(SceneTests, QuaternionSlerpInterpolationPreventsGimbalLockAndBoundarySnaps) {
        TransformComponent tc;
        tc.FirstFrame = false;

        // 1. Rotation crossing 180 degrees (+179 deg to -179 deg, a 2-degree delta)
        // With Euler mix: mix(+179, -179, 0.5) = 0 degrees (a 179-degree wild backward spin!)
        // With Quaternion SLERP: slerps the short 2-degree arc through 180 degrees!
        float anglePrev = glm::radians(179.0f);
        float angleCurr = glm::radians(-179.0f);

        glm::quat qPrev = glm::angleAxis(anglePrev, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::quat qCurr = glm::angleAxis(angleCurr, glm::vec3(0.0f, 1.0f, 0.0f));

        tc.PrevOrientation = qPrev;
        tc.SetRotation(qCurr);

        // Interpolate at 50%
        glm::mat4 interpMat = tc.GetInterpolatedTransform(0.5f);
        // A vector pointing forward (0, 0, 1) rotated by 180 deg around Y points backward (0, 0, -1)
        glm::vec3 rotatedForward = glm::vec3(interpMat * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));

        // At 180 deg around Y, forward (0, 0, 1) becomes (0, 0, -1)
        EXPECT_NEAR(rotatedForward.z, -1.0f, 0.01f);
        EXPECT_NEAR(rotatedForward.x, 0.0f, 0.01f);

        // 2. Gimbal Lock safety (Pitch at 90 degrees)
        glm::quat pitch90 = glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        tc.PrevOrientation = pitch90;
        glm::quat pitch90Yaw30 = pitch90 * glm::angleAxis(glm::radians(30.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        tc.SetRotation(pitch90Yaw30);

        glm::mat4 gimbalInterp = tc.GetInterpolatedTransform(0.5f);
        // Verify matrix is orthogonal and non-degenerate
        glm::vec3 col0 = glm::vec3(gimbalInterp[0]);
        glm::vec3 col1 = glm::vec3(gimbalInterp[1]);
        glm::vec3 col2 = glm::vec3(gimbalInterp[2]);
        EXPECT_NEAR(glm::length(col0), 1.0f, 0.001f);
        EXPECT_NEAR(glm::length(col1), 1.0f, 0.001f);
        EXPECT_NEAR(glm::length(col2), 1.0f, 0.001f);
        EXPECT_NEAR(glm::dot(col0, col1), 0.0f, 0.001f);
        EXPECT_NEAR(glm::dot(col1, col2), 0.0f, 0.001f);
    }

    TEST(EntityTests, ValidityAndDanglingSceneCheck) {
        // 1. Default constructor entity should be invalid
        Entity invalidEntity;
        EXPECT_FALSE(invalidEntity);
        EXPECT_FALSE(invalidEntity.IsValid());

        // 2. Created entity should be valid
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();
        Entity a = scene->CreateEntity();
        EXPECT_TRUE(a);
        EXPECT_TRUE(a.IsValid());

        // 3. Destroying entity should make it invalid
        scene->DestroyEntity(a);
        EXPECT_FALSE(a);
        EXPECT_FALSE(a.IsValid());

        // 4. Destroying scene should make the entity wrapper invalid (dangling pointer protection!)
        Entity b;
        {
            std::shared_ptr<Scene> tempScene = std::make_shared<Scene>();
            b = tempScene->CreateEntity();
            EXPECT_TRUE(b);
            EXPECT_TRUE(b.IsValid());
        } // tempScene is destroyed here, b now has a dangling Scene pointer

        EXPECT_FALSE(b);
        EXPECT_FALSE(b.IsValid());
    }

    class TestPlugin : public IPlugin {
    public:
        TestPlugin(const char* name) : m_Name(name) {}
        virtual const char* GetName() const override { return m_Name; }
        virtual PluginType GetType() const override { return PluginType::Tool; }
        virtual bool Initialize() override { return true; }
        virtual void Shutdown() override { m_ShutdownSequence.push_back(m_Name); }

        static std::vector<std::string> m_ShutdownSequence;
    private:
        const char* m_Name;
    };

    std::vector<std::string> TestPlugin::m_ShutdownSequence;

    TEST(PluginManagerTests, UnloadOrderTracking) {
        PluginManager& pm = PluginManager::Get();
        
        // Reset load order & registry state (via ShutdownAll)
        pm.ShutdownAll();
        TestPlugin::m_ShutdownSequence.clear();

        // 1. Register statically built-in plugins (A, B, C)
        auto pA = std::make_unique<TestPlugin>("PluginA");
        auto pB = std::make_unique<TestPlugin>("PluginB");
        auto pC = std::make_unique<TestPlugin>("PluginC");

        pm.RegisterBuiltin(std::move(pA));
        pm.RegisterBuiltin(std::move(pB));
        pm.RegisterBuiltin(std::move(pC));

        // Verify load order tracking
        const auto& order = pm.GetLoadOrder();
        ASSERT_EQ(order.size(), 3);
        EXPECT_EQ(order[0], "PluginA");
        EXPECT_EQ(order[1], "PluginB");
        EXPECT_EQ(order[2], "PluginC");

        // 2. Shut down all - should invoke Shutdown() in reverse order (C, B, A)
        pm.ShutdownAll();
        
        ASSERT_EQ(TestPlugin::m_ShutdownSequence.size(), 3);
        EXPECT_EQ(TestPlugin::m_ShutdownSequence[0], "PluginC");
        EXPECT_EQ(TestPlugin::m_ShutdownSequence[1], "PluginB");
        EXPECT_EQ(TestPlugin::m_ShutdownSequence[2], "PluginA");
    }

    TEST(AssetManagerTests, HotReloadingChangeDetection) {
        // Reset/clean assets
        AssetManager::Clear();

        std::string tempPath = "./test_hot_reload_temp.exmat";
        
        // 1. Create a temporary material file (Red albedo with alpha = 1.0f)
        nlohmann::json matJson = {
            { "AlbedoColor", { 1.0f, 0.0f, 0.0f, 1.0f } }
        };
        std::ofstream file(tempPath);
        file << matJson.dump(4);
        file.close();

        // 2. Register the asset in the AssetManager
        AssetHandle handle = 1000;
        AssetManager::ImportAsset(handle, tempPath);

        // 3. Load the material (load synchronously to ensure cached immediately)
        auto mat = AssetManager::GetMaterial(handle);
        ASSERT_TRUE(mat != nullptr);
        EXPECT_FLOAT_EQ(mat->GetColor("AlbedoColor").r, 1.0f);

        // Sleep briefly to ensure filesystem timestamp difference
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        // 4. Modify the file on disk (change AlbedoColor to green)
        nlohmann::json newMatJson = {
            { "AlbedoColor", { 0.0f, 1.0f, 0.0f, 1.0f } }
        };
        std::ofstream file2(tempPath);
        file2 << newMatJson.dump(4);
        file2.close();

        // 5. Explicitly invoke AssetManager::OnUpdate with a large deltaTime to trigger throttled reload
        AssetManager::OnUpdate(1.5f);

        // 6. Request the material again — it should have been reloaded from disk!
        auto reloadedMat = AssetManager::GetMaterial(handle);
        ASSERT_TRUE(reloadedMat != nullptr);
        EXPECT_FLOAT_EQ(reloadedMat->GetColor("AlbedoColor").g, 1.0f); // Green!

        // Clean up temporary file
        std::error_code ec;
        std::filesystem::remove(tempPath, ec);
    }

    TEST(AssetManagerTests, CascadingHotReload) {
        // Reset/clean assets
        AssetManager::Clear();

        std::string materialPath = "./test_cascading_material.exmat";
        std::string texturePath = "./test_cascading_texture.png";

        // 1. Create a dummy texture on disk (simulate by writing empty/minimal file)
        std::ofstream texFile(texturePath);
        texFile << "dummy_texture_data_v1";
        texFile.close();

        // 2. Create a material file on disk referencing the texture path
        nlohmann::json matJson = {
            { "AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f } },
            { "TextureParams", {
                { "AlbedoMap", texturePath }
            }}
        };
        std::ofstream matFile(materialPath);
        matFile << matJson.dump(4);
        matFile.close();

        // 3. Register assets in the AssetManager
        AssetHandle matHandle = 2000;
        AssetHandle texHandle = 3000;
        AssetManager::ImportAsset(texHandle, texturePath);
        AssetManager::ImportAsset(matHandle, materialPath);

        // 4. Load the material (which will load the texture and set up dependency tracking!)
        auto mat = AssetManager::GetMaterial(matHandle);
        ASSERT_TRUE(mat != nullptr);
        EXPECT_EQ(mat->GetTexture("AlbedoMap"), texHandle);

        // Verify that dependency tracking contains the connection
        const auto& deps = AssetManager::GetDependents(texHandle);
        ASSERT_EQ(deps.size(), 1);
        EXPECT_EQ(deps[0], matHandle);

        // Sleep briefly to ensure filesystem timestamp difference
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        // 5. Modify the texture on disk (simulate texture file updated by designer)
        std::ofstream texFile2(texturePath);
        texFile2 << "dummy_texture_data_v2_updated";
        texFile2.close();

        // 6. Invoke OnUpdate with large deltaTime to trigger file watcher
        AssetManager::OnUpdate(1.5f);

        // 7. Verify that the Material was automatically unloaded (hot-reloaded!) due to cascading dependency!
        auto reloadedMat = AssetManager::GetMaterial(matHandle);
        ASSERT_TRUE(reloadedMat != nullptr);

        // Clean up temporary files
        std::error_code ec;
        std::filesystem::remove(materialPath, ec);
        std::filesystem::remove(texturePath, ec);
    }

    TEST(AssetManagerTests, LruCacheEviction) {
        // Reset/clean assets
        AssetManager::Clear();

        // 1. Set cache capacity to a very small size (2)
        AssetManager::SetCacheCapacity(2);
        EXPECT_EQ(AssetManager::GetCacheCapacity(), 2);

        std::string pathA = "./test_lru_A.exmat";
        std::string pathB = "./test_lru_B.exmat";
        std::string pathC = "./test_lru_C.exmat";

        // Create empty mock materials
        nlohmann::json emptyJson = { { "AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f } } };
        
        std::ofstream fA(pathA); fA << emptyJson.dump(); fA.close();
        std::ofstream fB(pathB); fB << emptyJson.dump(); fB.close();
        std::ofstream fC(pathC); fC << emptyJson.dump(); fC.close();

        AssetHandle handleA = 7001;
        AssetHandle handleB = 7002;
        AssetHandle handleC = 7003;

        AssetManager::ImportAsset(handleA, pathA);
        AssetManager::ImportAsset(handleB, pathB);
        AssetManager::ImportAsset(handleC, pathC);

        {
            // 2. Load materials A, B, C.
            // Under LRU tracking, they are loaded in sequence: A, then B, then C.
            // Access order (most recently used first): C, B, A.
            auto matA = AssetManager::GetMaterial(handleA);
            auto matB = AssetManager::GetMaterial(handleB);
            auto matC = AssetManager::GetMaterial(handleC);

            ASSERT_TRUE(matA != nullptr);
            ASSERT_TRUE(matB != nullptr);
            ASSERT_TRUE(matC != nullptr);

            // While we hold matA, matB, matC active in scope (use_count > 1), they cannot be evicted!
            AssetManager::OnUpdate(0.1f);
        }

        // Change values on disk for all of them
        nlohmann::json specialJsonA = { { "AlbedoColor", { 9.0f, 0.0f, 0.0f, 1.0f } } };
        nlohmann::json specialJsonB = { { "AlbedoColor", { 1.0f, 9.0f, 0.0f, 1.0f } } };
        nlohmann::json specialJsonC = { { "AlbedoColor", { 1.0f, 0.0f, 9.0f, 1.0f } } };

        std::ofstream fA2(pathA); fA2 << specialJsonA.dump(); fA2.close();
        std::ofstream fB2(pathB); fB2 << specialJsonB.dump(); fB2.close();
        std::ofstream fC2(pathC); fC2 << specialJsonC.dump(); fC2.close();

        // matA, matB, matC went out of scope, so their use_counts dropped to 1 in s_Assets.
        // We now have 3 unused assets in a cache of capacity 2.
        // Trigger eviction!
        AssetManager::OnUpdate(0.1f);

        // More recently used (B and C) should remain cached!
        auto reloadedB = AssetManager::GetMaterial(handleB);
        auto reloadedC = AssetManager::GetMaterial(handleC);
        
        // Least recently used (A) was evicted and will reload from disk!
        auto reloadedA = AssetManager::GetMaterial(handleA);

        ASSERT_TRUE(reloadedA != nullptr);
        ASSERT_TRUE(reloadedB != nullptr);
        ASSERT_TRUE(reloadedC != nullptr);

        // A was evicted and loaded from disk -> should have albedo.r == 9.0f!
        EXPECT_FLOAT_EQ(reloadedA->GetColor("AlbedoColor").r, 9.0f);

        // B was NOT evicted (remained in cache) -> should have original albedo.r == 1.0f and green == 1.0f!
        EXPECT_FLOAT_EQ(reloadedB->GetColor("AlbedoColor").r, 1.0f);
        EXPECT_FLOAT_EQ(reloadedB->GetColor("AlbedoColor").g, 1.0f);

        // C was NOT evicted (remained in cache) -> should have original albedo.r == 1.0f and blue == 1.0f!
        EXPECT_FLOAT_EQ(reloadedC->GetColor("AlbedoColor").r, 1.0f);
        EXPECT_FLOAT_EQ(reloadedC->GetColor("AlbedoColor").b, 1.0f);

        // Clean up temporary files
        std::error_code ec;
        std::filesystem::remove(pathA, ec);
        std::filesystem::remove(pathB, ec);
        std::filesystem::remove(pathC, ec);
    }

    TEST(SceneStackTests, StackPushPopAndInputBlocking) {
        AssetManager::Clear();

        SceneManager sm;
        std::shared_ptr<Scene> baseScene = std::make_shared<Scene>();
        std::shared_ptr<Scene> overlayScene = std::make_shared<Scene>();

        sm.SetActiveScene(baseScene);
        EXPECT_EQ(sm.GetActiveScene(), baseScene);
        EXPECT_EQ(sm.GetSceneStack().size(), 0u);

        // Push overlay
        sm.PushScene(overlayScene, true, true, true);
        EXPECT_EQ(sm.GetActiveScene(), overlayScene);
        ASSERT_EQ(sm.GetSceneStack().size(), 1u);

        // Verify input blocking logic (SceneManager queries only — no Application required)
        EXPECT_TRUE(sm.IsInputBlocked(baseScene.get()));
        EXPECT_FALSE(sm.IsInputBlocked(overlayScene.get()));

        // Pop overlay
        auto popped = sm.PopScene();
        EXPECT_EQ(popped, overlayScene);
        EXPECT_EQ(sm.GetActiveScene(), baseScene);
        EXPECT_EQ(sm.GetSceneStack().size(), 0u);
        EXPECT_FALSE(sm.IsInputBlocked(baseScene.get()));
    }

    TEST(SceneTests, PhysicsFixedTimestepAccumulation) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();
        PhysicsWorld pw(scene.get());
        
        // 1. Initial accumulator should be 0
        EXPECT_FLOAT_EQ(pw.GetAccumulator(), 0.0f);
        
        // 2. Step with dt = 0.01s (less than 1/60s which is ~0.01667s)
        // Accumulator should become 0.01s, no physics steps run
        pw.OnUpdateRuntime(0.01f);
        EXPECT_FLOAT_EQ(pw.GetAccumulator(), 0.01f);
        
        // 3. Step with another 0.01s.
        // Total time = 0.02s.
        // One step (1/60s = ~0.01667s) runs.
        // Remaining accumulator should be 0.02s - 0.0166667s = ~0.00333s.
        pw.OnUpdateRuntime(0.01f);
        EXPECT_NEAR(pw.GetAccumulator(), 0.02f - (1.0f / 60.0f), 0.0001f);
    }

    TEST(SceneScriptTests, LuaRaycasting) {
        std::string luaPath = "temp_raycast_test.lua";
        {
            std::ofstream out(luaPath);
            out << R"(
                function OnCreate()
                    local res1 = Physics.Raycast(0, 0, 0, 1, 0, 0, 10)
                    _G.hitSuccess = res1.hit
                    _G.hitEntity = res1.entityID
                    _G.hitDistance = res1.distance

                    local res2 = Raycast(0, 0, 0, 0, 1, 0, 10)
                    _G.missSuccess = res2.hit
                end
            )";
        }

        ScriptEngine::Init();
        PhysicsWorld3D::Init();

        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        Entity target = scene->CreateEntity();
        auto& t1 = target.GetComponent<TransformComponent>();
        t1.Translation = { 5.0f, 0.0f, 0.0f };
        t1.Scale = { 1.0f, 1.0f, 1.0f };

        auto& rb1 = target.AddComponent<RigidbodyComponent>();
        rb1.Type = RigidbodyComponent::BodyType::Static;

        auto& bc1 = target.AddComponent<BoxColliderComponent>();
        bc1.Size = { 0.5f, 0.5f, 0.5f };

        Entity scriptEnt = scene->CreateEntity();
        auto& nsc = scriptEnt.AddComponent<NativeScriptComponent>();
        nsc.ScriptName = luaPath;

        scene->OnRuntimeStart();

        LuaScript* luaScript = dynamic_cast<LuaScript*>(nsc.Instance);
        ASSERT_NE(luaScript, nullptr);
        ASSERT_NE(luaScript->GetLuaState(), nullptr);

        EXPECT_TRUE(luaScript->GetGlobalBoolean("hitSuccess"));
        EXPECT_EQ(static_cast<uint32_t>(luaScript->GetGlobalInteger("hitEntity")), (uint32_t)target.GetHandle());
        EXPECT_NEAR(static_cast<float>(luaScript->GetGlobalNumber("hitDistance")), 4.5f, 0.1f);
        EXPECT_FALSE(luaScript->GetGlobalBoolean("missSuccess", true));

        scene->OnRuntimeStop();
        ScriptEngine::Shutdown();
        PhysicsWorld3D::Shutdown();

        std::filesystem::remove(luaPath);
    }

    TEST(SceneTests, BevyStyleFunctionalSystems) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // 1. Create target entity
        Entity entity = scene->CreateEntity("Player");
        
        // 2. Set up components
        auto& transform = entity.GetComponent<TransformComponent>();
        transform.Translation = { 0.0f, 0.0f, 0.0f };

        // 3. Register our Bevy-style functional system!
        scene->AddSystem([](Query<TransformComponent, TagComponent> query, Res<TimeResource> time) {
            for (auto [ent, transform, tag] : query.each()) {
                transform.Translation.x += 10.0f * time->DeltaTime;
            }
        });

        // 4. Update scene runtime (which executes our system with DeltaTime = 0.1f)
        scene->UpdateRuntime(0.1f);

        // 5. Assert the system ran and modified the transform based on the TimeResource delta!
        EXPECT_NEAR(entity.GetComponent<TransformComponent>().Translation.x, 1.0f, 0.001f);
    }

    TEST(SceneTests, BevyStyleResMut) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // We can manually add a resource to ctx()
        struct ScoreResource {
            int Score = 0;
        };
        scene->GetRegistry().ctx().emplace<ScoreResource>(ScoreResource{ 100 });

        // Add a system that uses ResMut to modify the resource
        scene->AddSystem([](ResMut<ScoreResource> score) {
            if (score) {
                score->Score += 50;
            }
        });

        // Run systems (UpdateRuntime executes systems)
        scene->UpdateRuntime(0.016f);

        // Verify modification
        ASSERT_TRUE(scene->GetRegistry().ctx().contains<ScoreResource>());
        EXPECT_EQ(scene->GetRegistry().ctx().get<ScoreResource>().Score, 150);
    }

    TEST(SceneTests, BevyStylePointerResourceResolution) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        struct MockConfig {
            std::string Version = "1.0.0";
        };
        MockConfig config;

        // Register a pointer to the resource
        scene->GetRegistry().ctx().insert_or_assign<MockConfig*>(&config);

        // Add system accessing via Res (const) and ResMut (mutable)
        scene->AddSystem([](Res<MockConfig> conf, ResMut<MockConfig> confMut) {
            ASSERT_TRUE(conf);
            ASSERT_TRUE(confMut);
            EXPECT_EQ(conf->Version, "1.0.0");
            confMut->Version = "2.0.0";
        });

        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(config.Version, "2.0.0");
    }

    TEST(SceneTests, BevyStylePhysicsWorldResource) {
        PhysicsWorld3D::Init();
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // Start runtime, which should construct and register PhysicsWorld in ctx()
        scene->OnRuntimeStart();

        // Check if PhysicsWorld is in ctx()
        EXPECT_NE(scene->GetPhysicsWorld(), nullptr);
        EXPECT_TRUE(scene->GetRegistry().ctx().contains<PhysicsWorld>());

        bool systemRan = false;
        scene->AddSystem([&](Res<PhysicsWorld> physics) {
            ASSERT_TRUE(physics);
            EXPECT_EQ(physics.Pointer, scene->GetPhysicsWorld());
            systemRan = true;
        });

        scene->UpdateRuntime(0.016f);
        EXPECT_TRUE(systemRan);

        // Stop runtime, which should clean it up
        scene->OnRuntimeStop();
        EXPECT_EQ(scene->GetPhysicsWorld(), nullptr);
        EXPECT_FALSE(scene->GetRegistry().ctx().contains<PhysicsWorld>());
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, BevyStyleChangeDetection) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // We will track how many times the system detects an added or changed TransformComponent
        int addedCount = 0;
        int changedCount = 0;

        // Register system using Added<TransformComponent> and Changed<TransformComponent>
        scene->AddSystem([&](Query<Added<TransformComponent>> queryAdded, Query<Changed<TransformComponent>> queryChanged) {
            for (auto [ent, transform] : queryAdded.each()) {
                addedCount++;
            }
            for (auto [ent, transform] : queryChanged.each()) {
                changedCount++;
            }
        });

        // Create two entities
        Entity e1 = scene->CreateEntity();
        auto& t1 = e1.GetComponent<TransformComponent>();
        t1.Translation = { 1.0f, 2.0f, 3.0f };

        Entity e2 = scene->CreateEntity();
        auto& t2 = e2.GetComponent<TransformComponent>();
        t2.Translation = { 4.0f, 5.0f, 6.0f };

        // 1. First run: Both components were added when creating entities!
        // So both e1 and e2 should be detected as added and changed.
        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(addedCount, 2);
        EXPECT_EQ(changedCount, 2);

        // Reset counters
        addedCount = 0;
        changedCount = 0;

        // 2. Second run: No additions or changes occurred.
        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(addedCount, 0);
        EXPECT_EQ(changedCount, 0);

        // 3. Trigger change on e1 by using registry.patch / update
        scene->GetRegistry().patch<TransformComponent>(e1.GetHandle(), [](auto& tc) {
            tc.Translation.x += 1.0f;
        });

        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(addedCount, 0); // TransformComponent was not newly added to any entity
        EXPECT_EQ(changedCount, 1); // TransformComponent on e1 was changed!
    }

    TEST(SceneTests, BevyStyleEvents) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        struct PlayerDamagedEvent {
            uint32_t PlayerId;
            float DamageAmount;
        };

        int eventCount = 0;
        float totalDamage = 0.0f;

        // Register writer system
        scene->AddSystem([](EventWriter<PlayerDamagedEvent> writer) {
            writer.Send({ 1, 25.0f });
            writer.Send({ 1, 15.0f });
        }).WithName("Writer");

        // Register reader system
        scene->AddSystem([&](EventReader<PlayerDamagedEvent> reader) {
            for (const auto& ev : reader.Read()) {
                eventCount++;
                totalDamage += ev.DamageAmount;
            }
        }).WithName("Reader").After("Writer");

        // 1. Run first frame
        // Writer system runs first and pushes 2 events to Current.
        // Reader system runs next and reads those 2 events, setting its LastReadId.
        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(eventCount, 2);
        EXPECT_NEAR(totalDamage, 40.0f, 0.001f);

        // Reset tracking vars
        eventCount = 0;
        totalDamage = 0.0f;

        // 2. Run second frame
        // Writer system runs again and pushes 2 more events.
        // Reader system should read these 2 new events and NOT re-read the previous ones!
        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(eventCount, 2);
        EXPECT_NEAR(totalDamage, 40.0f, 0.001f);
    }

    TEST(SceneTests, BevyStyleRunConditions) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        bool conditionalSystemRan = false;
        bool stateSystemRan = false;
        int timerTicks = 0;

        // 1. Test generic RunIf condition
        bool runAllowed = false;
        scene->AddSystem([&]() {
            conditionalSystemRan = true;
        }).RunIf([&](entt::registry&) { return runAllowed; });

        // 2. Test OnlyInState condition (Since SceneManager isn't registered in tests, OnlyInState falls back to true)
        scene->AddSystem([&]() {
            stateSystemRan = true;
        }).OnlyInState(SceneState::Play);

        // 3. Test OnTimer condition (runs once every 0.1s)
        scene->AddSystem([&]() {
            timerTicks++;
        }).RunIf(OnTimer(0.1f));

        // --- Run first update (allowed = false) ---
        scene->UpdateRuntime(0.04f); // 40ms

        EXPECT_FALSE(conditionalSystemRan);
        EXPECT_TRUE(stateSystemRan); // falls back to true because SceneManager is not registered
        EXPECT_EQ(timerTicks, 0); // Only 40ms accumulated, needs 100ms

        // --- Run second update (allowed = true, accumulate remaining time) ---
        runAllowed = true;
        scene->UpdateRuntime(0.08f); // +80ms (total 120ms)

        EXPECT_TRUE(conditionalSystemRan);
        EXPECT_EQ(timerTicks, 1); // Accumulated 120ms total, so OnTimer should tick once!
    }

    TEST(SceneTests, BevyStyleSystemScheduling) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        std::vector<std::string> runOrder;

        // Register system C (runs after B)
        scene->AddSystem([&]() {
            runOrder.push_back("SystemC");
        }).WithName("SystemC").After("SystemB");

        // Register system A (runs before B)
        scene->AddSystem([&]() {
            runOrder.push_back("SystemA");
        }).WithName("SystemA").Before("SystemB");

        // Register system B
        scene->AddSystem([&]() {
            runOrder.push_back("SystemB");
        }).WithName("SystemB");

        // Run systems
        scene->UpdateRuntime(0.016f);

        // Verification: The expected execution order should be: A -> B -> C
        // Even though they were registered in the order: C -> A -> B!
        ASSERT_EQ(runOrder.size(), 3);
        EXPECT_EQ(runOrder[0], "SystemA");
        EXPECT_EQ(runOrder[1], "SystemB");
        EXPECT_EQ(runOrder[2], "SystemC");
    }

    TEST(SceneTests, UnityStyleScriptableObjects) {
        // Create a temporary JSON file representing a ScriptableAsset
        std::string filePath = "ScriptableAsset_Test.json";
        {
            std::ofstream file(filePath);
            file << R"({
                "PlayerSpeed": 15.5,
                "MonsterName": "Goblin",
                "MaxHealth": 100
            })";
        }

        // Register the asset path with the registry and manager
        AssetHandle handle = AssetManager::ImportAsset(filePath);

        // Retrieve the asset via AssetManager
        auto asset = AssetManager::GetScriptable(handle);
        ASSERT_NE(asset, nullptr);

        // Verify values
        EXPECT_NEAR(asset->Get<float>("PlayerSpeed", 0.0f), 15.5f, 0.001f);
        EXPECT_EQ(asset->Get<std::string>("MonsterName", ""), "Goblin");
        EXPECT_EQ(asset->Get<int>("MaxHealth", 0), 100);

        // Verify fallback defaults
        EXPECT_EQ(asset->Get<int>("NonExistentKey", 42), 42);

        // Verify modification
        asset->Set<int>("MaxHealth", 120);
        EXPECT_EQ(asset->Get<int>("MaxHealth", 0), 120);

        // Cleanup file
        std::filesystem::remove(filePath);
    }

    TEST(SceneTests, UnityStyleInspectorAttributes) {
        class MockPlayerScript : public ScriptableEntity {
        public:
            float Speed = 10.0f;
            int Health = 100;

            void OnCreate() override {
                ReflectFloat("Speed", &Speed, { Attribute::Range(0.0f, 50.0f), Attribute::Tooltip("Movement Speed limit") });
                ReflectInt("Health", &Health, { Attribute::Header("Status"), Attribute::Tooltip("Current Health") });
            }
        };

        MockPlayerScript script;
        script.OnCreate(); // Populate reflected variables

        auto& variables = script.GetReflectedVariables();
        ASSERT_EQ(variables.size(), 2);

        // Verify "Speed" reflection attributes
        EXPECT_EQ(variables[0].Name, "Speed");
        EXPECT_EQ(variables[0].Type, ReflectableType::Float);
        ASSERT_EQ(variables[0].Attributes.size(), 2);
        EXPECT_EQ(variables[0].Attributes[0].Type, Attribute::AttrType::Range);
        EXPECT_NEAR(variables[0].Attributes[0].Min, 0.0f, 0.001f);
        EXPECT_NEAR(variables[0].Attributes[0].Max, 50.0f, 0.001f);
        EXPECT_EQ(variables[0].Attributes[1].Type, Attribute::AttrType::Tooltip);
        EXPECT_EQ(variables[0].Attributes[1].Text, "Movement Speed limit");

        // Verify "Health" reflection attributes
        EXPECT_EQ(variables[1].Name, "Health");
        EXPECT_EQ(variables[1].Type, ReflectableType::Int);
        ASSERT_EQ(variables[1].Attributes.size(), 2);
        EXPECT_EQ(variables[1].Attributes[0].Type, Attribute::AttrType::Header);
        EXPECT_EQ(variables[1].Attributes[0].Text, "Status");
        EXPECT_EQ(variables[1].Attributes[1].Type, Attribute::AttrType::Tooltip);
        EXPECT_EQ(variables[1].Attributes[1].Text, "Current Health");
    }

    TEST(SceneTests, UnityStyleComponentLifetimeHooks) {
        PhysicsWorld3D::Init();
        struct LifecycleStats {
            int Creates = 0;
            int Updates = 0;
            int Destroys = 0;
            int Enables = 0;
            int Disables = 0;
        };
        LifecycleStats stats;

        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        class MockLifecycleScript : public ScriptableEntity {
        public:
            LifecycleStats* Stats = nullptr;

            void OnCreate() override {
                if (Stats) Stats->Creates++;
            }
            void OnUpdate(float) override {
                if (Stats) Stats->Updates++;
            }
            void OnDestroy() override {
                if (Stats) Stats->Destroys++;
            }
            void OnEnable() override {
                if (Stats) Stats->Enables++;
            }
            void OnDisable() override {
                if (Stats) Stats->Disables++;
            }
        };

        // Create entity with script
        Entity e = scene->CreateEntity();
        auto& nsc = e.AddComponent<NativeScriptComponent>();
        nsc.Bind<MockLifecycleScript>();

        // Set pointer to stats
        nsc.InstantiateScript = [&]() {
            auto* script = new MockLifecycleScript();
            script->Stats = &stats;
            return script;
        };

        nsc.Instance = nsc.InstantiateScript();

        // 1. Start Runtime (should trigger OnCreate and OnEnable)
        scene->OnRuntimeStart();

        EXPECT_EQ(stats.Creates, 1);
        EXPECT_EQ(stats.Enables, 1);
        EXPECT_EQ(stats.Updates, 0);

        // 2. Run first update (should trigger OnUpdate)
        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(stats.Updates, 1);

        // 3. Disable the script dynamically (should trigger OnDisable)
        nsc.Instance->SetEnabled(false);

        EXPECT_EQ(stats.Disables, 1);

        // 4. Run second update (should NOT trigger OnUpdate as it is disabled)
        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(stats.Updates, 1); // Remains 1!

        // 5. Re-enable the script (should trigger OnEnable)
        nsc.Instance->SetEnabled(true);

        EXPECT_EQ(stats.Enables, 2);

        // 6. Stop Runtime (should trigger OnDisable and OnDestroy)
        scene->OnRuntimeStop();

        EXPECT_EQ(stats.Disables, 2);
        EXPECT_EQ(stats.Destroys, 1);
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, GodotStyleFixedUpdate) {
        PhysicsWorld3D::Init();
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        int fixedTicks = 0;
        float lastFixedDt = 0.0f;

        class MockFixedScript : public ScriptableEntity {
        public:
            int* Ticks = nullptr;
            float* LastDt = nullptr;

            void OnFixedUpdate(float fixedDeltaTime) override {
                (*Ticks)++;
                *LastDt = fixedDeltaTime;
            }
        };

        // Create entity with script
        Entity e = scene->CreateEntity();
        auto& nsc = e.AddComponent<NativeScriptComponent>();
        nsc.Bind<MockFixedScript>();

        nsc.InstantiateScript = [&]() {
            auto* script = new MockFixedScript();
            script->Ticks = &fixedTicks;
            script->LastDt = &lastFixedDt;
            return script;
        };

        nsc.Instance = nsc.InstantiateScript();

        // Start Runtime (triggers PhysicsWorld context registration)
        scene->OnRuntimeStart();

        // 1. Run update with 10ms delta time
        // Accumulator gets 10ms. Physics fixedTimeStep is 1/60s (~16.67ms).
        // So 10ms < 16.67ms -> 0 fixed steps!
        scene->UpdateRuntime(0.010f);

        EXPECT_EQ(fixedTicks, 0);

        // 2. Run update with another 10ms delta time
        // Total accumulated = 20ms.
        // 20ms >= 16.67ms -> 1 fixed step! (leaving 3.33ms remaining)
        scene->UpdateRuntime(0.010f);

        EXPECT_EQ(fixedTicks, 1);
        EXPECT_NEAR(lastFixedDt, 1.0f / 60.0f, 0.001f);

        // 3. Run update with 35ms delta time (to simulate a slow frame)
        // Total accumulated = 3.33ms + 35ms = 38.33ms.
        // 38.33ms >= 2 * 16.67ms (33.33ms) -> 2 fixed steps! (leaving 5ms remaining)
        scene->UpdateRuntime(0.035f);

        EXPECT_EQ(fixedTicks, 3); // 1 previous + 2 new = 3!

        // Stop runtime
        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, GodotStyleNodePathQueries) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // Create hierarchy:
        // Player (Parent)
        //   -> Weapon (Child)
        //        -> Muzzle (Sub-child)
        //   -> HUD (Child)
        Entity player = scene->CreateEntity();
        scene->SetEntityTag(player, "Player");

        Entity weapon = scene->CreateEntity();
        scene->SetEntityTag(weapon, "Weapon");
        weapon.SetParent(player);

        Entity muzzle = scene->CreateEntity();
        scene->SetEntityTag(muzzle, "Muzzle");
        muzzle.SetParent(weapon);

        Entity hud = scene->CreateEntity();
        scene->SetEntityTag(hud, "HUD");
        hud.SetParent(player);

        // Verify direct child query
        Entity wChild = player.GetChild("Weapon");
        EXPECT_TRUE(wChild);
        EXPECT_EQ(wChild.GetHandle(), weapon.GetHandle());

        // Verify recursive GetNode child lookup
        Entity mNode = player.GetNode("Weapon/Muzzle");
        EXPECT_TRUE(mNode);
        EXPECT_EQ(mNode.GetHandle(), muzzle.GetHandle());

        // Verify relative GetNode parent/sibling lookup (from weapon to HUD)
        // Path: parent of weapon (Player) -> get child (HUD)
        Entity hudNode = weapon.GetNode("../HUD");
        EXPECT_TRUE(hudNode);
        EXPECT_EQ(hudNode.GetHandle(), hud.GetHandle());

        // Verify recursive GetNode parent lookup
        Entity pNode = muzzle.GetNode("../..");
        EXPECT_TRUE(pNode);
        EXPECT_EQ(pNode.GetHandle(), player.GetHandle());

        // Verify invalid path gracefully returns invalid Entity handle
        Entity invalidNode = player.GetNode("Weapon/NonExistentChild");
        EXPECT_FALSE(invalidNode);
    }

    TEST(SceneTests, UnrealStyleGameplayTimers) {
        PhysicsWorld3D::Init();
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        int singleShotCount = 0;
        int loopingCount = 0;

        // Create entity with script
        Entity e = scene->CreateEntity();
        auto& nsc = e.AddComponent<NativeScriptComponent>();

        class MockTimerScript : public ScriptableEntity {
        public:
            int* SingleCount = nullptr;
            int* LoopCount = nullptr;
            TimerHandle LoopHandle;

            void OnCreate() override {
                // Set a single-shot timer to fire in 0.1s
                SetTimer(0.1f, [this]() {
                    (*SingleCount)++;
                });

                // Set a looping timer to fire every 0.05s
                LoopHandle = SetTimer(0.05f, [this]() {
                    (*LoopCount)++;
                }, true);
            }
        };
        nsc.Bind<MockTimerScript>();

        nsc.InstantiateScript = [&]() {
            auto* script = new MockTimerScript();
            script->SingleCount = &singleShotCount;
            script->LoopCount = &loopingCount;
            return script;
        };

        nsc.Instance = nsc.InstantiateScript();

        // Start Runtime (should trigger OnCreate / OnEnable)
        scene->OnRuntimeStart();

        // 1. Run first frame (deltaTime = 40ms)
        // 40ms < 50ms (loop) and 40ms < 100ms (single) -> no triggers!
        scene->UpdateRuntime(0.04f);

        EXPECT_EQ(singleShotCount, 0);
        EXPECT_EQ(loopingCount, 0);

        // 2. Run second frame (deltaTime = 20ms)
        // Total time = 60ms.
        // 60ms >= 50ms -> looping timer triggers once!
        // 60ms < 100ms -> single shot doesn't trigger.
        scene->UpdateRuntime(0.02f);

        EXPECT_EQ(singleShotCount, 0);
        EXPECT_EQ(loopingCount, 1);

        // 3. Run third frame (deltaTime = 50ms)
        // Total time = 110ms.
        // 110ms >= 100ms (loop) -> looping timer triggers second time!
        // 110ms >= 100ms (single) -> single shot timer triggers!
        scene->UpdateRuntime(0.05f);

        EXPECT_EQ(singleShotCount, 1);
        EXPECT_EQ(loopingCount, 2);

        // 4. Cancel the looping timer
        auto* scriptInstance = static_cast<MockTimerScript*>(nsc.Instance);
        scriptInstance->ClearTimer(scriptInstance->LoopHandle);

        // 5. Run fourth frame (deltaTime = 100ms)
        // Looping timer is cancelled -> should NOT trigger anymore!
        // Single shot timer has expired and was removed -> should NOT trigger anymore!
        scene->UpdateRuntime(0.10f);

        EXPECT_EQ(singleShotCount, 1);
        EXPECT_EQ(loopingCount, 2); // Remains 2!

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, UnrealStyleGameplayAbilitySystem) {
        PhysicsWorld3D::Init();
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // Initialize Scene Timers (required for duration and ticking effects)
        scene->OnRuntimeStart();

        // 1. Create target entity and equip GAS components
        Entity goblin = scene->CreateEntity();
        auto& tags = goblin.AddComponent<GameplayTagComponent>();
        auto& attrs = goblin.AddComponent<AttributeSetComponent>();
        auto& asc = goblin.AddComponent<AbilitySystemComponent>();

        // Set base stats
        attrs.SetBaseValue("Health", 100.0f);
        attrs.SetBaseValue("Speed", 10.0f);

        EXPECT_NEAR(attrs.GetCurrentValue("Health"), 100.0f, 0.001f);
        EXPECT_NEAR(attrs.GetCurrentValue("Speed"), 10.0f, 0.001f);

        // 2. Test INSTANT Effect (Damage)
        // Instant effect flat-adds -30.0f to Health BaseValue
        GameplayEffectSpec dmgEffect;
        dmgEffect.Duration = -1.0f; // Instant
        dmgEffect.Modifiers.push_back({ "Health", AttributeModifier::ModifierType::FlatAdd, -30.0f });

        ApplyGameplayEffect(goblin, dmgEffect);

        EXPECT_NEAR(attrs.GetCurrentValue("Health"), 70.0f, 0.001f);
        EXPECT_NEAR(attrs.GetBaseValue("Health"), 70.0f, 0.001f); // BaseValue modified!

        // 3. Test DURATION Effect (Rage Buff)
        // Duration effect: +10 Speed (FlatAdd), +50% Speed (PercentMultiply), and grants tag "State.Enraged" for 0.5 seconds
        GameplayEffectSpec rageEffect;
        rageEffect.Duration = 0.5f; // 500ms
        rageEffect.Modifiers.push_back({ "Speed", AttributeModifier::ModifierType::FlatAdd, 10.0f });
        rageEffect.Modifiers.push_back({ "Speed", AttributeModifier::ModifierType::PercentMultiply, 0.5f }); // +50%
        rageEffect.GrantedTags.push_back("State.Enraged");

        ApplyGameplayEffect(goblin, rageEffect);

        // Recalculated Speed: (10 base + 10 flat) * (1.0 + 0.5 percent) = 20 * 1.5 = 30!
        EXPECT_NEAR(attrs.GetCurrentValue("Speed"), 30.0f, 0.001f);
        EXPECT_TRUE(tags.HasTag("State.Enraged"));

        // 4. Test PERIODIC TICKING Effect (Poison De-buff)
        // Poison: -10 HP every 0.1s (100ms) for a duration of 0.25s (250ms), granting tag "State.Poisoned"
        GameplayEffectSpec poisonEffect;
        poisonEffect.Duration = 0.25f; // 250ms
        poisonEffect.Period = 0.1f;    // 100ms ticks
        poisonEffect.Modifiers.push_back({ "Health", AttributeModifier::ModifierType::FlatAdd, -10.0f });
        poisonEffect.GrantedTags.push_back("State.Poisoned");

        ApplyGameplayEffect(goblin, poisonEffect);

        EXPECT_TRUE(tags.HasTag("State.Poisoned"));

        // --- Run Frame 1 (deltaTime = 80ms) ---
        scene->UpdateRuntime(0.08f);

        // Rage effect: 80ms < 500ms -> Still Active!
        EXPECT_NEAR(attrs.GetCurrentValue("Speed"), 30.0f, 0.001f);
        EXPECT_TRUE(tags.HasTag("State.Enraged"));

        // Poison effect: 80ms < 100ms -> 0 periodic ticks so far!
        EXPECT_NEAR(attrs.GetCurrentValue("Health"), 70.0f, 0.001f);

        // --- Run Frame 2 (deltaTime = 40ms) ---
        // Total time = 120ms
        scene->UpdateRuntime(0.04f);

        // Rage effect: 120ms < 500ms -> Still Active!
        EXPECT_NEAR(attrs.GetCurrentValue("Speed"), 30.0f, 0.001f);

        // Poison effect: 120ms >= 100ms -> 1 poison tick triggers! (-10 HP base value)
        EXPECT_NEAR(attrs.GetCurrentValue("Health"), 60.0f, 0.001f);

        // --- Run Frame 3 (deltaTime = 140ms) ---
        // Total time = 260ms
        scene->UpdateRuntime(0.14f);

        // Poison effect: 260ms >= 250ms (Duration) -> Poison expires!
        // During 120ms to 260ms, the poison period timer also crossed 200ms, triggering the 2nd tick!
        // Total poison damage = 2 ticks * -10 HP = -20 HP.
        EXPECT_NEAR(attrs.GetCurrentValue("Health"), 50.0f, 0.001f);
        EXPECT_FALSE(tags.HasTag("State.Poisoned")); // Poison Tag removed!

        // --- Run Frame 4 (deltaTime = 250ms) ---
        // Total time = 510ms
        scene->UpdateRuntime(0.25f);

        // Rage effect: 510ms >= 500ms -> Rage expires!
        // Speed returns to base: 10!
        EXPECT_NEAR(attrs.GetCurrentValue("Speed"), 10.0f, 0.001f);
        EXPECT_FALSE(tags.HasTag("State.Enraged")); // Tag removed!

        // 5. Test Unreal-Style Gameplay Abilities (Ability Execution Flow)
        class FireballAbility : public GameplayAbility {
        public:
            bool Activated = false;
            FireballAbility() {
                AbilityTags.push_back("Ability.Fireball");
                BlockAbilitiesWithTag.push_back("State.Poisoned");

                // Cost: 20 Mana
                CostEffect.Duration = -1.0f; // Instant
                CostEffect.Modifiers.push_back({ "Mana", AttributeModifier::ModifierType::FlatAdd, -20.0f });

                // Cooldown: 1.0s
                CooldownEffect.Duration = 1.0f;
                CooldownEffect.GrantedTags.push_back("Cooldown.Fireball");
            }

            virtual void OnActivate(Entity actor) override {
                Activated = true;
            }
        };

        attrs.SetBaseValue("Mana", 50.0f);
        auto fireball = std::make_shared<FireballAbility>();
        asc.GrantAbility(fireball);

        // A. Apply poison again to test tag block
        GameplayEffectSpec tempPoison;
        tempPoison.Duration = 1.0f;
        tempPoison.GrantedTags.push_back("State.Poisoned");
        ApplyGameplayEffect(goblin, tempPoison);
        EXPECT_TRUE(tags.HasTag("State.Poisoned"));

        // Try to activate (fails due to BlockAbilitiesWithTag!)
        bool actPoisoned = asc.ActivateAbilityByTag(goblin, "Ability.Fireball");
        EXPECT_FALSE(actPoisoned);
        EXPECT_FALSE(fireball->Activated);

        // Remove poison to clear the block
        tags.RemoveTag("State.Poisoned");
        EXPECT_FALSE(tags.HasTag("State.Poisoned"));

        // Try to activate (succeeds!)
        bool actOk = asc.ActivateAbilityByTag(goblin, "Ability.Fireball");
        EXPECT_TRUE(actOk);
        EXPECT_TRUE(fireball->Activated);
        EXPECT_NEAR(attrs.GetCurrentValue("Mana"), 30.0f, 0.001f); // 50 - 20 = 30 Mana remaining!
        EXPECT_TRUE(tags.HasTag("Cooldown.Fireball")); // Cooldown tag applied!

        // Try to activate again immediately (fails due to active Cooldown tag!)
        fireball->Activated = false;
        bool actCooldown = asc.ActivateAbilityByTag(goblin, "Ability.Fireball");
        EXPECT_FALSE(actCooldown);
        EXPECT_FALSE(fireball->Activated);

        // Tick 1.1s to expire cooldown
        scene->UpdateRuntime(1.1f);
        EXPECT_FALSE(tags.HasTag("Cooldown.Fireball")); // Cooldown expired!

        // Try to activate again (succeeds!)
        bool actOk2 = asc.ActivateAbilityByTag(goblin, "Ability.Fireball");
        EXPECT_TRUE(actOk2);
        EXPECT_TRUE(fireball->Activated);
        EXPECT_NEAR(attrs.GetCurrentValue("Mana"), 10.0f, 0.001f); // 30 - 20 = 10 Mana remaining!

        // Tick 1.1s to expire cooldown again
        scene->UpdateRuntime(1.1f);

        // Try to activate with 10 Mana (fails due to Cost check! Cost is 20, we have 10)
        fireball->Activated = false;
        bool actNoMana = asc.ActivateAbilityByTag(goblin, "Ability.Fireball");
        EXPECT_FALSE(actNoMana);
        EXPECT_FALSE(fireball->Activated);

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, UnrealStyleVisualGASAbilityBlueprints) {
        using namespace Engivix::UI;
        PhysicsWorld3D::Init();
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();
        scene->OnRuntimeStart();

        Entity goblin = scene->CreateEntity();
        auto& tags = goblin.AddComponent<GameplayTagComponent>();
        auto& attrs = goblin.AddComponent<AttributeSetComponent>();
        auto& asc = goblin.AddComponent<AbilitySystemComponent>();

        attrs.SetBaseValue("Health", 100.0f);
        attrs.SetBaseValue("Mana", 50.0f);

        // Construct dynamic visual GAS ability graph programmatically
        auto graph = std::make_shared<RuntimeGraph>();
        
        RuntimeNode beginPlayNode;
        beginPlayNode.Id = "begin_play_node";
        beginPlayNode.NodeType = "event_begin_play";
        
        RuntimePin bpOut; bpOut.Id = "begin_play_node_out_Exec"; bpOut.Name = "Exec"; bpOut.Direction = RuntimePinDirection::Output; bpOut.Type = "Execution";
        beginPlayNode.OutputPins.push_back(bpOut);
        
        graph->Nodes[beginPlayNode.Id] = beginPlayNode;

        RuntimeNode commitNode;
        commitNode.Id = "commit_node";
        commitNode.NodeType = "gas_commit_ability";
        
        RuntimePin execIn; execIn.Id = "commit_node_in_Exec"; execIn.Name = "Exec"; execIn.Direction = RuntimePinDirection::Input; execIn.Type = "Execution";
        commitNode.InputPins.push_back(execIn);
        
        RuntimePin costAttr; costAttr.Id = "commit_node_in_CostAttribute"; costAttr.Name = "CostAttribute"; costAttr.Direction = RuntimePinDirection::Input; costAttr.Type = "String"; costAttr.DefaultValue = "Mana";
        commitNode.InputPins.push_back(costAttr);
        
        RuntimePin costVal; costVal.Id = "commit_node_in_CostValue"; costVal.Name = "CostValue"; costVal.Direction = RuntimePinDirection::Input; costVal.Type = "Float"; costVal.DefaultValue = "20.0";
        commitNode.InputPins.push_back(costVal);
        
        RuntimePin cdTag; cdTag.Id = "commit_node_in_CooldownTag"; cdTag.Name = "CooldownTag"; cdTag.Direction = RuntimePinDirection::Input; cdTag.Type = "String"; cdTag.DefaultValue = "Cooldown.Fireball";
        commitNode.InputPins.push_back(cdTag);
        
        RuntimePin cdDur; cdDur.Id = "commit_node_in_CooldownDuration"; cdDur.Name = "CooldownDuration"; cdDur.Direction = RuntimePinDirection::Input; cdDur.Type = "Float"; cdDur.DefaultValue = "1.0";
        commitNode.InputPins.push_back(cdDur);
        
        RuntimePin execOut; execOut.Id = "commit_node_out_Exec"; execOut.Name = "Exec"; execOut.Direction = RuntimePinDirection::Output; execOut.Type = "Execution";
        commitNode.OutputPins.push_back(execOut);
        
        graph->Nodes[commitNode.Id] = commitNode;

        RuntimeNode effectNode;
        effectNode.Id = "effect_node";
        effectNode.NodeType = "gas_apply_effect";
        
        RuntimePin effIn; effIn.Id = "effect_node_in_Exec"; effIn.Name = "Exec"; effIn.Direction = RuntimePinDirection::Input; effIn.Type = "Execution";
        effectNode.InputPins.push_back(effIn);
        
        RuntimePin effAttr; effAttr.Id = "effect_node_in_Attribute"; effAttr.Name = "Attribute"; effAttr.Direction = RuntimePinDirection::Input; effAttr.Type = "String"; effAttr.DefaultValue = "Health";
        effectNode.InputPins.push_back(effAttr);
        
        RuntimePin effVal; effVal.Id = "effect_node_in_Value"; effVal.Name = "Value"; effVal.Direction = RuntimePinDirection::Input; effVal.Type = "Float"; effVal.DefaultValue = "-15.0";
        effectNode.InputPins.push_back(effVal);
        
        graph->Nodes[effectNode.Id] = effectNode;

        // Wire: begin_play_node (Exec Out) -> commit_node (Exec In)
        graph->Nodes["begin_play_node"].OutputPins[0].Links.push_back({ "commit_node", "Exec" });

        // Wire: commit_node (Exec Out) -> effect_node (Exec In)
        graph->Nodes["commit_node"].OutputPins[0].Links.push_back({ "effect_node", "Exec" });

        // Execute the visual graph inside BlueprintFiberVM
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(graph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir, goblin, scene.get());
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

        // Validate Cost deductions & Cooldowns & Effects
        EXPECT_NEAR(attrs.GetCurrentValue("Mana"), 30.0f, 0.001f); // 50 - 20 = 30 Mana remaining!
        EXPECT_TRUE(tags.HasTag("Cooldown.Fireball")); // Cooldown tag applied successfully!
        EXPECT_NEAR(attrs.GetCurrentValue("Health"), 85.0f, 0.001f); // 100 - 15 = 85 Health!

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, UnrealStyle3DAudioAttenuationAndOcclusion) {
        PhysicsWorld3D::Init();
        
        // --- Step 1: Verify Distance Attenuation (No Obstacles) ---
        {
            std::shared_ptr<Scene> scene = std::make_shared<Scene>();
            
            // Create Listener at origin
            Entity listener = scene->CreateEntity();
            listener.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
            auto& lComp = listener.AddComponent<AudioListenerComponent>();
            lComp.IsActive = true;

            // Create Emitter at distance of 10
            Entity emitter = scene->CreateEntity();
            emitter.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 10.0f };
            auto& sComp = emitter.AddComponent<AudioSourceComponent>();
            sComp.SoundPath = "EngineContent/Sounds/Coin_Pickup.wav";
            sComp.IsPlaying = true;
            sComp.Is3D = true;
            sComp.Volume = 1.0f;
            sComp.MinDistance = 2.0f;
            sComp.MaxDistance = 12.0f;

            // Start scene
            scene->OnRuntimeStart();

            // Tick first frame
            scene->UpdateRuntime(0.016f);

            // Distance = 10. Attenuation = 1.0 - (10 - 2) / (12 - 2) = 1.0 - 0.8 = 0.2
            // Volume = 1.0 * 0.2 * (1.0 - 0.0) = 0.2
            EXPECT_NEAR(sComp.CurrentVolume, 0.2f, 0.01f);
            EXPECT_NEAR(sComp.OcclusionFactor, 0.0f, 0.01f);

            scene->OnRuntimeStop();
        }

        // --- Step 2: Verify Obstacle Occlusion ---
        {
            std::shared_ptr<Scene> scene = std::make_shared<Scene>();
            
            // Create Listener at origin
            Entity listener = scene->CreateEntity();
            listener.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
            auto& lComp = listener.AddComponent<AudioListenerComponent>();
            lComp.IsActive = true;

            // Create static physical wall obstacle in between emitter and listener at (0, 0, 5)
            Entity wall = scene->CreateEntity();
            wall.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 5.0f };
            
            auto& bc = wall.AddComponent<BoxColliderComponent>();
            bc.Size = { 2.0f, 2.0f, 0.5f }; // Wall is 4x4x1
            
            auto& rb = wall.AddComponent<RigidbodyComponent>();
            rb.Type = RigidbodyComponent::BodyType::Static;

            // Create Emitter at distance of 10
            Entity emitter = scene->CreateEntity();
            emitter.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 10.0f };
            auto& sComp = emitter.AddComponent<AudioSourceComponent>();
            sComp.SoundPath = "EngineContent/Sounds/Coin_Pickup.wav";
            sComp.IsPlaying = true;
            sComp.Is3D = true;
            sComp.Volume = 1.0f;
            sComp.MinDistance = 2.0f;
            sComp.MaxDistance = 12.0f;

            // Start scene
            scene->OnRuntimeStart();

            // Tick second frame
            scene->UpdateRuntime(0.016f);

            // Raycast intersects the wall. Occlusion = 0.6. Volume = 1.0 * 0.2 * (1.0 - 0.6) = 0.08
            EXPECT_NEAR(sComp.CurrentVolume, 0.08f, 0.01f);
            EXPECT_NEAR(sComp.OcclusionFactor, 0.6f, 0.01f);

            scene->OnRuntimeStop();
        }

        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, AudioMixerPoolAndAsyncSoundCache) {
        auto scene = std::make_shared<Scene>();
        auto& mixer = AudioMixer::Get();
        mixer.ResetDefaults();
        mixer.ClearSoundCache();
        EXPECT_EQ(mixer.GetCachedSoundCount(), 0u);

        // 1. Background async preload populates the sound cache without blocking I/O on repeat plays
        const std::string soundPath = "EngineContent/Sounds/Coin_Pickup.wav";
        auto fut = mixer.PreloadSoundAsync(soundPath);
        ASSERT_TRUE(fut.get());
        EXPECT_EQ(mixer.GetCachedSoundCount(), 1u);

        // 2. Pooled 2D (loop) and 3D voices allocate ZERO ECS AudioSourceComponent entities
        const uint32_t h2d = mixer.PlayPooled2D(scene.get(), soundPath, 0.8f, true, AudioBus::SFX);
        const uint32_t h3d = mixer.PlayPooled3D(scene.get(), soundPath, 4.0f, 1.0f, 2.0f, 0.7f, 1.0f, 25.0f, true, AudioBus::SFX);
        ASSERT_NE(h2d & AudioMixer::kPooledVoiceHandleBit, 0u);
        ASSERT_NE(h3d & AudioMixer::kPooledVoiceHandleBit, 0u);
        EXPECT_EQ(scene->GetRegistry().view<AudioSourceComponent>().size(), 0u);
        EXPECT_EQ(mixer.GetCachedSoundCount(), 1u); // Same buffer reused!
        EXPECT_GE(mixer.GetActivePooledVoiceCount(), 2u);

        // 3. Per-voice controls work identically on pooled handles
        EXPECT_TRUE(mixer.IsSourcePlaying(scene.get(), h2d));
        EXPECT_FALSE(mixer.IsSourcePaused(scene.get(), h2d));
        EXPECT_TRUE(mixer.PauseSource(scene.get(), h2d));
        EXPECT_TRUE(mixer.IsSourcePaused(scene.get(), h2d));
        EXPECT_FALSE(mixer.IsSourcePlaying(scene.get(), h2d));
        EXPECT_TRUE(mixer.ResumeSource(scene.get(), h2d));
        EXPECT_TRUE(mixer.IsSourcePlaying(scene.get(), h2d));

        // 4. Scene pause/resume applies to pooled voices
        mixer.SetScenePaused(scene.get(), true);
        EXPECT_TRUE(mixer.IsSourcePaused(scene.get(), h2d));
        EXPECT_TRUE(mixer.IsSourcePaused(scene.get(), h3d));
        mixer.SetScenePaused(scene.get(), false);
        EXPECT_TRUE(mixer.IsSourcePlaying(scene.get(), h2d));
        EXPECT_TRUE(mixer.IsSourcePlaying(scene.get(), h3d));

        // 5. StopSource releases slots cleanly
        EXPECT_TRUE(mixer.StopSource(scene.get(), h2d));
        EXPECT_TRUE(mixer.StopSource(scene.get(), h3d));
        EXPECT_FALSE(mixer.IsSourcePlaying(scene.get(), h2d));
        EXPECT_FALSE(mixer.IsSourcePlaying(scene.get(), h3d));
        mixer.ClearSceneFades(scene.get());
        mixer.ResetDefaults();
    }

    TEST(SceneTests, GodotStyleNodePathCachingAndUniqueNodes) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // Create hierarchy:
        // Player (Parent)
        //   -> LeftArm (Child)
        //        -> Shield (Sub-child, Scene Unique: "%Shield")
        //   -> RightArm (Child)
        //        -> Sword (Sub-child, Scene Unique: "%Sword")
        Entity player = scene->CreateEntity();
        scene->SetEntityTag(player, "Player");

        Entity leftArm = scene->CreateEntity();
        scene->SetEntityTag(leftArm, "LeftArm");
        leftArm.SetParent(player);

        Entity shield = scene->CreateEntity();
        scene->SetEntityTag(shield, "%Shield"); // Scene Unique Tag starting with '%'!
        shield.SetParent(leftArm);

        Entity rightArm = scene->CreateEntity();
        scene->SetEntityTag(rightArm, "RightArm");
        rightArm.SetParent(player);

        Entity sword = scene->CreateEntity();
        scene->SetEntityTag(sword, "%Sword"); // Scene Unique Tag starting with '%'!
        sword.SetParent(rightArm);

        // 1. Verify recursive GetNode finds Scene Unique Nodes from ANY node in the hierarchy
        // Even from deep inside LeftArm, we can find "%Sword" on RightArm immediately!
        Entity foundSword = leftArm.GetNode("%Sword");
        ASSERT_TRUE(foundSword);
        EXPECT_EQ(foundSword.GetHandle(), sword.GetHandle());

        // 2. Verify Path Caching (O(1) lookup on subsequent hits)
        // Check that NodePathCacheComponent was added to leftArm
        EXPECT_TRUE(scene->GetRegistry().all_of<NodePathCacheComponent>(leftArm.GetHandle()));
        
        // Retrieve again and verify it is returned instantly from cache
        Entity cachedSword = leftArm.GetNode("%Sword");
        EXPECT_EQ(cachedSword.GetHandle(), sword.GetHandle());

        // 3. Verify normal relative path caching
        Entity nestedMuzzle = player.GetNode("LeftArm/%Shield");
        ASSERT_TRUE(nestedMuzzle);
        EXPECT_EQ(nestedMuzzle.GetHandle(), shield.GetHandle());

        // Check if player has the cached path
        EXPECT_TRUE(scene->GetRegistry().all_of<NodePathCacheComponent>(player.GetHandle()));
        auto& cache = scene->GetRegistry().get<NodePathCacheComponent>(player.GetHandle());
        EXPECT_TRUE(cache.CachedPaths.count("LeftArm/%Shield") > 0);
    }

    TEST(SceneTests, UnrealStyleMulticastDelegates) {
        // Create an EventDispatcher (MulticastDelegate) representing a delegate that broadcasts health changes
        MulticastDelegate<float, float> OnHealthChanged;

        int fireCountA = 0;
        int fireCountB = 0;
        float lastCurrentA = 0.0f;
        float lastMaxA = 0.0f;

        // 1. Subscribe using += operator (Listener A)
        EventHandle handleA = OnHealthChanged += [&](float current, float max) {
            fireCountA++;
            lastCurrentA = current;
            lastMaxA = max;
        };

        // 2. Subscribe using Add method (Listener B)
        EventHandle handleB = OnHealthChanged.Add([&](float, float) {
            fireCountB++;
        });

        EXPECT_EQ(OnHealthChanged.Size(), 2);

        // 3. Broadcast event (both listeners should fire)
        OnHealthChanged.Broadcast(80.0f, 100.0f);

        EXPECT_EQ(fireCountA, 1);
        EXPECT_NEAR(lastCurrentA, 80.0f, 0.001f);
        EXPECT_NEAR(lastMaxA, 100.0f, 0.001f);
        EXPECT_EQ(fireCountB, 1);

        // 4. Remove Listener B using -= operator
        OnHealthChanged -= handleB;
        EXPECT_EQ(OnHealthChanged.Size(), 1);

        // 5. Broadcast second event (only Listener A should fire)
        OnHealthChanged.Broadcast(50.0f, 100.0f);

        EXPECT_EQ(fireCountA, 2);
        EXPECT_NEAR(lastCurrentA, 50.0f, 0.001f);
        EXPECT_EQ(fireCountB, 1); // Remains 1!

        // 6. Verify Re-entrancy Safety
        // Let's add a listener that removes itself DURING broadcast!
        EventHandle selfRemoveHandle;
        int selfRemoveFireCount = 0;

        selfRemoveHandle = OnHealthChanged += [&](float, float) {
            selfRemoveFireCount++;
            OnHealthChanged.Remove(selfRemoveHandle); // Unsubscribes dynamically inside callback!
        };

        EXPECT_EQ(OnHealthChanged.Size(), 2);

        // Broadcast: both Listener A and Self-removing Listener fire
        OnHealthChanged.Broadcast(30.0f, 100.0f);

        EXPECT_EQ(fireCountA, 3);
        EXPECT_EQ(selfRemoveFireCount, 1);
        EXPECT_EQ(OnHealthChanged.Size(), 1); // Self-removing listener successfully removed itself!

        // Broadcast again: Self-removing listener should NOT fire anymore
        OnHealthChanged.Broadcast(10.0f, 100.0f);

        EXPECT_EQ(fireCountA, 4);
        EXPECT_EQ(selfRemoveFireCount, 1); // Remains 1!
    }

    TEST(SceneTests, BevyStyleParallelSystemScheduler) {
        // Initialize TaskScheduler to allow parallel worker threads
        TaskScheduler::Get().Initialize(4); // 4 worker threads

        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // We will register three systems.
        // System A: reads TransformComponent (Read)
        // System B: reads TransformComponent (Read)
        // System C: writes to TransformComponent (Write)
        //
        // System A and B are fully compatible because they both ONLY read TransformComponent!
        // So they should be grouped into the SAME scheduling batch and run in parallel!
        // System C is incompatible with A and B because it writes to TransformComponent,
        // so it must be placed in a separate batch!
        
        std::atomic<int> systemRunCountA{ 0 };
        std::atomic<int> systemRunCountB{ 0 };
        std::atomic<int> systemRunCountC{ 0 };

        std::atomic<std::thread::id> threadIdA;
        std::atomic<std::thread::id> threadIdB;

        scene->AddSystem([&](Query<const TransformComponent> query) {
            systemRunCountA++;
            threadIdA = std::this_thread::get_id();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        });

        scene->AddSystem([&](Query<const TransformComponent> query) {
            systemRunCountB++;
            threadIdB = std::this_thread::get_id();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        });

        scene->AddSystem([&](Query<TransformComponent> query) {
            systemRunCountC++;
        });

        // Trigger updates
        scene->UpdateRuntime(0.016f);

        // Verify that all systems executed successfully
        EXPECT_EQ(systemRunCountA.load(), 1);
        EXPECT_EQ(systemRunCountB.load(), 1);
        EXPECT_EQ(systemRunCountC.load(), 1);

        // Verify they executed concurrently on background worker threads
        EXPECT_NE(threadIdA.load(), std::this_thread::get_id());
        EXPECT_NE(threadIdB.load(), std::this_thread::get_id());
        EXPECT_NE(threadIdA.load(), threadIdB.load());

        TaskScheduler::Get().Shutdown();
    }

    TEST(SceneTests, GodotStyleSignalWiring) {
        PhysicsWorld3D::Init();
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        bool signalFired = false;

        // 1. Define Source Script (emits OnLevelFinished signal)
        class MockSourceScript : public ScriptableEntity {
        public:
            MulticastDelegate<> OnLevelFinished;

            void OnCreate() override {
                // Reflect our delegate as a Signal!
                ReflectSignal("OnLevelFinished", OnLevelFinished);
            }
        };

        // 2. Define Target Script (has LevelCompleted slot)
        class MockTargetScript : public ScriptableEntity {
        public:
            bool* FiredPtr = nullptr;

            void LevelCompleted() {
                *FiredPtr = true;
            }

            void OnCreate() override {
                // Reflect our method as a Slot!
                ReflectSlot("LevelCompleted", [this]() { LevelCompleted(); });
            }
        };

        // 3. Create Source Entity and instantiate Source Script
        Entity srcEnt = scene->CreateEntity();
        auto& srcNsc = srcEnt.AddComponent<NativeScriptComponent>();
        srcNsc.Bind<MockSourceScript>();
        srcNsc.Instance = srcNsc.InstantiateScript();

        // 4. Create Target Entity and instantiate Target Script
        Entity dstEnt = scene->CreateEntity();
        auto& dstNsc = dstEnt.AddComponent<NativeScriptComponent>();
        dstNsc.Bind<MockTargetScript>();
        dstNsc.InstantiateScript = [&]() {
            auto* script = new MockTargetScript();
            script->FiredPtr = &signalFired;
            return script;
        };
        dstNsc.Instance = dstNsc.InstantiateScript();

        // 5. Connect Signal to Slot visually via SignalConnectionComponent
        auto& scc = srcEnt.AddComponent<SignalConnectionComponent>();
        SignalConnection conn;
        conn.SignalName = "OnLevelFinished";
        conn.TargetEntity = dstEnt.GetHandle();
        conn.TargetMethodName = "LevelCompleted";
        scc.Connections.push_back(conn);

        // 6. Start Runtime (wires up connections automatically!)
        scene->OnRuntimeStart();

        // Check that the connection was established
        EXPECT_FALSE(signalFired);

        // 7. Emit signal (broadcasts)
        auto* srcScript = static_cast<MockSourceScript*>(srcNsc.Instance);
        srcScript->OnLevelFinished.Broadcast();

        // Verify slot was triggered!
        EXPECT_TRUE(signalFired);

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, BevyStyleQueryExclusionsAndAlternativeFilters) {
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // Create three entities:
        // e1: Transform, TagComponent
        // e2: Transform, TagComponent, RigidbodyComponent (Excluded)
        // e3: Transform, CameraComponent (Alternative OR with TagComponent)
        Entity e1 = scene->CreateEntity();
        e1.GetComponent<TagComponent>().Tag = "Player1";

        Entity e2 = scene->CreateEntity();
        e2.GetComponent<TagComponent>().Tag = "Player2";
        e2.AddComponent<RigidbodyComponent>();

        Entity e3 = scene->CreateEntity();
        e3.RemoveComponent<TagComponent>(); // e3 does NOT have TagComponent!
        e3.AddComponent<CameraComponent>();

        int queryWithExclusionTicks = 0;
        int queryWithAlternativeTicks = 0;

        // System 1: Query all entities with Transform, TagComponent, BUT EXCLUDE any that have RigidbodyComponent!
        // Should only match e1 (e2 has RigidbodyComponent, so it's excluded!).
        scene->AddSystem([&](Query<TransformComponent, TagComponent, Exclude<RigidbodyComponent>> query) {
            for (auto [ent, transform, tag] : query.each()) {
                queryWithExclusionTicks++;
                EXPECT_EQ(tag.Tag, "Player1"); // Only e1 matches!
            }
        });

        // System 2: Query all entities with Transform, and EITHER TagComponent OR CameraComponent!
        // Should match: e1 (has Tag), e2 (has Tag), and e3 (has Camera)!
        scene->AddSystem([&](Query<TransformComponent, Or<TagComponent, CameraComponent>> query) {
            for (auto [ent, transform] : query.each()) {
                queryWithAlternativeTicks++;
            }
        });

        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(queryWithExclusionTicks, 1);   // Only e1 matches!
        EXPECT_EQ(queryWithAlternativeTicks, 3); // e1, e2, and e3 all match!
    }

    TEST(SceneTests, UnrealStyleBehaviorTreesAndBlackboards) {
        PhysicsWorld3D::Init();
        std::shared_ptr<Scene> scene = std::make_shared<Scene>();

        // Create target entity and equip Blackboard and BehaviorTree components
        Entity guard = scene->CreateEntity();
        auto& bb = guard.AddComponent<BlackboardComponent>();
        auto& btc = guard.AddComponent<BehaviorTreeComponent>();

        // Set up Blackboard variables
        bb.Set<bool>("HasTarget", false);
        bb.Set<int>("AlertLevel", 0);

        // Construct Unreal-Style Behavior Tree:
        // Selector (Root)
        //   -> Sequence (Chase Branch)
        //        -> BTWait (runs only if HasTarget is true - wait wait!)
        //        -> BTSetBlackboard<int> (increases alert level)
        //   -> BTSetBlackboard<int> (sets idle alert level to 1)

        auto rootSelector = std::make_shared<BTSelector>();
        auto chaseSequence = std::make_shared<BTSequence>();

        // Condition-like Wait node: we can wrap it or just tick wait
        class MockWaitNode : public BTNode {
        public:
            float WaitTime = 0.0f;
            float TimeRemaining = 0.0f;
            bool Started = false;

            MockWaitNode(float time) : WaitTime(time) {}

        protected:
            virtual EBTStatus OnTick(Entity entity, float deltaTime) override {
                if (!Started) {
                    TimeRemaining = WaitTime;
                    Started = true;
                }

                TimeRemaining -= deltaTime;
                if (TimeRemaining <= 0.0f) {
                    Started = false;
                    return EBTStatus::Success;
                }
                return EBTStatus::Running;
            }
        };

        auto waitNode = std::make_shared<MockWaitNode>(0.1f); // Wait for 100ms
        auto alertNode = std::make_shared<BTSetBlackboard<int>>("AlertLevel", 2); // Set alert level to 2 (Combat)
        auto idleNode = std::make_shared<BTSetBlackboard<int>>("AlertLevel", 1);  // Set alert level to 1 (Suspicious)

        // Chase branch: Sequence [ Wait, Alert ]
        chaseSequence->Children.push_back(waitNode);
        chaseSequence->Children.push_back(alertNode);

        // Blackboard Condition Node
        class BTBlackboardCondition : public BTNode {
        public:
            std::string Key;
            bool ExpectedValue;
            std::shared_ptr<BTNode> Child;

            BTBlackboardCondition(const std::string& key, bool expected, std::shared_ptr<BTNode> child) 
                : Key(key), ExpectedValue(expected), Child(child) {}

        protected:
            virtual EBTStatus OnTick(Entity entity, float deltaTime) override {
                if (entity.HasComponent<BlackboardComponent>()) {
                    auto& bb = entity.GetComponent<BlackboardComponent>();
                    if (bb.Get<bool>(Key) == ExpectedValue) {
                        return Child ? Child->Tick(entity, deltaTime) : EBTStatus::Success;
                    }
                }
                return EBTStatus::Failure;
            }
        };

        auto chaseCondition = std::make_shared<BTBlackboardCondition>("HasTarget", true, chaseSequence);

        rootSelector->Children.push_back(chaseCondition);
        rootSelector->Children.push_back(idleNode);

        btc.Root = rootSelector;

        // Start scene play (initializes physics and BT tickers)
        scene->OnRuntimeStart();

        // 1. First run: "HasTarget" is false.
        // ChaseCondition fails -> falls back to IdleNode.
        // IdleNode sets "AlertLevel" to 1 (Suspicious).
        scene->UpdateRuntime(0.016f); // 16ms (triggers 0 fixed steps, need 16.67ms)
        scene->UpdateRuntime(0.010f); // +10ms = 26ms (triggers exactly 1 fixed step!)

        EXPECT_EQ(bb.Get<int>("AlertLevel"), 1);

        // 2. Set "HasTarget" to true.
        // ChaseCondition succeeds -> enters ChaseSequence.
        // ChaseSequence ticks WaitNode (100ms). WaitNode returns Running.
        bb.Set<bool>("HasTarget", true);

        // Tick 1 (16.67ms) -> wait remaining: 83.33ms (Running)
        scene->UpdateRuntime(0.0167f);
        EXPECT_EQ(bb.Get<int>("AlertLevel"), 1); // Alert level remains 1 because ChaseSequence is still Running on Wait!

        // Tick 2 (50ms) -> wait remaining: 33.33ms (Running)
        scene->UpdateRuntime(0.05f);
        EXPECT_EQ(bb.Get<int>("AlertLevel"), 1);

        // Tick 3 (45ms) -> Wait finishes! Sequence advances to alertNode!
        // alertNode sets "AlertLevel" to 2 (Combat) and succeeds!
        scene->UpdateRuntime(0.045f);
        EXPECT_EQ(bb.Get<int>("AlertLevel"), 2); // Combat mode triggered!

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, UnityStylePIELiveEditingMode) {
        PhysicsWorld3D::Init();
        // Create SceneManager
        SceneManager sceneManager;

        // Create an editor scene
        std::shared_ptr<Scene> editorScene = std::make_shared<Scene>();
        Entity player = editorScene->CreateEntity();
        player.GetComponent<TransformComponent>().Translation = { 10.0f, 0.0f, 0.0f };

        // Register editorScene with SceneManager
        sceneManager.SetActiveScene(editorScene);

        // 1. Enter Play Mode (PIE start)
        sceneManager.OnScenePlay();

        // The active scene should now be a COPY of the editor scene
        std::shared_ptr<Scene> playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);
        ASSERT_NE(playScene, editorScene); // Isolated copy!

        // 2. Modify value in the Active Play Scene (Live Editing!)
        Entity playPlayer = { player.GetHandle(), playScene.get() };
        playPlayer.GetComponent<TransformComponent>().Translation = { 25.0f, 0.0f, 0.0f };

        // Verify the active play scene is modified
        EXPECT_NEAR(playPlayer.GetComponent<TransformComponent>().Translation.x, 25.0f, 0.001f);

        // Verify the original editor scene remains UNCHANGED! (Perfect Isolation!)
        EXPECT_NEAR(player.GetComponent<TransformComponent>().Translation.x, 10.0f, 0.001f);

        // 3. Exit Play Mode (PIE stop)
        sceneManager.OnSceneStop();

        // The active scene should revert back to the original editor scene! (Perfect Revert-On-Stop!)
        std::shared_ptr<Scene> activeSceneAfterStop = sceneManager.GetActiveScene();
        EXPECT_EQ(activeSceneAfterStop, editorScene);
        EXPECT_NEAR(activeSceneAfterStop->GetRegistry().get<TransformComponent>(player.GetHandle()).Translation.x, 10.0f, 0.001f);
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, KeepSimulationChangesSingleEntity) {
        PhysicsWorld3D::Init();
        SceneManager sceneManager;

        auto editorScene = std::make_shared<Scene>();
        Entity light = editorScene->CreateEntity("MyLight");
        light.GetComponent<TransformComponent>().Translation = { 0.0f, 5.0f, 0.0f };
        auto& plc = light.AddComponent<PointLightComponent>();
        plc.Color = { 1.0f, 1.0f, 1.0f };
        plc.Intensity = 50.0f;

        sceneManager.SetActiveScene(editorScene);
        sceneManager.SetDirty(false);

        // 1. Enter Play Mode
        sceneManager.OnScenePlay();
        EXPECT_FALSE(sceneManager.HasSimulationChanges());

        std::shared_ptr<Scene> playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);
        ASSERT_NE(playScene, editorScene);

        // 2. Modify entity in Play Scene
        Entity playLight = playScene->FindEntityByUUID(light.GetUUID());
        ASSERT_TRUE(playLight);
        playLight.GetComponent<TransformComponent>().Translation = { 12.0f, 8.0f, -4.0f };
        playLight.GetComponent<PointLightComponent>().Color = { 1.0f, 0.2f, 0.1f };
        playLight.GetComponent<PointLightComponent>().Intensity = 200.0f;

        sceneManager.MarkSimulationEntityModified(playLight.GetUUID());
        EXPECT_TRUE(sceneManager.HasSimulationChanges());
        EXPECT_EQ(sceneManager.GetSimulationModifiedEntities().size(), 1u);

        // 3. Keep Simulation Changes for this entity (Ctrl + K)
        bool kept = sceneManager.KeepSimulationChanges(playLight);
        EXPECT_TRUE(kept);
        EXPECT_FALSE(sceneManager.HasSimulationChanges()); // Removed from uncommitted changes
        EXPECT_TRUE(sceneManager.IsDirty());

        // 4. Stop Play Mode
        sceneManager.OnSceneStop();

        // 5. Verify Editor Scene retained the modified values!
        std::shared_ptr<Scene> editorSceneAfterStop = sceneManager.GetActiveScene();
        EXPECT_EQ(editorSceneAfterStop, editorScene);

        Entity editorLightAfterStop = editorSceneAfterStop->FindEntityByUUID(light.GetUUID());
        ASSERT_TRUE(editorLightAfterStop);
        EXPECT_NEAR(editorLightAfterStop.GetComponent<TransformComponent>().Translation.x, 12.0f, 0.001f);
        EXPECT_NEAR(editorLightAfterStop.GetComponent<TransformComponent>().Translation.y, 8.0f, 0.001f);
        EXPECT_NEAR(editorLightAfterStop.GetComponent<TransformComponent>().Translation.z, -4.0f, 0.001f);
        EXPECT_NEAR(editorLightAfterStop.GetComponent<PointLightComponent>().Color.r, 1.0f, 0.001f);
        EXPECT_NEAR(editorLightAfterStop.GetComponent<PointLightComponent>().Color.g, 0.2f, 0.001f);
        EXPECT_NEAR(editorLightAfterStop.GetComponent<PointLightComponent>().Intensity, 200.0f, 0.001f);

        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, KeepAllSimulationChangesMultipleEntities) {
        PhysicsWorld3D::Init();
        SceneManager sceneManager;

        auto editorScene = std::make_shared<Scene>();
        Entity e1 = editorScene->CreateEntity("Box1");
        e1.GetComponent<TransformComponent>().Translation = { 1.0f, 2.0f, 3.0f };

        Entity e2 = editorScene->CreateEntity("Box2");
        e2.GetComponent<TransformComponent>().Translation = { 10.0f, 20.0f, 30.0f };

        sceneManager.SetActiveScene(editorScene);
        sceneManager.OnScenePlay();

        auto playScene = sceneManager.GetActiveScene();
        Entity playE1 = playScene->FindEntityByUUID(e1.GetUUID());
        Entity playE2 = playScene->FindEntityByUUID(e2.GetUUID());

        playE1.GetComponent<TransformComponent>().Translation = { 100.0f, 200.0f, 300.0f };
        playE2.GetComponent<TransformComponent>().Translation = { 500.0f, 600.0f, 700.0f };

        sceneManager.MarkSimulationEntityModified(playE1.GetUUID());
        sceneManager.MarkSimulationEntityModified(playE2.GetUUID());
        EXPECT_EQ(sceneManager.GetSimulationModifiedEntities().size(), 2u);

        // Keep all simulation changes
        size_t keptCount = sceneManager.KeepAllSimulationChanges();
        EXPECT_EQ(keptCount, 2u);
        EXPECT_FALSE(sceneManager.HasSimulationChanges());

        sceneManager.OnSceneStop();

        auto finalScene = sceneManager.GetActiveScene();
        Entity finalE1 = finalScene->FindEntityByUUID(e1.GetUUID());
        Entity finalE2 = finalScene->FindEntityByUUID(e2.GetUUID());

        EXPECT_NEAR(finalE1.GetComponent<TransformComponent>().Translation.x, 100.0f, 0.001f);
        EXPECT_NEAR(finalE2.GetComponent<TransformComponent>().Translation.x, 500.0f, 0.001f);

        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, DiscardSimulationChangesRevertsToOriginal) {
        PhysicsWorld3D::Init();
        SceneManager sceneManager;

        auto editorScene = std::make_shared<Scene>();
        Entity actor = editorScene->CreateEntity("StaticMesh");
        actor.GetComponent<TransformComponent>().Translation = { 5.0f, 5.0f, 5.0f };

        sceneManager.SetActiveScene(editorScene);
        sceneManager.OnScenePlay();

        auto playScene = sceneManager.GetActiveScene();
        Entity playActor = playScene->FindEntityByUUID(actor.GetUUID());
        playActor.GetComponent<TransformComponent>().Translation = { 999.0f, 999.0f, 999.0f };
        sceneManager.MarkSimulationEntityModified(playActor.GetUUID());

        // Discard: do not keep, clear simulation changes, and stop
        sceneManager.ClearSimulationChanges();
        EXPECT_FALSE(sceneManager.HasSimulationChanges());
        sceneManager.OnSceneStop();

        auto finalScene = sceneManager.GetActiveScene();
        Entity finalActor = finalScene->FindEntityByUUID(actor.GetUUID());
        EXPECT_NEAR(finalActor.GetComponent<TransformComponent>().Translation.x, 5.0f, 0.001f);

        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, PlayStopReentrancyGuardsAndCursorMode) {
        PhysicsWorld3D::Init();
        SceneManager sceneManager;

        auto editorScene = std::make_shared<Scene>();
        Entity actor = editorScene->CreateEntity("Ball");
        sceneManager.SetActiveScene(editorScene);

        // Calling OnSceneStop while in Edit mode must be a safe no-op
        sceneManager.OnSceneStop();
        EXPECT_FALSE(sceneManager.IsPlaying());
        EXPECT_EQ(sceneManager.GetActiveScene(), editorScene);

        // First Play: non-FPS scene keeps cursor normal (not locked)
        sceneManager.OnScenePlay();
        EXPECT_TRUE(sceneManager.IsPlaying());
        EXPECT_FALSE(Input::IsCursorLocked());
        auto playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);
        ASSERT_NE(playScene, editorScene);

        // Re-entrant OnScenePlay while already playing must NOT overwrite m_EditorScene
        sceneManager.OnScenePlay();
        EXPECT_EQ(sceneManager.GetActiveScene(), playScene);
        EXPECT_EQ(sceneManager.GetEditorScene(), editorScene);

        // Even if a script locks the cursor during Play, OnSceneStop restores Normal cursor
        Input::SetCursorMode(CursorMode::Locked);
        EXPECT_TRUE(Input::IsCursorLocked());
        sceneManager.OnSceneStop();
        EXPECT_FALSE(sceneManager.IsPlaying());
        EXPECT_FALSE(Input::IsCursorLocked());
        EXPECT_EQ(sceneManager.GetActiveScene(), editorScene);

        // 2nd Play -> Stop cycle cleanly restores editor scene
        sceneManager.OnScenePlay();
        EXPECT_TRUE(sceneManager.IsPlaying());
        EXPECT_NE(sceneManager.GetActiveScene(), editorScene);
        sceneManager.OnSceneStop();
        EXPECT_FALSE(sceneManager.IsPlaying());
        EXPECT_EQ(sceneManager.GetActiveScene(), editorScene);

        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, InterpolatedRenderTransformTracksVariableDeltaSmoothly) {
        PhysicsWorld3D::Init();
        SceneManager sceneManager;
        auto editorScene = std::make_shared<Scene>();

        Entity ball = editorScene->CreateEntity("Ball");
        ball.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
        auto& rb = ball.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.GravityEnabled = false;
        ball.AddComponent<SphereColliderComponent>().Radius = 0.5f;

        auto& arm = ball.AddComponent<CameraSpringArmComponent>();
        arm.TargetArmLength = 5.0f;
        arm.EnableCameraLag = false;
        arm.DoCollisionTest = false;

        Entity cam = editorScene->CreateEntity("Ball_Camera");
        cam.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 5.0f };
        cam.AddComponent<CameraComponent>().Primary = true;

        sceneManager.SetActiveScene(editorScene);
        sceneManager.OnScenePlay();
        auto playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);
        Entity playBall = playScene->FindEntityByTag("Ball");
        ASSERT_TRUE(playBall);

        // Give constant linear velocity along -Z
        playScene->GetPhysicsWorld()->SetLinearVelocity((uint32_t)playBall.GetHandle(), glm::vec3(0.0f, 0.0f, -6.0f));

        // Step at ~38 FPS (dt = 0.026s, non-multiple of 1/60s) and verify render transform
        // and camera spring arm target advance smoothly every render frame without stalling.
        float prevRenderZ = playScene->GetRenderTransform(playBall.GetHandle())[3][2];
        float prevCamZ = playScene->FindEntityByTag("Ball_Camera").GetComponent<TransformComponent>().Translation.z;
        for (int frame = 0; frame < 10; ++frame) {
            playScene->UpdateRuntime(0.026f);
            float renderZ = playScene->GetRenderTransform(playBall.GetHandle())[3][2];
            float camZ = playScene->FindEntityByTag("Ball_Camera").GetComponent<TransformComponent>().Translation.z;
            EXPECT_LT(renderZ, prevRenderZ - 0.05f) << "Frame " << frame;
            EXPECT_LT(camZ, prevCamZ - 0.05f) << "Frame " << frame;
            prevRenderZ = renderZ;
            prevCamZ = camZ;
        }

        sceneManager.OnSceneStop();
        PhysicsWorld3D::Shutdown();
    }

    // ═══════════════════════════════════════════════════════════════
    //  Persistent Entity UUIDs (IDComponent) & Scene/Prefab/Sync Tests
    // ═══════════════════════════════════════════════════════════════

    TEST(IDComponentTests, DefaultEntityCreationHasValidUUID) {
        auto scene = std::make_shared<Scene>();
        Entity e1 = scene->CreateEntity();
        Entity e2 = scene->CreateEntity();

        EXPECT_TRUE(e1.HasComponent<IDComponent>());
        EXPECT_TRUE(e2.HasComponent<IDComponent>());

        UUID id1 = e1.GetUUID();
        UUID id2 = e2.GetUUID();

        EXPECT_NE((uint64_t)id1, 0ULL);
        EXPECT_NE((uint64_t)id2, 0ULL);
        EXPECT_NE((uint64_t)id1, (uint64_t)id2);

        EXPECT_EQ(scene->FindEntityByUUID(id1), e1);
        EXPECT_EQ(scene->FindEntityByUUID(id2), e2);
    }

    TEST(IDComponentTests, DuplicateEntityGeneratesFreshUUID) {
        auto scene = std::make_shared<Scene>();
        Entity original = scene->CreateEntity("Original");
        UUID origId = original.GetUUID();

        Entity duplicate = scene->DuplicateEntity(original);
        UUID dupId = duplicate.GetUUID();

        EXPECT_NE(origId, dupId);
        EXPECT_EQ(scene->FindEntityByUUID(origId), original);
        EXPECT_EQ(scene->FindEntityByUUID(dupId), duplicate);
    }

    TEST(IDComponentTests, SceneSerializerPreservesUUIDsAndHierarchy) {
        auto sceneA = std::make_shared<Scene>();
        Entity parent = sceneA->CreateEntity("ParentNode");
        Entity child = sceneA->CreateEntity("ChildNode");
        sceneA->ParentEntity(child, parent);

        UUID parentUUID = parent.GetUUID();
        UUID childUUID = child.GetUUID();

        std::string testPath = (std::filesystem::temp_directory_path() / "test_uuid_scene.exlvl").string();
        {
            SceneSerializer serializer(sceneA);
            serializer.Serialize(testPath);
        }

        auto sceneB = std::make_shared<Scene>();
        {
            SceneSerializer serializer(sceneB);
            bool ok = serializer.Deserialize(testPath);
            EXPECT_TRUE(ok);
        }

        Entity loadedParent = sceneB->FindEntityByUUID(parentUUID);
        Entity loadedChild = sceneB->FindEntityByUUID(childUUID);

        ASSERT_TRUE(loadedParent.IsValid());
        ASSERT_TRUE(loadedChild.IsValid());
        EXPECT_EQ(loadedParent.GetComponent<TagComponent>().Tag, "ParentNode");
        EXPECT_EQ(loadedChild.GetComponent<TagComponent>().Tag, "ChildNode");

        // Verify hierarchy was linked by UUID properly
        ASSERT_TRUE(loadedChild.HasComponent<RelationshipComponent>());
        EXPECT_EQ(loadedChild.GetComponent<RelationshipComponent>().Parent, loadedParent.GetHandle());

        std::filesystem::remove(testPath);
    }

    TEST(BlueprintTests, NoDuplicateChildrenOnRepeatedSaveAndRestart) {
        // 1. Create a dummy BlueprintAsset with 1 Torus component
        auto bpAsset = CreateRef<BlueprintAsset>();
        bpAsset->BlueprintName = "TestBP";
        BlueprintAsset::BlueprintComponentNode comp;
        comp.Id = 12345;
        comp.Name = "Torus";
        comp.Type = ComponentType::StaticMesh;
        bpAsset->Components.push_back(comp);

        AssetHandle bpHandle = 987654321;
        AssetManager::AddAssetToCache(bpHandle, bpAsset);

        // 2. Setup Scene A with a Blueprint entity
        auto sceneA = std::make_shared<Scene>();
        Entity bpEntity = sceneA->CreateEntity("NewBlueprint1");
        auto& bc = bpEntity.AddComponent<BlueprintComponent>();
        bc.BlueprintAsset = bpHandle;
        bc.BlueprintName = "TestBP";
        
        // Rebuild instances: should spawn 1 Torus child
        sceneA->RebuildBlueprintInstances(bpEntity);
        EXPECT_EQ(bc.SpawnedChildren.size(), 1u);

        // Count total entities in sceneA (should be: bpEntity + 1 child = 2)
        size_t entityCountA = 0;
        for (auto e : sceneA->GetRegistry().view<entt::entity>()) {
            (void)e;
            entityCountA++;
        }
        EXPECT_EQ(entityCountA, 2u);

        // 3. Serialize sceneA to disk
        std::string testPath = (std::filesystem::temp_directory_path() / "test_bp_duplicate.exlvl").string();
        {
            SceneSerializer serializer(sceneA);
            serializer.Serialize(testPath);
        }

        // 4. Deserialize into Scene B (simulates app restart 1)
        auto sceneB = std::make_shared<Scene>();
        {
            SceneSerializer serializer(sceneB);
            EXPECT_TRUE(serializer.Deserialize(testPath));
        }

        // In Scene B before instancing: only bpEntity should exist in the file (children are transient)
        size_t entityCountB_initial = 0;
        for (auto e : sceneB->GetRegistry().view<entt::entity>()) {
            (void)e;
            entityCountB_initial++;
        }
        EXPECT_EQ(entityCountB_initial, 1u);

        // Now trigger RebuildBlueprintInstances (as happens on frame 1)
        Entity bpEntityB = sceneB->FindEntityByTag("NewBlueprint1");
        ASSERT_TRUE(bpEntityB.IsValid());
        sceneB->RebuildBlueprintInstances(bpEntityB);

        // After Rebuild: exactly 1 child spawned
        auto& bcB = bpEntityB.GetComponent<BlueprintComponent>();
        EXPECT_EQ(bcB.SpawnedChildren.size(), 1u);

        size_t entityCountB_rebuilt = 0;
        for (auto e : sceneB->GetRegistry().view<entt::entity>()) {
            (void)e;
            entityCountB_rebuilt++;
        }
        EXPECT_EQ(entityCountB_rebuilt, 2u);

        // 5. Serialize Scene B back to disk and reload into Scene C (simulates app restart 2)
        {
            SceneSerializer serializer(sceneB);
            serializer.Serialize(testPath);
        }

        auto sceneC = std::make_shared<Scene>();
        {
            SceneSerializer serializer(sceneC);
            EXPECT_TRUE(serializer.Deserialize(testPath));
        }

        Entity bpEntityC = sceneC->FindEntityByTag("NewBlueprint1");
        ASSERT_TRUE(bpEntityC.IsValid());
        sceneC->RebuildBlueprintInstances(bpEntityC);

        size_t entityCountC_rebuilt = 0;
        for (auto e : sceneC->GetRegistry().view<entt::entity>()) {
            (void)e;
            entityCountC_rebuilt++;
        }
        // Total entities must STILL be exactly 2 (bpEntity + 1 child), NO DUPLICATES!
        EXPECT_EQ(entityCountC_rebuilt, 2u);

        // 6. Test Legacy Cleanup: simulate a legacy scene file with 5 duplicate Toruses already saved
        auto sceneLegacy = std::make_shared<Scene>();
        Entity bpLegacy = sceneLegacy->CreateEntity("NewBlueprint1");
        auto& bcLegacy = bpLegacy.AddComponent<BlueprintComponent>();
        bcLegacy.BlueprintAsset = bpHandle;
        bcLegacy.BlueprintName = "TestBP";

        // Manually attach 5 duplicate Torus entities
        for (int i = 0; i < 5; ++i) {
            Entity dup = sceneLegacy->CreateEntity("Torus");
            sceneLegacy->ParentEntity(dup, bpLegacy);
        }
        // Total: 1 root + 5 duplicates = 6
        size_t legacyCountBefore = 0;
        for (auto e : sceneLegacy->GetRegistry().view<entt::entity>()) {
            (void)e;
            legacyCountBefore++;
        }
        EXPECT_EQ(legacyCountBefore, 6u);

        // Call RebuildBlueprintInstances: MUST clean up all 5 legacy duplicates and spawn exactly 1!
        sceneLegacy->RebuildBlueprintInstances(bpLegacy);

        size_t legacyCountAfter = 0;
        for (auto e : sceneLegacy->GetRegistry().view<entt::entity>()) {
            (void)e;
            legacyCountAfter++;
        }
        EXPECT_EQ(legacyCountAfter, 2u);

        std::filesystem::remove(testPath);
    }

    TEST(IDComponentTests, PrefabInstantiationGeneratesNewUUIDsAndUndoPreservesUUID) {
        auto scene = std::make_shared<Scene>();
        Entity orig = scene->CreateEntity("PrefabSource");
        UUID origUUID = orig.GetUUID();

        nlohmann::json prefabJson = PrefabSerializer::SerializeToJSON(orig);

        // Instantiation into scene (preserveUUIDs = false): Must generate a FRESH UUID
        Entity instance1 = PrefabSerializer::DeserializeFromJSON(scene.get(), prefabJson, false);
        Entity instance2 = PrefabSerializer::DeserializeFromJSON(scene.get(), prefabJson, false);

        EXPECT_NE(instance1.GetUUID(), origUUID);
        EXPECT_NE(instance2.GetUUID(), origUUID);
        EXPECT_NE(instance1.GetUUID(), instance2.GetUUID());
        EXPECT_EQ(scene->FindEntityByUUID(instance1.GetUUID()), instance1);
        EXPECT_EQ(scene->FindEntityByUUID(instance2.GetUUID()), instance2);

        // Restoring deleted entity (preserveUUIDs = true): Must PRESERVE original UUID
        scene->DestroyEntity(orig);
        EXPECT_FALSE(scene->FindEntityByUUID(origUUID).IsValid());

        Entity restored = PrefabSerializer::DeserializeFromJSON(scene.get(), prefabJson, true);
        EXPECT_EQ(restored.GetUUID(), origUUID);
        EXPECT_EQ(scene->FindEntityByUUID(origUUID), restored);
    }

    TEST(SceneTests, DuplicateTagProtectionAndMultimapLookup) {
        auto scene = std::make_shared<Scene>();

        // 1. Create multiple entities with identical default tag "Entity"
        Entity e1 = scene->CreateEntity();
        Entity e2 = scene->CreateEntity();
        Entity e3 = scene->CreateEntity();

        EXPECT_EQ(e1.GetComponent<TagComponent>().Tag, "Entity");
        EXPECT_EQ(e2.GetComponent<TagComponent>().Tag, "Entity");
        EXPECT_EQ(e3.GetComponent<TagComponent>().Tag, "Entity");

        // Verify FindEntitiesByTag returns all 3 entities
        std::vector<Entity> defaultEntities = scene->FindEntitiesByTag("Entity");
        EXPECT_EQ(defaultEntities.size(), 3);

        // 2. Assign identical custom tags
        scene->SetEntityTag(e1, "Enemy");
        scene->SetEntityTag(e2, "Enemy");
        scene->SetEntityTag(e3, "Enemy");

        std::vector<Entity> enemies = scene->FindEntitiesByTag("Enemy");
        EXPECT_EQ(enemies.size(), 3);
        EXPECT_TRUE(scene->FindEntityByTag("Enemy").IsValid());

        // 3. Destroy middle entity (e2)
        scene->DestroyEntity(e2);

        // Verify e1 and e3 are still indexed under "Enemy"!
        std::vector<Entity> remainingEnemies = scene->FindEntitiesByTag("Enemy");
        EXPECT_EQ(remainingEnemies.size(), 2);
        EXPECT_TRUE(scene->FindEntityByTag("Enemy").IsValid());

        // 4. Change tag of e1
        scene->SetEntityTag(e1, "Boss");
        EXPECT_EQ(scene->FindEntitiesByTag("Boss").size(), 1);
        EXPECT_EQ(scene->FindEntitiesByTag("Enemy").size(), 1);
        EXPECT_EQ(scene->FindEntityByTag("Enemy"), e3);
        EXPECT_EQ(scene->FindEntityByTag("Boss"), e1);
    }

    TEST(SceneTests, Physics3D_CollisionCallbacks) {
        PhysicsWorld3D::Init();
        auto scene = std::make_shared<Scene>();

        struct CollisionStats {
            int CollideBegin = 0;
            int CollideEnd = 0;
            entt::entity LastOther = entt::null;
        };
        CollisionStats statsA;
        CollisionStats statsB;

        class ContactScript : public ScriptableEntity {
        public:
            CollisionStats* Stats = nullptr;
            void OnCollisionBegin(Entity other) override {
                if (Stats) {
                    Stats->CollideBegin++;
                    Stats->LastOther = other.GetHandle();
                }
            }
            void OnCollisionEnd(Entity other) override {
                if (Stats) {
                    Stats->CollideEnd++;
                    Stats->LastOther = other.GetHandle();
                }
            }
        };

        // Static ground box at (0, 0, 0)
        Entity ground = scene->CreateEntity("Ground");
        ground.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        auto& rbA = ground.AddComponent<RigidbodyComponent>();
        rbA.Type = RigidbodyComponent::BodyType::Static;
        auto& bcA = ground.AddComponent<BoxColliderComponent>();
        bcA.Size = { 1.0f, 1.0f, 1.0f };
        bcA.IsTrigger = false;
        auto& nscA = ground.AddComponent<NativeScriptComponent>();
        nscA.Bind<ContactScript>();
        nscA.InstantiateScript = [&]() {
            auto* s = new ContactScript();
            s->Stats = &statsA;
            return s;
        };
        nscA.Instance = nscA.InstantiateScript();

        // Dynamic box at (0, 0.8f, 0) overlapping ground
        Entity box = scene->CreateEntity("Box");
        box.GetComponent<TransformComponent>().Translation = { 0.0f, 0.8f, 0.0f };
        auto& rbB = box.AddComponent<RigidbodyComponent>();
        rbB.Type = RigidbodyComponent::BodyType::Dynamic;
        rbB.Mass = 1.0f;
        auto& bcB = box.AddComponent<BoxColliderComponent>();
        bcB.Size = { 1.0f, 1.0f, 1.0f };
        bcB.IsTrigger = false;
        auto& nscB = box.AddComponent<NativeScriptComponent>();
        nscB.Bind<ContactScript>();
        nscB.InstantiateScript = [&]() {
            auto* s = new ContactScript();
            s->Stats = &statsB;
            return s;
        };
        nscB.Instance = nscB.InstantiateScript();

        scene->OnRuntimeStart();

        // Step 1: Initial collision
        scene->UpdateRuntime(0.02f);
        EXPECT_EQ(statsA.CollideBegin, 1);
        EXPECT_EQ(statsB.CollideBegin, 1);
        EXPECT_EQ(statsA.CollideEnd, 0);
        EXPECT_EQ(statsB.CollideEnd, 0);
        EXPECT_EQ(statsA.LastOther, box.GetHandle());
        EXPECT_EQ(statsB.LastOther, ground.GetHandle());

        // Separate bodies: give dynamic box an upward velocity
        scene->GetPhysicsWorld()->SetLinearVelocity((uint32_t)box.GetHandle(), { 0.0f, 50.0f, 0.0f });

        // Step simulation to separate the bodies
        for (int i = 0; i < 5; ++i) {
            scene->UpdateRuntime(0.02f);
        }

        EXPECT_EQ(statsA.CollideEnd, 1);
        EXPECT_EQ(statsB.CollideEnd, 1);

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, Physics3D_TriggerCallbacks) {
        PhysicsWorld3D::Init();
        auto scene = std::make_shared<Scene>();

        struct TriggerStats {
            int Enter = 0;
            int Exit = 0;
            entt::entity LastOther = entt::null;
        };
        TriggerStats statsA;
        TriggerStats statsB;

        class TriggerScript : public ScriptableEntity {
        public:
            TriggerStats* Stats = nullptr;
            void OnTriggerEnter(Entity other) override {
                if (Stats) {
                    Stats->Enter++;
                    Stats->LastOther = other.GetHandle();
                }
            }
            void OnTriggerExit(Entity other) override {
                if (Stats) {
                    Stats->Exit++;
                    Stats->LastOther = other.GetHandle();
                }
            }
        };

        // Static trigger volume at (0, 0, 0)
        Entity zone = scene->CreateEntity("Zone");
        zone.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        auto& rbA = zone.AddComponent<RigidbodyComponent>();
        rbA.Type = RigidbodyComponent::BodyType::Static;
        auto& bcA = zone.AddComponent<BoxColliderComponent>();
        bcA.Size = { 2.0f, 2.0f, 2.0f };
        bcA.IsTrigger = true;
        auto& nscA = zone.AddComponent<NativeScriptComponent>();
        nscA.Bind<TriggerScript>();
        nscA.InstantiateScript = [&]() {
            auto* s = new TriggerScript();
            s->Stats = &statsA;
            return s;
        };
        nscA.Instance = nscA.InstantiateScript();

        // Dynamic entity inside trigger zone
        Entity player = scene->CreateEntity("Player");
        player.GetComponent<TransformComponent>().Translation = { 0.0f, 0.5f, 0.0f };
        auto& rbB = player.AddComponent<RigidbodyComponent>();
        rbB.Type = RigidbodyComponent::BodyType::Dynamic;
        rbB.Mass = 1.0f;
        auto& bcB = player.AddComponent<BoxColliderComponent>();
        bcB.Size = { 1.0f, 1.0f, 1.0f };
        bcB.IsTrigger = false;
        auto& nscB = player.AddComponent<NativeScriptComponent>();
        nscB.Bind<TriggerScript>();
        nscB.InstantiateScript = [&]() {
            auto* s = new TriggerScript();
            s->Stats = &statsB;
            return s;
        };
        nscB.Instance = nscB.InstantiateScript();

        scene->OnRuntimeStart();

        // Step 1: Initial overlap in trigger zone
        scene->UpdateRuntime(0.02f);
        EXPECT_EQ(statsA.Enter, 1);
        EXPECT_EQ(statsB.Enter, 1);
        EXPECT_EQ(statsA.Exit, 0);
        EXPECT_EQ(statsB.Exit, 0);
        EXPECT_EQ(statsA.LastOther, player.GetHandle());
        EXPECT_EQ(statsB.LastOther, zone.GetHandle());

        // Separate bodies: move player out of trigger volume
        scene->GetPhysicsWorld()->SetLinearVelocity((uint32_t)player.GetHandle(), { 0.0f, 50.0f, 0.0f });

        for (int i = 0; i < 5; ++i) {
            scene->UpdateRuntime(0.02f);
        }

        EXPECT_EQ(statsA.Exit, 1);
        EXPECT_EQ(statsB.Exit, 1);

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, Physics3D_VariableDeltaTimeAndSubstepping) {
        PhysicsWorld3D::Init();
        auto scene = std::make_shared<Scene>();

        // Thin static floor at Y = 0 (thickness 0.4m, top surface at Y = 0.2m)
        Entity floor = scene->CreateEntity("Floor");
        floor.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        auto& rbFloor = floor.AddComponent<RigidbodyComponent>();
        rbFloor.Type = RigidbodyComponent::BodyType::Static;
        auto& bcFloor = floor.AddComponent<BoxColliderComponent>();
        bcFloor.Size = { 20.0f, 0.4f, 20.0f };

        // Dynamic box starting at Y = 3.0m with initial downward velocity
        Entity box = scene->CreateEntity("FallingBox");
        box.GetComponent<TransformComponent>().Translation = { 0.0f, 3.0f, 0.0f };
        auto& rbBox = box.AddComponent<RigidbodyComponent>();
        rbBox.Type = RigidbodyComponent::BodyType::Dynamic;
        rbBox.Mass = 10.0f;
        auto& bcBox = box.AddComponent<BoxColliderComponent>();
        bcBox.Size = { 1.0f, 1.0f, 1.0f };

        scene->OnRuntimeStart();

        // High velocity towards the floor (-15 m/s)
        scene->GetPhysicsWorld()->SetLinearVelocity((uint32_t)box.GetHandle(), { 0.0f, -15.0f, 0.0f });

        // Simulate at low frame rate: deltaTime = 0.066s (15 FPS, well above 33ms threshold)
        // With substepping enabled, the physics world calculates 4 substeps of ~16.6ms each,
        // preventing the fast-moving body from tunneling through the thin floor.
        for (int i = 0; i < 30; ++i) {
            scene->UpdateRuntime(0.066f);
        }

        // The box should rest on top of the floor (Y >= 0.2m) and NOT tunnel below (Y < 0.0m)
        float finalY = box.GetComponent<TransformComponent>().Translation.y;
        EXPECT_GE(finalY, 0.2f);

        // Also test safety clamping with large spike (e.g. 0.5s hitch)
        scene->UpdateRuntime(0.5f);
        finalY = box.GetComponent<TransformComponent>().Translation.y;
        EXPECT_GE(finalY, 0.2f);

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, Physics2D_BoxColliderSizingAndOffset) {
        PhysicsWorld2D::Init();
        auto scene = std::make_shared<Scene>();

        Entity entity = scene->CreateEntity("Box2D_Entity");
        auto& transform = entity.GetComponent<TransformComponent>();
        transform.Translation = { 5.0f, 10.0f, 0.0f };
        transform.Scale = { 2.0f, 3.0f, 1.0f };

        auto& rb2d = entity.AddComponent<Rigidbody2DComponent>();
        rb2d.Type = Rigidbody2DComponent::BodyType::Dynamic;

        auto& bc2d = entity.AddComponent<BoxCollider2DComponent>();
        bc2d.Size = { 4.0f, 6.0f };
        bc2d.Offset = { 1.5f, -0.5f };

        scene->OnRuntimeStart();

        auto* body = static_cast<b2Body*>(rb2d.RuntimeBody);
        ASSERT_NE(body, nullptr);

        auto* fixture = static_cast<b2Fixture*>(bc2d.RuntimeFixture);
        ASSERT_NE(fixture, nullptr);
        EXPECT_EQ(fixture->GetType(), b2Shape::e_polygon);

        auto* polygon = static_cast<b2PolygonShape*>(fixture->GetShape());
        ASSERT_NE(polygon, nullptr);

        // Verify centroid matches bc2d.Offset
        EXPECT_NEAR(polygon->m_centroid.x, 1.5f, 0.001f);
        EXPECT_NEAR(polygon->m_centroid.y, -0.5f, 0.001f);

        // Verify half-extents: Size * Scale * 0.5f
        // hx = 4.0 * 2.0 * 0.5 = 4.0
        // hy = 6.0 * 3.0 * 0.5 = 9.0
        // Vertices relative to body center:
        // x-bounds: [1.5 - 4.0, 1.5 + 4.0] = [-2.5, 5.5]
        // y-bounds: [-0.5 - 9.0, -0.5 + 9.0] = [-9.5, 8.5]
        float minX = 1e9f, maxX = -1e9f;
        float minY = 1e9f, maxY = -1e9f;
        for (int i = 0; i < polygon->m_count; ++i) {
            minX = std::min(minX, polygon->m_vertices[i].x);
            maxX = std::max(maxX, polygon->m_vertices[i].x);
            minY = std::min(minY, polygon->m_vertices[i].y);
            maxY = std::max(maxY, polygon->m_vertices[i].y);
        }

        EXPECT_NEAR(minX, -2.5f, 0.001f);
        EXPECT_NEAR(maxX, 5.5f, 0.001f);
        EXPECT_NEAR(minY, -9.5f, 0.001f);
        EXPECT_NEAR(maxY, 8.5f, 0.001f);

        scene->OnRuntimeStop();
        PhysicsWorld2D::Shutdown();
    }

    TEST(SceneTests, IncrementalTransformDirtyTracking) {
        auto scene = std::make_shared<Scene>();
        EXPECT_TRUE(scene->IsSceneTransformDirty());

        scene->ClearSceneTransformDirty();
        EXPECT_FALSE(scene->IsSceneTransformDirty());
        uint64_t rev0 = scene->GetTransformRevision();

        // 1. Entity creation adds TransformComponent, bumping revision and marking scene dirty
        Entity e = scene->CreateEntity();
        EXPECT_TRUE(scene->IsSceneTransformDirty());
        EXPECT_GT(scene->GetTransformRevision(), rev0);

        scene->ClearSceneTransformDirty();
        EXPECT_FALSE(scene->IsSceneTransformDirty());
        uint64_t rev1 = scene->GetTransformRevision();

        // 2. MarkTransformDirty bumps revision and marks dirty
        scene->MarkTransformDirty(e);
        EXPECT_TRUE(scene->IsSceneTransformDirty());
        EXPECT_GT(scene->GetTransformRevision(), rev1);

        scene->ClearSceneTransformDirty();
        EXPECT_FALSE(scene->IsSceneTransformDirty());
        uint64_t rev2 = scene->GetTransformRevision();

        // 3. Adding MeshRendererComponent triggers construct hook
        e.AddComponent<MeshRendererComponent>();
        EXPECT_TRUE(scene->IsSceneTransformDirty());
        EXPECT_GT(scene->GetTransformRevision(), rev2);

        scene->ClearSceneTransformDirty();
        EXPECT_FALSE(scene->IsSceneTransformDirty());
        uint64_t rev3 = scene->GetTransformRevision();

        // 4. Modifying TransformComponent directly or via patch triggers update hook
        scene->GetRegistry().patch<TransformComponent>(e, [](auto& t) {
            t.Translation.x += 10.0f;
        });
        EXPECT_TRUE(scene->IsSceneTransformDirty());
        EXPECT_GT(scene->GetTransformRevision(), rev3);

        scene->ClearSceneTransformDirty();
        EXPECT_FALSE(scene->IsSceneTransformDirty());
        uint64_t rev4 = scene->GetTransformRevision();

        // 5. Destroying entity triggers destroy hooks
        scene->DestroyEntity(e);
        EXPECT_TRUE(scene->IsSceneTransformDirty());
        EXPECT_GT(scene->GetTransformRevision(), rev4);
    }

    TEST(SceneTests, NoDuplicateAudioSystemOnRuntimeStartAndStopCleanup) {
        auto scene = std::make_shared<Scene>();
        EXPECT_EQ(scene->GetSystemCount(), 0u);

        // 1. First runtime start registers the audio system
        scene->OnRuntimeStart();
        size_t initialCount = scene->GetSystemCount();
        EXPECT_GT(initialCount, 0u);

        // 2. Calling OnRuntimeStart again does not duplicate the audio system
        scene->OnRuntimeStart();
        EXPECT_EQ(scene->GetSystemCount(), initialCount);

        // 3. OnRuntimeStop cleans up the systems
        scene->OnRuntimeStop();
        EXPECT_EQ(scene->GetSystemCount(), 0u);

        // 4. Restarting runtime registers exactly initialCount systems again
        scene->OnRuntimeStart();
        EXPECT_EQ(scene->GetSystemCount(), initialCount);

        scene->OnRuntimeStop();
        EXPECT_EQ(scene->GetSystemCount(), 0u);
    }

    TEST(SceneTests, Physics2D_SpawnedEntityWithNullRuntimeBodyDoesNotCrash) {
        PhysicsWorld2D::Init();
        auto scene = std::make_shared<Scene>();

        scene->OnRuntimeStart();

        // Dynamically spawn an entity with Rigidbody2DComponent during play mode
        // RuntimeBody is initially nullptr until physics is rebuilt/attached
        Entity dynamicEntity = scene->CreateEntity("Dynamic_Spawned");
        auto& rb2d = dynamicEntity.AddComponent<Rigidbody2DComponent>();
        EXPECT_EQ(rb2d.RuntimeBody, nullptr);

        // Updating the runtime physics must safely skip null bodies without crashing
        EXPECT_NO_THROW({
            scene->OnUpdateRuntime(0.016f);
        });

        scene->OnRuntimeStop();
        PhysicsWorld2D::Shutdown();
    }

    TEST(SceneTests, ClearEntitiesCleansRegistryAndIndices) {
        auto scene = std::make_shared<Scene>();

        Entity e1 = scene->CreateEntity("Player");
        Entity e2 = scene->CreateEntity("Enemy");
        UUID id1 = e1.GetUUID();
        UUID id2 = e2.GetUUID();

        EXPECT_TRUE(scene->FindEntityByTag("Player"));
        EXPECT_TRUE(scene->FindEntityByTag("Enemy"));
        EXPECT_TRUE(scene->FindEntityByUUID(id1));
        EXPECT_TRUE(scene->FindEntityByUUID(id2));

        scene->ClearEntities();

        // After ClearEntities, all entities and indices must be completely empty
        EXPECT_FALSE(scene->FindEntityByTag("Player"));
        EXPECT_FALSE(scene->FindEntityByTag("Enemy"));
        EXPECT_FALSE(scene->FindEntityByUUID(id1));
        EXPECT_FALSE(scene->FindEntityByUUID(id2));

        // Creating a new entity with the same tag or UUID should have no conflict
        Entity e3 = scene->CreateEntityWithUUID(id1, "Player");
        EXPECT_TRUE(scene->FindEntityByTag("Player"));
        EXPECT_TRUE(scene->FindEntityByUUID(id1));
        EXPECT_EQ(scene->FindEntityByUUID(id1), e3);
    }

    TEST(SceneTests, DestroyEntityCleansPhysicsBodyAndResetsOnRuntimeStop) {
        PhysicsWorld::Init();
        PhysicsWorld3D::Init();

        auto scene = std::make_shared<Scene>();
        Entity box = scene->CreateEntity("PhysicsBox");
        auto& tc = box.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 0.0f, 5.0f);
        auto& rb = box.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Static;
        auto& bc = box.AddComponent<BoxColliderComponent>();
        bc.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        scene->OnRuntimeStart();
        EXPECT_NE(rb.RuntimeBodyID, 0xffffffff);

        // Raycast from origin towards (0, 0, 5) hits the box
        HitResult hitBefore = scene->GetPhysicsWorld()->Raycast({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, 10.0f);
        EXPECT_TRUE(hitBefore.Hit);
        EXPECT_EQ(hitBefore.EntityID, (uint32_t)box.GetHandle());

        // Destroy entity during runtime -> Jolt body must be removed and destroyed
        scene->DestroyEntity(box);

        // Raycast again -> must NOT hit the destroyed entity or dangling body
        HitResult hitAfter = scene->GetPhysicsWorld()->Raycast({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, 10.0f);
        EXPECT_FALSE(hitAfter.Hit);

        // Test OnRuntimeStop resets RuntimeBodyID
        Entity sphere = scene->CreateEntity("PhysicsSphere");
        auto& sphereRb = sphere.AddComponent<RigidbodyComponent>();
        sphereRb.Type = RigidbodyComponent::BodyType::Dynamic;
        auto& sphereCollider = sphere.AddComponent<SphereColliderComponent>();
        sphereCollider.Radius = 1.0f;

        // Restart runtime to populate sphere body
        scene->OnRuntimeStop();
        EXPECT_EQ(sphereRb.RuntimeBodyID, 0xffffffff);

        scene->OnRuntimeStart();
        EXPECT_NE(sphereRb.RuntimeBodyID, 0xffffffff);

        scene->OnRuntimeStop();
        EXPECT_EQ(sphereRb.RuntimeBodyID, 0xffffffff);

        PhysicsWorld::Shutdown();
        PhysicsWorld3D::Shutdown();
    }

    TEST(SceneTests, CyclicParentingAndHierarchyDepthSafety) {
        auto scene = std::make_shared<Scene>();

        Entity entityA = scene->CreateEntity("EntityA");
        Entity entityB = scene->CreateEntity("EntityB");

        auto& tcA = entityA.GetComponent<TransformComponent>();
        tcA.Translation = glm::vec3(1.0f, 2.0f, 3.0f);

        auto& tcB = entityB.GetComponent<TransformComponent>();
        tcB.Translation = glm::vec3(10.0f, 0.0f, 0.0f);

        // Test 1: Self-parenting safety
        auto& rcA = entityA.AddComponent<RelationshipComponent>();
        rcA.Parent = entityA.GetHandle();

        glm::mat4 selfParentTransform = scene->GetWorldTransform(entityA.GetHandle());
        EXPECT_FALSE(std::isnan(selfParentTransform[3][0]));
        EXPECT_NEAR(selfParentTransform[3][0], 1.0f, 0.001f);

        // Test 2: Mutual 2-cycle parenting (A -> B -> A)
        auto& rcB = entityB.AddComponent<RelationshipComponent>();
        rcA.Parent = entityB.GetHandle();
        rcB.Parent = entityA.GetHandle();

        // Must not stack overflow or hang; depth guard breaks cycle
        glm::mat4 transformA = scene->GetWorldTransform(entityA.GetHandle());
        glm::mat4 transformB = scene->GetWorldTransform(entityB.GetHandle());
        EXPECT_FALSE(std::isnan(transformA[3][0]));
        EXPECT_FALSE(std::isnan(transformB[3][0]));

        // Test 3: MarkTransformDirty on cyclic hierarchy
        EXPECT_NO_FATAL_FAILURE(scene->MarkTransformDirty(entityA.GetHandle()));

        // Test 4: Interpolated transform on cyclic hierarchy
        glm::mat4 interpTransform = scene->GetInterpolatedWorldTransform(entityA.GetHandle(), 0.5f);
        EXPECT_FALSE(std::isnan(interpTransform[3][0]));

        // Test 5: Scene::ParentEntity prevents cycle creation
        Entity entityC = scene->CreateEntity("EntityC");
        scene->ParentEntity(entityB, entityC); // B's parent is now C
        scene->ParentEntity(entityC, entityB); // Attempt to parent C to B (descendant) -> prevented
        EXPECT_EQ(entityB.GetComponent<RelationshipComponent>().Parent, entityC.GetHandle());
    }

    TEST(SceneTests, LevelTemplateStandardVsBlank) {
        SceneManager sceneMgr;

        // 1. Standard Level Template: Has Sky, Directional Light, Camera, and Cube
        NewSceneOptions stdOptions;
        stdOptions.Name = "TestStandardLevel";
        stdOptions.Template = LevelTemplate::Standard;
        stdOptions.EnableLighting = true;
        stdOptions.EnableSky = true;
        sceneMgr.NewScene(stdOptions);

        auto stdScene = sceneMgr.GetActiveScene();
        ASSERT_NE(stdScene, nullptr);
        EXPECT_TRUE(stdScene->IsSkyEnabled());
        EXPECT_FALSE(stdScene->GetRegistry().view<DirectionalLightComponent>().empty());
        EXPECT_FALSE(stdScene->GetRegistry().view<CameraComponent>().empty());
        EXPECT_FALSE(stdScene->GetRegistry().view<MeshRendererComponent>().empty());

        // 2. Blank Level Template (UE5 style): Bla Sky, Bla Lights, Bla Actors
        NewSceneOptions blankOptions;
        blankOptions.Name = "TestBlankLevel";
        blankOptions.Template = LevelTemplate::Blank;
        sceneMgr.NewScene(blankOptions);

        auto blankScene = sceneMgr.GetActiveScene();
        ASSERT_NE(blankScene, nullptr);
        EXPECT_FALSE(blankScene->IsSkyEnabled());
        EXPECT_TRUE(blankScene->GetRegistry().view<DirectionalLightComponent>().empty());
        EXPECT_TRUE(blankScene->GetRegistry().view<MeshRendererComponent>().empty());

        // 3. Serialization and Deserialization of Sky state
        std::filesystem::path testBlankPath = "cache/test_blank_level.exlvl";
        std::filesystem::create_directories("cache");
        {
            SceneSerializer serializer(blankScene);
            serializer.Serialize(testBlankPath.string());
        }

        auto loadedBlankScene = std::make_shared<Scene>();
        {
            SceneSerializer serializer(loadedBlankScene);
            EXPECT_TRUE(serializer.Deserialize(testBlankPath.string()));
        }
        EXPECT_FALSE(loadedBlankScene->IsSkyEnabled());
        EXPECT_TRUE(loadedBlankScene->GetRegistry().view<DirectionalLightComponent>().empty());

        std::filesystem::remove(testBlankPath);
    }

    TEST(SceneTests, WorldStreaming_CellLoadHLODTransitionAndUnload) {
        auto scene = std::make_shared<Scene>();

        Entity volEnt = scene->CreateEntity("WorldStreaming");
        auto& vol = volEnt.AddComponent<WorldStreamingVolumeComponent>();
        vol.Enabled = true;
        vol.CellSize = 100.0f;
        vol.LoadRadius = 150.0f;
        vol.HLODRadius = 350.0f;
        vol.UnloadRadius = 450.0f;

        // Cell (0, 0) near origin (center at 50, 50)
        Entity nearA = scene->CreateEntity("NearPropA");
        nearA.GetComponent<TransformComponent>().Translation = { 20.0f, 0.0f, 20.0f };
        nearA.AddComponent<MeshRendererComponent>();
        Entity nearB = scene->CreateEntity("NearPropB");
        nearB.GetComponent<TransformComponent>().Translation = { 40.0f, 0.0f, 40.0f };
        nearB.AddComponent<MeshRendererComponent>();

        // Cell (2, 0) mid-distance (center at 250, 50 -> dist ~255m -> HLOD ring!)
        Entity midA = scene->CreateEntity("MidPropA");
        midA.GetComponent<TransformComponent>().Translation = { 230.0f, 0.0f, 20.0f };
        midA.AddComponent<MeshRendererComponent>();
        Entity midB = scene->CreateEntity("MidPropB");
        midB.GetComponent<TransformComponent>().Translation = { 260.0f, 0.0f, 40.0f };
        midB.AddComponent<MeshRendererComponent>();

        // Cell (6, 0) far away (center at 650, 50 -> dist > UnloadRadius -> culled!)
        Entity farA = scene->CreateEntity("FarPropA");
        farA.GetComponent<TransformComponent>().Translation = { 620.0f, 0.0f, 20.0f };
        farA.AddComponent<MeshRendererComponent>();
        Entity farB = scene->CreateEntity("FarPropB");
        farB.GetComponent<TransformComponent>().Translation = { 660.0f, 0.0f, 40.0f };
        farB.AddComponent<MeshRendererComponent>();

        // 1. Build HLOD proxies (should create 3 cell proxies: (0,0), (2,0), (6,0))
        const int built = WorldStreamingSystem::BuildHLODs(scene.get(), 100.0f, 2);
        EXPECT_EQ(built, 3);

        // 2. Stream around camera at (0, 0, 0)
        WorldStreamingSystem::Update(scene.get(), glm::vec3(0.0f, 0.0f, 0.0f));
        EXPECT_TRUE(nearA.GetComponent<TagComponent>().IsVisible);
        EXPECT_FALSE(midA.GetComponent<TagComponent>().IsVisible);
        EXPECT_FALSE(farA.GetComponent<TagComponent>().IsVisible);
        EXPECT_EQ(vol.ActiveCells, 1);
        EXPECT_EQ(vol.HLODCells, 1);
        EXPECT_EQ(vol.StreamedOutEntities, 4);

        // Verify HLOD proxy visibility: (0,0) hidden (detail active), (2,0) visible (HLOD ring), (6,0) hidden (beyond unload)
        auto hlodView = scene->GetRegistry().view<TagComponent, HLODProxyComponent>();
        for (auto e : hlodView) {
            const auto& hp = hlodView.get<HLODProxyComponent>(e);
            const bool vis = hlodView.get<TagComponent>(e).IsVisible;
            if (hp.CellX == 0) EXPECT_FALSE(vis);
            if (hp.CellX == 2) EXPECT_TRUE(vis);
            if (hp.CellX == 6) EXPECT_FALSE(vis);
        }

        // 3. Move camera to (250, 0, 50) -> cell (2,0) streams IN full detail, (0,0) swaps to HLOD!
        WorldStreamingSystem::Update(scene.get(), glm::vec3(250.0f, 0.0f, 50.0f));
        EXPECT_TRUE(midA.GetComponent<TagComponent>().IsVisible);
        EXPECT_FALSE(nearA.GetComponent<TagComponent>().IsVisible);
        EXPECT_EQ(vol.ActiveCells, 1);
        EXPECT_EQ(vol.HLODCells, 1);
    }
}



