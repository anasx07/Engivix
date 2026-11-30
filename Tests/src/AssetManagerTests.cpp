#include <gtest/gtest.h>
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/CollaborativeSyncManager.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/EventBus.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Renderer/Material.h"
#include <filesystem>

namespace Engivix {

    class AssetManagerTest : public ::testing::Test {
    protected:
        void SetUp() override {
            AssetManager::Clear();
        }
        void TearDown() override {
            AssetManager::Clear();
        }
    };

    TEST_F(AssetManagerTest, ImportAssetRegistersPath) {
        // We will just use a dummy path, the manager should register it and return a valid UUID
        std::string dummyPath = "dummy_asset.txt";
        AssetHandle handle = AssetManager::ImportAsset(dummyPath);
        
        EXPECT_NE((uint64_t)handle, 0);
        EXPECT_EQ(AssetManager::GetPath(handle), dummyPath);
    }

    TEST_F(AssetManagerTest, ImportDuplicateAssetReturnsSameHandle) {
        std::string dummyPath = "dummy_asset.txt";
        AssetHandle handle1 = AssetManager::ImportAsset(dummyPath);
        AssetHandle handle2 = AssetManager::ImportAsset(dummyPath);
        
        EXPECT_EQ(handle1, handle2);
    }

    TEST_F(AssetManagerTest, ImportTextureCube) {
        std::vector<std::string> paths = {"right.jpg", "left.jpg", "top.jpg", "bottom.jpg", "front.jpg", "back.jpg"};
        AssetHandle handle = AssetManager::ImportTextureCube(paths);
        
        EXPECT_NE((uint64_t)handle, 0);
        const auto& retrievedPaths = AssetManager::GetCubePaths(handle);
        EXPECT_EQ(retrievedPaths.size(), 6);
        if (retrievedPaths.size() == 6) {
            EXPECT_EQ(retrievedPaths[0], "right.jpg");
        }
    }
    
    TEST_F(AssetManagerTest, Dependencies) {
        AssetHandle dependent = 100;
        AssetHandle dependency = 200;
        
        AssetManager::AddDependency(dependent, dependency);
        
        const auto& deps = AssetManager::GetDependents(dependency);
        ASSERT_EQ(deps.size(), 1);
        EXPECT_EQ(deps[0], dependent);
        
        AssetManager::ClearDependencies(dependent);
        const auto& depsAfter = AssetManager::GetDependents(dependency);
        EXPECT_EQ(depsAfter.size(), 0);
    }

    TEST_F(AssetManagerTest, MissingFileAsyncLoadDoesNotHangLoadingState) {
        AssetHandle h = AssetManager::ImportAsset("non_existent_texture_404.png");
        AssetManager::LoadAsync(h);

        // Wait for async worker thread to process and finish
        AssetManager::Shutdown();

        // Dispatch main-thread cleanup task
        AssetManager::OnUpdate();

        EXPECT_FALSE(AssetManager::IsLoading(h));
        EXPECT_FALSE(AssetManager::IsAnyAssetLoading());
    }

    TEST_F(AssetManagerTest, MissingBmpOrJpegDoesNotHangLoadingState) {
        AssetHandle hBmp = AssetManager::ImportAsset("non_existent_texture.bmp");
        AssetHandle hJpeg = AssetManager::ImportAsset("non_existent_texture.jpeg");
        AssetManager::LoadAsync(hBmp);
        AssetManager::LoadAsync(hJpeg);

        AssetManager::Shutdown();
        AssetManager::OnUpdate();

        EXPECT_FALSE(AssetManager::IsLoading(hBmp));
        EXPECT_FALSE(AssetManager::IsLoading(hJpeg));
        EXPECT_FALSE(AssetManager::IsAnyAssetLoading());
    }

