#include <gtest/gtest.h>
#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/Gameplay/FirstPersonRigScript.h"
#include <filesystem>
#include <fstream>
#include <vector>
#include <set>
#include <cmath>

using namespace Engivix;

TEST(SurfaceFootstepAudioTests, ProceduralAudioFilesGeneration) {
    std::string testDir = "build/test_generated_footstep_sounds";
    std::filesystem::remove_all(testDir);

    PhysicalImpactMatrix::EnsureDefaultAudioFilesExist(testDir);

    std::vector<std::string> expectedFiles = {
        "Footstep_Wood.wav",
        "Footstep_Stone.wav",
        "Footstep_Metal.wav",
        "Footstep_Dirt.wav",
        "Footstep_Water.wav",
        "Footstep.wav",
        "Impact_Wood.wav",
        "Impact_Stone.wav",
        "Impact_Metal.wav",
        "Impact_Dirt.wav"
    };

    for (const auto& file : expectedFiles) {
        std::filesystem::path p = std::filesystem::path(testDir) / file;
        EXPECT_TRUE(std::filesystem::exists(p)) << "Missing generated footstep WAV: " << file;
        EXPECT_GT(std::filesystem::file_size(p), 1000u) << "Footstep WAV file too small: " << file;

        // Verify standard RIFF WAVE header
        std::ifstream in(p.string(), std::ios::binary);
        char header[12];
        in.read(header, 12);
        EXPECT_EQ(std::string(header, 4), "RIFF");
        EXPECT_EQ(std::string(header + 8, 4), "WAVE");
    }

    std::filesystem::remove_all(testDir);
}

TEST(SurfaceFootstepAudioTests, DefaultFootstepMappings) {
    auto& matrix = PhysicalImpactMatrix::Get();
    matrix.ResetDefaults();

    EXPECT_NE(matrix.GetFootstepCue(EPhysicalSurface::Wood).SoundPath.find("Footstep_Wood.wav"), std::string::npos);
    EXPECT_NE(matrix.GetFootstepCue(EPhysicalSurface::Stone).SoundPath.find("Footstep_Stone.wav"), std::string::npos);
    EXPECT_NE(matrix.GetFootstepCue(EPhysicalSurface::Metal).SoundPath.find("Footstep_Metal.wav"), std::string::npos);
    EXPECT_NE(matrix.GetFootstepCue(EPhysicalSurface::Dirt).SoundPath.find("Footstep_Dirt.wav"), std::string::npos);
    EXPECT_NE(matrix.GetFootstepCue(EPhysicalSurface::Water).SoundPath.find("Footstep_Water.wav"), std::string::npos);
    EXPECT_NE(matrix.GetFootstepCue(EPhysicalSurface::Default).SoundPath.find("Footstep.wav"), std::string::npos);
}

TEST(SurfaceFootstepAudioTests, PitchVariationStochasticity) {
    auto& matrix = PhysicalImpactMatrix::Get();
    matrix.ResetDefaults();

    float minPitch = 999.0f;
    float maxPitch = -999.0f;
    std::set<int> quantizedPitches;

    for (int i = 0; i < 50; ++i) {
        auto eval = matrix.EvaluateFootstep(EPhysicalSurface::Dirt, false);
        EXPECT_TRUE(eval.ShouldPlay);
        EXPECT_GE(eval.Pitch, 0.84f);
        EXPECT_LE(eval.Pitch, 1.10f);

        if (eval.Pitch < minPitch) minPitch = eval.Pitch;
        if (eval.Pitch > maxPitch) maxPitch = eval.Pitch;

        quantizedPitches.insert(static_cast<int>(eval.Pitch * 1000.0f));
    }

    // Must exhibit natural subtle random pitch variance rather than static constant pitch
    EXPECT_GT(maxPitch - minPitch, 0.02f);
    EXPECT_GT(quantizedPitches.size(), 5u);
}

TEST(SurfaceFootstepAudioTests, SprintingIncreasesFootstepVolume) {
    auto& matrix = PhysicalImpactMatrix::Get();
    matrix.ResetDefaults();

    auto walkEval = matrix.EvaluateFootstep(EPhysicalSurface::Stone, false);
    auto sprintEval = matrix.EvaluateFootstep(EPhysicalSurface::Stone, true);

    EXPECT_TRUE(walkEval.ShouldPlay);
    EXPECT_TRUE(sprintEval.ShouldPlay);
    EXPECT_GT(sprintEval.Volume, walkEval.Volume);
    EXPECT_NEAR(sprintEval.Volume, walkEval.Volume * 1.35f, 0.05f);
}

