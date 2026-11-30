#include <gtest/gtest.h>
#include "Engivix/Core/Delegates.h"
#include "Engivix/Reflect/Reflect.h"
#include "Engivix/Reflect/ClassDB.h"
#include "Engivix/Reflect/EngivixReflection.generated.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Core/EnvironmentAtmosphereManager.h"
#include "Engivix/Core/Archive.h"
#include <memory>
#include <string>

namespace Engivix {

    // ── Test Receiver for Delegates ──
    class DelegateReceiver {
    public:
        int Value = 0;
        void OnAction(int delta) { Value += delta; }
        void OnActionConst(int delta) const {}
        int Multiply(int a, int b) { return a * b; }
    };

    // ── Unreal-style Macro Declarations ──
    DECLARE_DELEGATE_RetVal_TwoParams(int, FCalculateDelegate, int, int);
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnValueChanged, int);

    TEST(DelegatesTest, SingleCastDelegate) {
        FCalculateDelegate calc;
        EXPECT_FALSE(calc.IsBound());

        // 1. Bind Lambda
        calc.BindLambda([](int a, int b) { return a + b; });
        EXPECT_TRUE(calc.IsBound());
        EXPECT_EQ(calc.Execute(3, 4), 7);

        // 2. Bind Raw Object
        DelegateReceiver receiver;
        calc.BindRaw(&receiver, &DelegateReceiver::Multiply);
        EXPECT_EQ(calc.Execute(5, 6), 30);

        // 3. Bind Shared Pointer
        auto sharedReceiver = std::make_shared<DelegateReceiver>();
        calc.BindSP(sharedReceiver, &DelegateReceiver::Multiply);
        EXPECT_TRUE(calc.IsBound());
        EXPECT_EQ(calc.Execute(2, 8), 16);

        // Weak reference expiration
        sharedReceiver.reset();
        EXPECT_FALSE(calc.IsBound());

        // Unbind
        calc.Unbind();
        EXPECT_FALSE(calc.IsBound());
    }

    TEST(DelegatesTest, MulticastDelegate) {
        FOnValueChanged onValueChanged;
        EXPECT_FALSE(onValueChanged.IsBound());
        EXPECT_EQ(onValueChanged.Num(), 0);

        DelegateReceiver r1;
        DelegateReceiver r2;
        int lambdaSum = 0;

        // 1. Add Raw
        auto h1 = onValueChanged.AddRaw(&r1, &DelegateReceiver::OnAction);
        EXPECT_TRUE(h1.IsValid());

        // 2. Add Lambda
        auto h2 = onValueChanged.AddLambda([&lambdaSum](int delta) {
            lambdaSum += delta;
        });

        // 3. Add SP
        auto spReceiver = std::make_shared<DelegateReceiver>();
        auto h3 = onValueChanged.AddSP(spReceiver, &DelegateReceiver::OnAction);

        EXPECT_TRUE(onValueChanged.IsBound());
        EXPECT_EQ(onValueChanged.Num(), 3);

        // Broadcast
        onValueChanged.Broadcast(10);
        EXPECT_EQ(r1.Value, 10);
        EXPECT_EQ(lambdaSum, 10);
        EXPECT_EQ(spReceiver->Value, 10);

        // Remove single handle
        bool removed = onValueChanged.Remove(h2);
        EXPECT_TRUE(removed);
        EXPECT_EQ(onValueChanged.Num(), 2);

        onValueChanged.Broadcast(5);
        EXPECT_EQ(r1.Value, 15);
        EXPECT_EQ(lambdaSum, 10); // Not called
        EXPECT_EQ(spReceiver->Value, 15);

        // RemoveAll by object pointer
        onValueChanged.RemoveAll(&r1);
        EXPECT_EQ(onValueChanged.Num(), 1);

        // Shared Pointer automatic expiration on broadcast
        spReceiver.reset();
        onValueChanged.Broadcast(5);
        EXPECT_EQ(onValueChanged.Num(), 0);
    }

    TEST(ReflectionUHTTest, FunctionReflectionAndExecution) {
        // Ensure all types are registered
        RegisterAllReflectedTypes();

        PlayerControllerComponent playerComp;
        playerComp.MoveSpeed = 5.0f;

        // 1. Check Method Metadata
        const auto* setSpeedMethod = ClassDB::GetMethod("PlayerControllerComponent", "SetMoveSpeed");
        ASSERT_NE(setSpeedMethod, nullptr);
        EXPECT_TRUE(setSpeedMethod->IsCallable);
        EXPECT_TRUE(setSpeedMethod->IsConsoleCommand);
        EXPECT_FALSE(setSpeedMethod->IsPure);
        EXPECT_EQ(setSpeedMethod->Category, "Movement");

        const auto* getSpeedMethod = ClassDB::GetMethod("PlayerControllerComponent", "GetMoveSpeed");
        ASSERT_NE(getSpeedMethod, nullptr);
        EXPECT_TRUE(getSpeedMethod->IsCallable);
        EXPECT_FALSE(getSpeedMethod->IsConsoleCommand);
        EXPECT_TRUE(getSpeedMethod->IsPure);

        // 2. Invoke Method via ClassDB
        Variant ret = ClassDB::Invoke("PlayerControllerComponent", "SetMoveSpeed", &playerComp, { 25.0f });
        EXPECT_FLOAT_EQ(playerComp.MoveSpeed, 25.0f);

        ret = ClassDB::Invoke("PlayerControllerComponent", "GetMoveSpeed", &playerComp);
        EXPECT_FLOAT_EQ(ret.Value.AsFloat, 25.0f);

        // 3. Execute Console Command
        auto commands = ClassDB::GetConsoleCommands();
        bool foundCmd = false;
        for (const auto& cmd : commands) {
            if (cmd == "SetMoveSpeed") foundCmd = true;
        }
        EXPECT_TRUE(foundCmd);

        bool executed = ClassDB::ExecuteConsoleCommand("SetMoveSpeed 50.0", &playerComp);
        EXPECT_TRUE(executed);
        EXPECT_FLOAT_EQ(playerComp.MoveSpeed, 50.0f);
    }

    TEST(ReflectionUHTTest, PropertyReflectionAndModification) {
        RegisterAllReflectedTypes();

        PlayerControllerComponent playerComp;
        playerComp.MoveSpeed = 12.5f;
        playerComp.IsSprinting = false;

        // 1. GetProperty
        Variant vSpeed = ClassDB::GetProperty("PlayerControllerComponent", "MoveSpeed", &playerComp);
        EXPECT_EQ(vSpeed.GetType(), Variant::Type::Float);
        EXPECT_FLOAT_EQ(vSpeed.Value.AsFloat, 12.5f);

        Variant vSprint = ClassDB::GetProperty("PlayerControllerComponent", "IsSprinting", &playerComp);
        EXPECT_EQ(vSprint.GetType(), Variant::Type::Bool);
        EXPECT_FALSE(vSprint.Value.AsBool);

        // 2. SetProperty
        bool setSpeedOk = ClassDB::SetProperty("PlayerControllerComponent", "MoveSpeed", &playerComp, Variant(33.0f));
        EXPECT_TRUE(setSpeedOk);
        EXPECT_FLOAT_EQ(playerComp.MoveSpeed, 33.0f);

        bool setSprintOk = ClassDB::SetProperty("PlayerControllerComponent", "IsSprinting", &playerComp, Variant(true));
        EXPECT_TRUE(setSprintOk);
        EXPECT_TRUE(playerComp.IsSprinting);
    }

    // ── Interface Test ──
    ENG_INTERFACE()
    class IInteractable {
    public:
        virtual ~IInteractable() = default;
        virtual std::string Interact() = 0;
    };

    class TestChest : public IInteractable {
    public:
        std::string Interact() override { return "Chest Opened!"; }
    };

    TEST(ReflectionUHTTest, InterfaceRegistrationAndCast) {
        ClassDB::RegisterClass<TestChest>("TestChest", Reflect::HashTypeName("TestChest"));
        ClassDB::RegisterInterface<TestChest, IInteractable>("TestChest", typeid(IInteractable).name());

        EXPECT_TRUE(ClassDB::Implements("TestChest", typeid(IInteractable).name()));

        TestChest chest;
        IInteractable* interactable = ClassDB::Cast<IInteractable>("TestChest", &chest);
        ASSERT_NE(interactable, nullptr);
        EXPECT_EQ(interactable->Interact(), "Chest Opened!");
    }

    TEST(ReflectionUHTTest, TypeIDAndArchiveSerialization) {
        // Compile-time TypeID check
        constexpr uint64_t typeId = PlayerControllerComponent::GetTypeID();
        EXPECT_NE(typeId, 0ULL);
        EXPECT_EQ(PlayerControllerComponent::GetTypeName(), std::string("PlayerControllerComponent"));

        // Archive Serialization
        PlayerControllerComponent comp;
        comp.MoveSpeed = 75.0f;
        comp.IsSprinting = true;

        auto writeArchive = Archive::CreateWrite();
        comp.Serialize(*writeArchive);

        // Verify values through json archive
        PlayerControllerComponent loadedComp;
        loadedComp.MoveSpeed = 0.0f;
        loadedComp.IsSprinting = false;

        // Save & reload via JSON node
        nlohmann::json node;
        Reflect::SerializeToJson(comp, node);

        auto readArchive = Archive::CreateRead(node);
        loadedComp.Serialize(*readArchive);

        EXPECT_FLOAT_EQ(loadedComp.MoveSpeed, 75.0f);
        EXPECT_TRUE(loadedComp.IsSprinting);
    }

    TEST(ReflectionUHTTest, MeshRendererComponentStringAndNumberAssetHandleDeserialization) {
        // 1. Numeric handles
        {
            nlohmann::json j;
            j["MeshData"] = 123456789ULL;
            j["Material"] = 987654321ULL;
            j["LODMeshes"] = nlohmann::json::array({ 111ULL, 222ULL });
            j["LODDistances"] = nlohmann::json::array({ 10.0f, 20.0f });

            MeshRendererComponent comp;
            EXPECT_NO_THROW(Reflect::DeserializeFromJson(comp, j));
            EXPECT_EQ(comp.MeshData, AssetHandle(123456789ULL));
            EXPECT_EQ(comp.Material, AssetHandle(987654321ULL));
            ASSERT_EQ(comp.LODMeshes.size(), 2);
            EXPECT_EQ(comp.LODMeshes[0], AssetHandle(111ULL));
            EXPECT_EQ(comp.LODMeshes[1], AssetHandle(222ULL));
        }

        // 2. String numeric handles (common in web, network replication, or generic serializers)
        {
            nlohmann::json j;
            j["MeshData"] = "123456789012345678";
            j["Material"] = "987654321098765432";
            j["LODMeshes"] = nlohmann::json::array({ "555555", "777777" });

            MeshRendererComponent comp;
            EXPECT_NO_THROW(Reflect::DeserializeFromJson(comp, j));
            EXPECT_EQ(comp.MeshData, AssetHandle(123456789012345678ULL));
            EXPECT_EQ(comp.Material, AssetHandle(987654321098765432ULL));
            ASSERT_EQ(comp.LODMeshes.size(), 2);
            EXPECT_EQ(comp.LODMeshes[0], AssetHandle(555555ULL));
            EXPECT_EQ(comp.LODMeshes[1], AssetHandle(777777ULL));
        }

        // 3. String path lookup via AssetRegistry
        {
            AssetMetadata mockMeta;
            mockMeta.Handle = AssetHandle(0xABCDEF12345678ULL);
            mockMeta.FilePath = "assets/models/TestReflectionMesh.obj";
            mockMeta.Name = "TestReflectionMesh";
            mockMeta.Type = AssetType::Mesh;
            AssetRegistry::RegisterAsset(mockMeta);

            nlohmann::json j;
            j["MeshData"] = "assets/models/TestReflectionMesh.obj";
            j["Material"] = "0";
            j["LODMeshes"] = nlohmann::json::array({ "assets/models/TestReflectionMesh.obj" });

            MeshRendererComponent comp;
            EXPECT_NO_THROW(Reflect::DeserializeFromJson(comp, j));
            EXPECT_EQ(comp.MeshData, mockMeta.Handle);
            EXPECT_EQ(comp.Material, AssetHandle(0));
            ASSERT_EQ(comp.LODMeshes.size(), 1);
            EXPECT_EQ(comp.LODMeshes[0], mockMeta.Handle);
        }

        // 4. Null and empty strings do not crash with type_error.302
        {
            nlohmann::json j;
            j["MeshData"] = nullptr;
            j["Material"] = "";

            MeshRendererComponent comp;
            EXPECT_NO_THROW(Reflect::DeserializeFromJson(comp, j));
            EXPECT_EQ(comp.MeshData, AssetHandle(0));
            EXPECT_EQ(comp.Material, AssetHandle(0));
        }
    }

    TEST(ReflectionUHTTest, IDComponentStringAndNumberUUIDDeserialization) {
        // Numeric UUID
        {
            nlohmann::json j;
            j["ID"] = 888888888888ULL;

            IDComponent idComp;
            EXPECT_NO_THROW(Reflect::DeserializeFromJson(idComp, j));
            EXPECT_EQ(idComp.ID, UUID(888888888888ULL));
        }

        // String UUID
        {
            nlohmann::json j;
            j["ID"] = "14695981039346656037";

            IDComponent idComp;
            EXPECT_NO_THROW(Reflect::DeserializeFromJson(idComp, j));
            EXPECT_EQ(idComp.ID, UUID(14695981039346656037ULL));
        }

        // Invalid or null UUID string
        {
            nlohmann::json j;
            j["ID"] = "null";

            IDComponent idComp;
            EXPECT_NO_THROW(Reflect::DeserializeFromJson(idComp, j));
            EXPECT_EQ(idComp.ID, UUID(0));
        }
    }

    TEST(ReflectionUHTTest, FieldIsAdvancedMetadata) {
        struct TestSample {
            float SimpleVal = 1.0f;
            float AdvancedVal = 42.0f;
        };

        auto f1 = Reflect::MakeField("SimpleVal", &TestSample::SimpleVal);
        EXPECT_FALSE(f1.IsAdvanced);

        auto f2 = Reflect::MakeField("AdvancedVal", &TestSample::AdvancedVal).Advanced();
        EXPECT_TRUE(f2.IsAdvanced);

        auto f3 = Reflect::MakeField("AdvancedVal2", &TestSample::AdvancedVal, true);
        EXPECT_TRUE(f3.IsAdvanced);

        // Verify SkySphereComponent advanced reflection
        bool foundMie = false;
        bool mieIsAdvanced = false;
        bool foundClouds = false;
        bool cloudsIsAdvanced = false;

        Reflect::ForEachField<SkySphereComponent>([&](const auto& field) {
            std::string name = field.Name;
            if (name == "MieScattering") {
                foundMie = true;
                mieIsAdvanced = field.IsAdvanced;
            } else if (name == "CloudsDensity") {
                foundClouds = true;
                cloudsIsAdvanced = field.IsAdvanced;
            }
        });

        EXPECT_TRUE(foundMie);
        EXPECT_TRUE(mieIsAdvanced);
        EXPECT_TRUE(foundClouds);
        EXPECT_FALSE(cloudsIsAdvanced);
    }

    TEST(EnvironmentPresetTest, PresetsAndProfileSharingRoundTrip) {
        auto scene = std::make_shared<Scene>();

        // 1. Apply each of the 4 ready presets
        EXPECT_TRUE(EnvironmentAtmosphereManager::ApplyNamedPreset(scene, "Sunny AAA Day"));
        entt::entity skyEnt = EnvironmentAtmosphereManager::FindSkySphere(scene);
        ASSERT_TRUE(skyEnt != entt::null);
        auto& sky1 = scene->GetRegistry().get<SkySphereComponent>(skyEnt);
        EXPECT_FLOAT_EQ(sky1.SunIntensity, 22.0f);

        EXPECT_TRUE(EnvironmentAtmosphereManager::ApplyNamedPreset(scene, "Cyberpunk Night"));
        auto& sky2 = scene->GetRegistry().get<SkySphereComponent>(skyEnt);
        EXPECT_FLOAT_EQ(sky2.SunIntensity, 0.5f);
        entt::entity ppEnt = EnvironmentAtmosphereManager::FindPostProcessVolume(scene);
        ASSERT_TRUE(ppEnt != entt::null);
        auto& pp2 = scene->GetRegistry().get<PostProcessVolumeComponent>(ppEnt);
        EXPECT_FLOAT_EQ(pp2.BloomIntensity, 1.20f);

        EXPECT_TRUE(EnvironmentAtmosphereManager::ApplyNamedPreset(scene, "Golden Hour Sunset"));
        auto& sky3 = scene->GetRegistry().get<SkySphereComponent>(skyEnt);
        EXPECT_FLOAT_EQ(sky3.SunIntensity, 18.0f);

        EXPECT_TRUE(EnvironmentAtmosphereManager::ApplyNamedPreset(scene, "Horror Fog"));
        auto& sky4 = scene->GetRegistry().get<SkySphereComponent>(skyEnt);
        EXPECT_FLOAT_EQ(sky4.MieScattering, 220e-6f);
        EXPECT_FLOAT_EQ(sky4.CloudsDensity, 0.95f);

        // 2. Save profile to test file
        std::string testProfilePath = "Saved/TestPostProcessProfile.json";
        EXPECT_TRUE(EnvironmentAtmosphereManager::SavePostProcessProfile(scene, testProfilePath));
        EXPECT_TRUE(std::filesystem::exists(testProfilePath));

        // 3. Mutate scene into Cyberpunk Night
        EXPECT_TRUE(EnvironmentAtmosphereManager::ApplyNamedPreset(scene, "Cyberpunk Night"));
        EXPECT_FLOAT_EQ(scene->GetRegistry().get<SkySphereComponent>(skyEnt).SunIntensity, 0.5f);

        // 4. Load saved profile (which was Horror Fog) and verify restored values!
        EXPECT_TRUE(EnvironmentAtmosphereManager::LoadPostProcessProfile(scene, testProfilePath));
        auto& restoredSky = scene->GetRegistry().get<SkySphereComponent>(skyEnt);
        EXPECT_FLOAT_EQ(restoredSky.MieScattering, 220e-6f);
        EXPECT_FLOAT_EQ(restoredSky.CloudsDensity, 0.95f);

        // Cleanup test profile file
        std::filesystem::remove(testProfilePath);
    }

} // namespace Engivix