    TEST(AssetRegistryTest, RegisterAndRetrieve) {
        AssetRegistry::Initialize();
        
        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.Name = "TestAsset";
        metadata.FilePath = "assets/TestAsset.exmat";
        metadata.Type = AssetType::Material;
        metadata.Tags = {"test", "material"};

        AssetRegistry::RegisterAsset(metadata);

        AssetMetadata retrieved;
        EXPECT_TRUE(AssetRegistry::GetAssetData(metadata.Handle, retrieved));
        EXPECT_EQ(retrieved.Name, "TestAsset");
        EXPECT_EQ(retrieved.Type, AssetType::Material);

        EXPECT_TRUE(AssetRegistry::GetAssetData("assets/TestAsset.exmat", retrieved));
        EXPECT_EQ(retrieved.Name, "TestAsset");

        auto materials = AssetRegistry::GetAssetsOfType(AssetType::Material);
        EXPECT_GE(materials.size(), 1);

        AssetRegistry::UnregisterAsset(metadata.Handle);
        EXPECT_FALSE(AssetRegistry::GetAssetData(metadata.Handle, retrieved));

        AssetRegistry::Shutdown();
    }

    TEST(CollaborativeSyncTest, SyncRealTimeDeltas) {
        ServiceRegistry registry;
        auto eventBus = registry.CreateService<EventBus>();
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto syncManager = registry.CreateService<CollaborativeSyncManager>();
        syncManager->Initialize();

        // 1. Create two identical scenes
        auto sceneA = std::make_shared<Scene>();
        auto sceneB = std::make_shared<Scene>();

        // 2. Spawn identical entities in both scenes
        UUID sharedUUID = 12345;
        auto entA = sceneA->CreateEntityWithUUID(sharedUUID);
        auto entB = sceneB->CreateEntityWithUUID(sharedUUID);
        ASSERT_EQ(entA.GetHandle(), entB.GetHandle()); // Handles must match for network sync

        // 3. Add PointLightComponent to both entities
        auto& lightA = entA.AddComponent<PointLightComponent>();
        lightA.Intensity = 1.0f;
        lightA.Radius = 10.0f;

        auto& lightB = entB.AddComponent<PointLightComponent>();
        lightB.Intensity = 1.0f;
        lightB.Radius = 10.0f;

        // 4. Connect collaborative synchronizer: forwarding packets from A to B
        struct SyncReceiver {
            std::shared_ptr<Scene> TargetScene;
            void OnBroadcast(const PacketBroadcastEvent& e) {
                CollaborativeSyncManager::ApplyReceivedDelta(TargetScene, e.Packet);
            }
        } receiver{ sceneB };

        eventBus->GetDispatcher().sink<PacketBroadcastEvent>().connect<&SyncReceiver::OnBroadcast>(&receiver);

        // 5. Create new target light state and execute a delta replace command on scene A
        PointLightComponent newLightAState = lightA;
        newLightAState.Intensity = 5.0f; // Modify property

        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PointLightComponent>>(sceneA, entA.GetHandle(), newLightAState));

        // 6. Assert A was modified successfully
        EXPECT_FLOAT_EQ(entA.GetComponent<PointLightComponent>().Intensity, 5.0f);

        // 7. Assert B was automatically and collaboratively synchronized in real-time via the JSON patch delta!
        EXPECT_FLOAT_EQ(entB.GetComponent<PointLightComponent>().Intensity, 5.0f);