TEST(SurfaceFootstepAudioTests, LandingImpactEvaluation) {
    auto& matrix = PhysicalImpactMatrix::Get();
    matrix.ResetDefaults();

    // Very gentle landing below threshold
    auto gentleLand = matrix.EvaluateLanding(EPhysicalSurface::Wood, 0.3f);
    EXPECT_FALSE(gentleLand.ShouldPlay);

    // Normal jump landing
    auto normalLand = matrix.EvaluateLanding(EPhysicalSurface::Wood, 4.0f);
    EXPECT_TRUE(normalLand.ShouldPlay);
    EXPECT_GT(normalLand.Volume, 0.4f);
    EXPECT_NE(normalLand.SoundPath.find("Wood"), std::string::npos);

    // High fall landing
    auto hardLand = matrix.EvaluateLanding(EPhysicalSurface::Wood, 12.0f);
    EXPECT_TRUE(hardLand.ShouldPlay);
    EXPECT_GT(hardLand.Volume, normalLand.Volume);
    EXPECT_LE(hardLand.Volume, 1.0f);
}

TEST(SurfaceFootstepAudioTests, SerializationRoundtripWithFootsteps) {
    auto& matrix = PhysicalImpactMatrix::Get();
    matrix.ResetDefaults();

    FootstepAudioCue customCue;
    customCue.SoundPath = "Custom/Footstep_CustomGravel.wav";
    customCue.BaseVolume = 0.92f;
    customCue.BasePitch = 0.98f;
    customCue.PitchVariation = 0.06f;
    matrix.SetFootstepCue(EPhysicalSurface::Dirt, customCue);

    std::string testJson = "build/test_footstep_serialization.json";
    EXPECT_TRUE(matrix.SaveToFile(testJson));
    EXPECT_TRUE(std::filesystem::exists(testJson));

    matrix.ResetDefaults();
    EXPECT_NE(matrix.GetFootstepCue(EPhysicalSurface::Dirt).SoundPath, "Custom/Footstep_CustomGravel.wav");

    EXPECT_TRUE(matrix.LoadFromFile(testJson));
    FootstepAudioCue loaded = matrix.GetFootstepCue(EPhysicalSurface::Dirt);
    EXPECT_EQ(loaded.SoundPath, "Custom/Footstep_CustomGravel.wav");
    EXPECT_FLOAT_EQ(loaded.BaseVolume, 0.92f);
    EXPECT_FLOAT_EQ(loaded.BasePitch, 0.98f);
    EXPECT_FLOAT_EQ(loaded.PitchVariation, 0.06f);

    std::filesystem::remove(testJson);
    matrix.ResetDefaults();
}

TEST(SurfaceFootstepAudioTests, RaycastDetectsPhysicalMaterial) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    // Helper to spawn a ground slab with collision and physical material
    auto createGroundSlab = [&](const std::string& name, const glm::vec3& pos, EPhysicalSurface surface) {
        Entity slab = scene->CreateEntity(name);
        auto& tc = slab.GetComponent<TransformComponent>();
        tc.Translation = pos;
        tc.Scale = glm::vec3(1.0f);

        auto& bc = slab.AddComponent<BoxColliderComponent>();
        bc.Size = glm::vec3(4.0f, 0.5f, 4.0f);

        auto& rb = slab.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Static;
        rb.GravityEnabled = false;

        slab.AddComponent<PhysicalMaterialComponent>(surface);
        return slab;
    };

    createGroundSlab("WoodFloor",  glm::vec3(0.0f, 0.0f, 0.0f),  EPhysicalSurface::Wood);
    createGroundSlab("StoneFloor", glm::vec3(10.0f, 0.0f, 0.0f), EPhysicalSurface::Stone);
    createGroundSlab("MetalFloor", glm::vec3(20.0f, 0.0f, 0.0f), EPhysicalSurface::Metal);
    createGroundSlab("DirtFloor",  glm::vec3(30.0f, 0.0f, 0.0f), EPhysicalSurface::Dirt);

    scene->OnRuntimeStart();

    // Query 1: Over WoodFloor (y = 1.0f downwards)
    EPhysicalSurface detectedWood = DetectSurfaceAtPosition(scene.get(), glm::vec3(0.0f, 1.0f, 0.0f), 2.5f);
    EXPECT_EQ(detectedWood, EPhysicalSurface::Wood);

    // Query 2: Over StoneFloor
    EPhysicalSurface detectedStone = DetectSurfaceAtPosition(scene.get(), glm::vec3(10.0f, 1.0f, 0.0f), 2.5f);
    EXPECT_EQ(detectedStone, EPhysicalSurface::Stone);

    // Query 3: Over MetalFloor
    EPhysicalSurface detectedMetal = DetectSurfaceAtPosition(scene.get(), glm::vec3(20.0f, 1.0f, 0.0f), 2.5f);
    EXPECT_EQ(detectedMetal, EPhysicalSurface::Metal);

    // Query 4: Over DirtFloor
    EPhysicalSurface detectedDirt = DetectSurfaceAtPosition(scene.get(), glm::vec3(30.0f, 1.0f, 0.0f), 2.5f);
    EXPECT_EQ(detectedDirt, EPhysicalSurface::Dirt);

    // Query 5: Over empty air (far away) -> fallback to Default
    EPhysicalSurface detectedEmpty = DetectSurfaceAtPosition(scene.get(), glm::vec3(100.0f, 1.0f, 0.0f), 2.5f);
    EXPECT_EQ(detectedEmpty, EPhysicalSurface::Default);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