        eventBus->GetDispatcher().sink<PacketBroadcastEvent>().disconnect(&receiver);
        syncManager->Shutdown();
    }

    TEST_F(AssetManagerTest, AssetLockingAndEvictionBypass) {
        // 1. Create a dummy material file
        std::string dummyPath = "./LockTestAsset.exmat";
        {
            std::ofstream out(dummyPath);
            out << "{ \"type\": \"Material\" }";
        }

        struct RAII_LocalCleanup {
            std::string path;
            ~RAII_LocalCleanup() {
                try {
                    std::filesystem::remove(path);
                } catch (...) {}
            }
        } localCleanup{ dummyPath };

        // 2. Set very low capacity to trigger aggressive eviction
        size_t prevCap = AssetManager::GetCacheCapacity();
        AssetManager::SetCacheCapacity(0);

        // 3. Import and load the asset
        AssetHandle handle = AssetManager::ImportAsset(dummyPath);
        
        // Load the asset (simulate cache fill)
        auto mat = AssetManager::GetAsset<AssetType::Material>(handle);
        ASSERT_NE(mat, nullptr);

        // 4. Lock the asset and run OnUpdate (Eviction scan)
        AssetManager::LockAsset(handle);
        EXPECT_TRUE(AssetManager::IsAssetLocked(handle));

        // Release our local shared_ptr so use_count falls to 1 (only cache holds it)
        mat.reset();

        AssetManager::OnUpdate();

        // The asset MUST NOT be evicted because it is locked!
        EXPECT_NE(AssetManager::GetAsset<AssetType::Material>(handle), nullptr);

        // 5. Register eviction callback
        bool callbackFired = false;
        AssetManager::RegisterOnAssetReleased([&callbackFired, handle](AssetHandle h) {
            if (h == handle) {
                callbackFired = true;
            }
        });

        // 6. Unlock the asset and run OnUpdate again
        AssetManager::UnlockAsset(handle);
        EXPECT_FALSE(AssetManager::IsAssetLocked(handle));

        AssetManager::OnUpdate();

        // The asset MUST now be successfully evicted!
        EXPECT_TRUE(callbackFired);

        // Restore cache capacity
        AssetManager::SetCacheCapacity(prevCap);
    }

    TEST(AssetRegistryTest, PathCanonicalization) {
        std::string path1 = "assets/Characters/Player.png";
        std::string path2 = "assets\\characters\\player.png";
        std::string path3 = "assets/characters/player.png/";

        std::string canon1 = AssetRegistry::CanonicalizePath(path1);
        std::string canon2 = AssetRegistry::CanonicalizePath(path2);
        std::string canon3 = AssetRegistry::CanonicalizePath(path3);

        // All paths must canonicalize to the exact same, normalized, unified lower-case form!
        EXPECT_EQ(canon1, canon2);
        EXPECT_EQ(canon1, canon3);

        EXPECT_FALSE(canon1.empty());
        EXPECT_EQ(canon1.back(), 'g'); // Should end in 'g', trailing slash stripped successfully!
    }

    TEST(ComponentUndoRedoTest, AttributeSetUndoRedo) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto scene = std::make_shared<Scene>();
        auto ent = scene->CreateEntity("TestActor");

        auto& asc = ent.AddComponent<AttributeSetComponent>();
        asc.SetBaseValue("Health", 100.0f);
        EXPECT_FLOAT_EQ(ent.GetComponent<AttributeSetComponent>().GetBaseValue("Health"), 100.0f);

        // 1. Modify attribute via ComponentReplaceCommand
        AttributeSetComponent newAsc = asc;
        newAsc.SetBaseValue("Health", 250.0f);
        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AttributeSetComponent>>(scene, ent.GetHandle(), newAsc));
        EXPECT_FLOAT_EQ(ent.GetComponent<AttributeSetComponent>().GetBaseValue("Health"), 250.0f);

        // 2. Undo should restore Health to 100.0f
        CommandHistory::Undo();
        EXPECT_FLOAT_EQ(ent.GetComponent<AttributeSetComponent>().GetBaseValue("Health"), 100.0f);

        // 3. Redo should restore Health to 250.0f
        CommandHistory::Redo();
        EXPECT_FLOAT_EQ(ent.GetComponent<AttributeSetComponent>().GetBaseValue("Health"), 250.0f);

        // 4. Erase attribute via ComponentReplaceCommand
        AttributeSetComponent erasedAsc = ent.GetComponent<AttributeSetComponent>();
        erasedAsc.Attributes.erase("Health");
        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AttributeSetComponent>>(scene, ent.GetHandle(), erasedAsc));
        EXPECT_EQ(ent.GetComponent<AttributeSetComponent>().Attributes.count("Health"), 0u);

        // 5. Undo should bring back "Health"
        CommandHistory::Undo();
        EXPECT_EQ(ent.GetComponent<AttributeSetComponent>().Attributes.count("Health"), 1u);
        EXPECT_FLOAT_EQ(ent.GetComponent<AttributeSetComponent>().GetBaseValue("Health"), 250.0f);
    }

    class DummyScriptForTest : public ScriptableEntity {
    public:
        float Speed = 5.0f;
        int Score = 10;
        bool IsAlive = true;
        std::string PlayerName = "Hero";
        glm::vec3 Velocity{ 1.0f, 2.0f, 3.0f };

        void OnCreate() override {
            ReflectFloat("Speed", &Speed);
            ReflectInt("Score", &Score);
            ReflectBool("IsAlive", &IsAlive);
            ReflectString("PlayerName", &PlayerName);
            ReflectVec3("Velocity", &Velocity);
        }
    };

    TEST(ComponentUndoRedoTest, NativeScriptVariablesUndoRedo) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto scene = std::make_shared<Scene>();
        auto ent = scene->CreateEntity("ScriptedActor");

        auto& nsc = ent.AddComponent<NativeScriptComponent>();
        auto* scriptInstance = new DummyScriptForTest();
        scriptInstance->OnCreate();
        nsc.Instance = scriptInstance;

        nsc.StoredVariables["Speed"] = 5.0f;
        nsc.StoredVariables["PlayerName"] = std::string("Hero");

        // Verify initial state
        EXPECT_FLOAT_EQ(scriptInstance->Speed, 5.0f);
        EXPECT_EQ(scriptInstance->PlayerName, "Hero");

        // 1. Modify variables via ComponentReplaceCommand
        NativeScriptComponent newNsc = nsc;
        newNsc.StoredVariables["Speed"] = 42.0f;
        newNsc.StoredVariables["PlayerName"] = std::string("Champion");
        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, ent.GetHandle(), newNsc));

        // Registry and live instance should now reflect new values via OnNativeScriptComponentUpdate
        EXPECT_FLOAT_EQ(std::any_cast<float>(ent.GetComponent<NativeScriptComponent>().StoredVariables["Speed"]), 42.0f);
        EXPECT_FLOAT_EQ(scriptInstance->Speed, 42.0f);
        EXPECT_EQ(scriptInstance->PlayerName, "Champion");

        // 2. Undo
        CommandHistory::Undo();
        EXPECT_FLOAT_EQ(std::any_cast<float>(ent.GetComponent<NativeScriptComponent>().StoredVariables["Speed"]), 5.0f);
        EXPECT_FLOAT_EQ(scriptInstance->Speed, 5.0f);
        EXPECT_EQ(scriptInstance->PlayerName, "Hero");

        // 3. Redo
        CommandHistory::Redo();
        EXPECT_FLOAT_EQ(std::any_cast<float>(ent.GetComponent<NativeScriptComponent>().StoredVariables["Speed"]), 42.0f);
        EXPECT_FLOAT_EQ(scriptInstance->Speed, 42.0f);
        EXPECT_EQ(scriptInstance->PlayerName, "Champion");

        delete scriptInstance;
        nsc.Instance = nullptr;
    }

    TEST(AssetRegistryTest, FindSceneAssetReferences) {
        auto scene = std::make_shared<Scene>();
        AssetHandle oldMatHandle(101);
        AssetHandle meshHandle(202);

        auto e1 = scene->CreateEntity("Wall_01");
        auto& mr1 = e1.AddComponent<MeshRendererComponent>();
        mr1.Material = oldMatHandle;
        mr1.MeshData = meshHandle;

        auto e2 = scene->CreateEntity("Floor_01");
        auto& mr2 = e2.AddComponent<MeshRendererComponent>();
        mr2.Material = oldMatHandle;

        auto e3 = scene->CreateEntity("Decal_01");
        auto& sr3 = e3.AddComponent<SpriteRendererComponent>();
        sr3.Texture = 303;

        auto sceneRefs = scene->FindAssetReferences(oldMatHandle);
        EXPECT_EQ(sceneRefs.size(), 2);

        auto usage = AssetRegistry::FindAssetReferences(oldMatHandle, scene.get());
        EXPECT_TRUE(usage.HasReferences());
        EXPECT_EQ(usage.GetTotalCount(), 2);
        EXPECT_EQ(usage.SceneReferences.size(), 2);
        bool hasWall = false, hasFloor = false;
        for (const auto& sr : usage.SceneReferences) {
            if (sr.EntityName == "Wall_01") hasWall = true;
            if (sr.EntityName == "Floor_01") hasFloor = true;
        }
        EXPECT_TRUE(hasWall);
        EXPECT_TRUE(hasFloor);
    }

    TEST(AssetRegistryTest, ReplaceSceneAssetReferences) {
        auto scene = std::make_shared<Scene>();
        AssetHandle oldMatHandle(501);
        AssetHandle newMatHandle(502);

        auto e1 = scene->CreateEntity("Pillar");
        auto& mr1 = e1.AddComponent<MeshRendererComponent>();
        mr1.Material = oldMatHandle;

        auto e2 = scene->CreateEntity("Arch");
        auto& mr2 = e2.AddComponent<MeshRendererComponent>();
        mr2.Material = oldMatHandle;

        AssetRegistry::ReplaceAssetReferences(oldMatHandle, newMatHandle, scene.get());

        EXPECT_EQ(mr1.Material, newMatHandle);
        EXPECT_EQ(mr2.Material, newMatHandle);

        auto oldUsage = AssetRegistry::FindAssetReferences(oldMatHandle, scene.get());
        EXPECT_FALSE(oldUsage.HasReferences());
        EXPECT_EQ(oldUsage.GetTotalCount(), 0);

        auto newUsage = AssetRegistry::FindAssetReferences(newMatHandle, scene.get());
        EXPECT_TRUE(newUsage.HasReferences());
        EXPECT_EQ(newUsage.GetTotalCount(), 2);
    }

    TEST(AssetRegistryTest, AssetDependentsDetection) {
        AssetHandle parentHandle(701);
        AssetHandle childHandle(702);

        AssetMetadata childMeta;
        childMeta.Handle = childHandle;
        childMeta.Name = "M_Child_Instance";
        childMeta.FilePath = "assets/M_Child_Instance.exmat";
        childMeta.Type = AssetType::Material;
        AssetRegistry::RegisterAsset(childMeta);

        AssetManager::AddDependency(childHandle, parentHandle);

        auto usage = AssetRegistry::FindAssetReferences(parentHandle, nullptr);
        EXPECT_TRUE(usage.HasReferences());
        EXPECT_GE(usage.AssetReferences.size(), 1);

        bool foundChild = false;
        for (const auto& ar : usage.AssetReferences) {
            if (ar.Handle == childHandle) {
                foundChild = true;
                EXPECT_EQ(ar.AssetName, "M_Child_Instance");
                break;
            }
        }
        EXPECT_TRUE(foundChild);

        AssetRegistry::UnregisterAsset(childHandle);
        AssetManager::ClearDependencies(parentHandle);
    }

    TEST(AssetRegistryTest, SafeDeleteAssetWithReplacement) {
        std::filesystem::path testDir = "cache/test_safe_delete";
        std::error_code ec;
        std::filesystem::create_directories(testDir, ec);

        std::filesystem::path matPath = testDir / "M_OldBrick.exmat";
        std::filesystem::path metaPath = testDir / "M_OldBrick.exmat.meta";

        {
            std::ofstream f(matPath);
            f << "{}";
        }
        {
            std::ofstream f(metaPath);
            f << "{}";
        }
        EXPECT_TRUE(std::filesystem::exists(matPath));
        EXPECT_TRUE(std::filesystem::exists(metaPath));

        AssetHandle oldHandle(801);
        AssetHandle newHandle(802);

        AssetMetadata meta;
        meta.Handle = oldHandle;
        meta.Name = "M_OldBrick";
        meta.FilePath = matPath.string();
        meta.Type = AssetType::Material;
        AssetRegistry::RegisterAsset(meta);

        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("TestWall");
        auto& mr = entity.AddComponent<MeshRendererComponent>();
        mr.Material = oldHandle;

        EXPECT_EQ(mr.Material, oldHandle);

        // Perform safe delete with reference replacement
        bool deleted = AssetRegistry::SafeDeleteAsset(oldHandle, newHandle, scene.get());
        EXPECT_TRUE(deleted);

        // Check reference replacement
        EXPECT_EQ(mr.Material, newHandle);

        // Check disk cleanup
        EXPECT_FALSE(std::filesystem::exists(matPath));
        EXPECT_FALSE(std::filesystem::exists(metaPath));

        // Check unregistration from registry
        AssetMetadata checkMeta;
        EXPECT_FALSE(AssetRegistry::GetAssetData(oldHandle, checkMeta));

        std::filesystem::remove_all(testDir, ec);
    }

    TEST_F(AssetManagerTest, ClearProjectAssetsEvictsOldProjectAndStopsHotReloadVfsErrors) {
        std::error_code ec;
        std::filesystem::path baseDir = std::filesystem::current_path(ec) / "cache" / "test_project_switch";
        std::filesystem::path projA = baseDir / "MyN2";
        std::filesystem::path projB = baseDir / "GameforEngine";
        std::filesystem::create_directories(projA / "Content" / "Materials", ec);
        std::filesystem::create_directories(projB / "Content" / "Levels", ec);

        struct RAII_SwitchCleanup {
            std::filesystem::path baseDir;
            ~RAII_SwitchCleanup() {
                VFS::Unmount("Content");
                VFS::Unmount("Project");
                VFS::SetActiveProjectRoot("");
                AssetManager::Clear();
                AssetRegistry::Shutdown();
                std::error_code ec2;
                std::filesystem::remove_all(baseDir, ec2);
            }
        } cleanup{ baseDir };

        std::filesystem::path oldMatPath = projA / "Content" / "Materials" / "NewMaterial_2.exmat";
        {
            std::ofstream out(oldMatPath);
            out << "{ \"type\": \"Material\", \"albedo\": [1.0, 0.2, 0.2, 1.0] }";
        }

        // Open Project A in VFS and load an asset from Project A + an engine-scoped asset
        AssetRegistry::Initialize();
        VFS::Mount("Content", (projA / "Content").string());
        VFS::Mount("Project", projA.string());
        VFS::SetActiveProjectRoot(projA.string());

        AssetHandle projMatHandle = AssetManager::ImportAsset(oldMatPath.string());
        AssetHandle virtualMatHandle = AssetManager::ImportAsset("Content/Materials/NewMaterial_1.exmat");
        AssetHandle engineHandle = AssetManager::ImportAsset("EngineContent/materials/Default.exmat");
        ASSERT_NE((uint64_t)projMatHandle, 0);
        ASSERT_NE((uint64_t)virtualMatHandle, 0);
        ASSERT_NE((uint64_t)engineHandle, 0);

        // Load Project A material into s_Assets + s_LastWriteTimes
        Ref<MaterialAsset> loadedMat = AssetManager::GetAsset<AssetType::Material>(projMatHandle);
        ASSERT_NE(loadedMat, nullptr);
        EXPECT_TRUE(AssetManager::IsAssetLoaded(projMatHandle));

        // Switch project to Project B: clear outgoing project's assets before remounting
        const std::string prevRoot = VFS::GetActiveProjectRoot();
        VFS::Unmount("Content");
        VFS::Unmount("Project");
        VFS::SetActiveProjectRoot("");
        size_t clearedManager = AssetManager::ClearProjectAssets(prevRoot);
        size_t clearedRegistry = AssetRegistry::ClearProjectAssets(prevRoot);
        EXPECT_GE(clearedManager, 2u);
        EXPECT_GE(clearedRegistry, 1u);

        VFS::Mount("Content", (projB / "Content").string());
        VFS::Mount("Project", projB.string());
        VFS::SetActiveProjectRoot(projB.string());

        // Old project handles are unloaded/unregistered; Engine asset remains intact
        EXPECT_FALSE(AssetManager::IsAssetLoaded(projMatHandle));
        EXPECT_TRUE(AssetManager::GetPath(projMatHandle).empty());
        EXPECT_TRUE(AssetManager::GetPath(virtualMatHandle).empty());
        AssetMetadata metaCheck;
        EXPECT_FALSE(AssetRegistry::GetAssetData(projMatHandle, metaCheck));
        EXPECT_FALSE(AssetManager::GetPath(engineHandle).empty());

        // Advancing hot-reload update past 1.0s must not touch or reload Project A assets
        AssetManager::OnUpdate(1.5f);
        EXPECT_FALSE(AssetManager::IsAssetLoaded(projMatHandle));
    }
}