TEST(SurfaceFootstepAudioTests, ThirdPersonCharacterScriptAlternatingFootsteps) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    // Wood floor slab
    Entity floor = scene->CreateEntity("PlaygroundFloor");
    auto& floorTc = floor.GetComponent<TransformComponent>();
    floorTc.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    floorTc.Scale = glm::vec3(1.0f);
    auto& bc = floor.AddComponent<BoxColliderComponent>();
    bc.Size = glm::vec3(10.0f, 0.5f, 10.0f);
    auto& rb = floor.AddComponent<RigidbodyComponent>();
    rb.Type = RigidbodyComponent::BodyType::Static;
    floor.AddComponent<PhysicalMaterialComponent>(EPhysicalSurface::Wood);

    // Character entity
    Entity charEnt = scene->CreateEntity("TestThirdPersonPlayer");
    auto& charTc = charEnt.GetComponent<TransformComponent>();
    charTc.Translation = glm::vec3(0.0f, 1.0f, 0.0f);

    auto& nsc = charEnt.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    charEnt.AddComponent<AudioSourceComponent>();

    scene->OnRuntimeStart();

    auto* script = static_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);

    // Trigger Left Footstep
    script->PlayFootstepAudio(false);
    auto& asc = charEnt.GetComponent<AudioSourceComponent>();
    EXPECT_NE(asc.SoundPath.find("Footstep_Wood.wav"), std::string::npos);
    EXPECT_EQ(script->CurrentGroundSurface, EPhysicalSurface::Wood);
    EXPECT_TRUE(asc.IsPlaying);

    // Trigger Right Footstep
    script->PlayFootstepAudio(true);
    EXPECT_NE(asc.SoundPath.find("Footstep_Wood.wav"), std::string::npos);
    EXPECT_TRUE(asc.IsPlaying);

    // Trigger Landing Impact
    script->PlayLandingAudio(5.5f);
    EXPECT_NE(asc.SoundPath.find("Wood"), std::string::npos);
    EXPECT_TRUE(asc.IsPlaying);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

TEST(SurfaceFootstepAudioTests, FirstPersonRigScriptFootstepsAndLanding) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    // Metal floor slab
    Entity floor = scene->CreateEntity("MetalFloor");
    auto& floorTc = floor.GetComponent<TransformComponent>();
    floorTc.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    floorTc.Scale = glm::vec3(1.0f);
    auto& bc = floor.AddComponent<BoxColliderComponent>();
    bc.Size = glm::vec3(10.0f, 0.5f, 10.0f);
    auto& rb = floor.AddComponent<RigidbodyComponent>();
    rb.Type = RigidbodyComponent::BodyType::Static;
    floor.AddComponent<PhysicalMaterialComponent>(EPhysicalSurface::Metal);

    // FPS player entity
    Entity fpsEnt = scene->CreateEntity("TestFPSRig");
    auto& fpsTc = fpsEnt.GetComponent<TransformComponent>();
    fpsTc.Translation = glm::vec3(0.0f, 1.0f, 0.0f);

    auto& nsc = fpsEnt.AddComponent<NativeScriptComponent>();
    nsc.Bind<FirstPersonRigScript>();

    fpsEnt.AddComponent<AudioSourceComponent>();

    scene->OnRuntimeStart();

    auto* script = static_cast<FirstPersonRigScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);

    // Trigger footstep on metal floor
    script->PlayFootstepAudio(false);
    auto& asc = fpsEnt.GetComponent<AudioSourceComponent>();
    EXPECT_NE(asc.SoundPath.find("Footstep_Metal.wav"), std::string::npos);
    EXPECT_EQ(script->CurrentGroundSurface, EPhysicalSurface::Metal);

    // Trigger landing on metal floor
    script->PlayLandingAudio(6.0f);
    EXPECT_NE(asc.SoundPath.find("Metal"), std::string::npos);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}
