#include <gtest/gtest.h>
#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include <filesystem>
#include <fstream>

using namespace Engivix;

TEST(PhysicalMaterialTests, SurfaceTypeConversions) {
    EXPECT_EQ(PhysicalSurfaceToString(EPhysicalSurface::Wood), "Wood");
    EXPECT_EQ(PhysicalSurfaceToString(EPhysicalSurface::Stone), "Stone");
    EXPECT_EQ(PhysicalSurfaceToString(EPhysicalSurface::Metal), "Metal");
    EXPECT_EQ(PhysicalSurfaceToString(EPhysicalSurface::Dirt), "Dirt");
    EXPECT_EQ(PhysicalSurfaceToString(EPhysicalSurface::Flesh), "Flesh");
    EXPECT_EQ(PhysicalSurfaceToString(EPhysicalSurface::Glass), "Glass");
    EXPECT_EQ(PhysicalSurfaceToString(EPhysicalSurface::Water), "Water");
    EXPECT_EQ(PhysicalSurfaceToString(EPhysicalSurface::Default), "Default");

    EXPECT_EQ(StringToPhysicalSurface("Wood"), EPhysicalSurface::Wood);
    EXPECT_EQ(StringToPhysicalSurface("Stone"), EPhysicalSurface::Stone);
    EXPECT_EQ(StringToPhysicalSurface("Metal"), EPhysicalSurface::Metal);
    EXPECT_EQ(StringToPhysicalSurface("Dirt"), EPhysicalSurface::Dirt);
    EXPECT_EQ(StringToPhysicalSurface("Flesh"), EPhysicalSurface::Flesh);
    EXPECT_EQ(StringToPhysicalSurface("Glass"), EPhysicalSurface::Glass);
    EXPECT_EQ(StringToPhysicalSurface("Water"), EPhysicalSurface::Water);
    EXPECT_EQ(StringToPhysicalSurface("Unknown"), EPhysicalSurface::Default);
}

TEST(PhysicalMaterialTests, MatrixCommutativity) {
    auto& matrix = PhysicalImpactMatrix::Get();
    matrix.ResetDefaults();

    // Verify key symmetry
    uint16_t keyWS = PhysicalImpactMatrix::MakePairKey(EPhysicalSurface::Wood, EPhysicalSurface::Stone);
    uint16_t keySW = PhysicalImpactMatrix::MakePairKey(EPhysicalSurface::Stone, EPhysicalSurface::Wood);
    EXPECT_EQ(keyWS, keySW);

    // Verify GetImpactCue symmetry
    PhysicalImpactCue cue1 = matrix.GetImpactCue(EPhysicalSurface::Wood, EPhysicalSurface::Stone);
    PhysicalImpactCue cue2 = matrix.GetImpactCue(EPhysicalSurface::Stone, EPhysicalSurface::Wood);
    EXPECT_EQ(cue1.SoundPath, cue2.SoundPath);
    EXPECT_EQ(cue1.SoundPath, "EngineContent/Sounds/Impact_Wood_Stone.wav");

    // Custom override commutative test
    PhysicalImpactCue customCue;
    customCue.SoundPath = "Custom/Sound_Hit.wav";
    customCue.BaseVolume = 0.77f;
    customCue.BasePitch = 1.15f;

    matrix.SetImpactCue(EPhysicalSurface::Metal, EPhysicalSurface::Glass, customCue);
    PhysicalImpactCue fetched = matrix.GetImpactCue(EPhysicalSurface::Glass, EPhysicalSurface::Metal);
    EXPECT_EQ(fetched.SoundPath, "Custom/Sound_Hit.wav");
    EXPECT_FLOAT_EQ(fetched.BaseVolume, 0.77f);
    EXPECT_FLOAT_EQ(fetched.BasePitch, 1.15f);

    matrix.ResetDefaults();
}

TEST(PhysicalMaterialTests, VelocityDynamicScaling) {
    auto& matrix = PhysicalImpactMatrix::Get();
    matrix.ResetDefaults();

    float minVel = 1.0f;
    float maxVel = 10.0f;

    // Sub-threshold impact (relative velocity < minVelocity)
    auto quietHit = matrix.EvaluateImpact(EPhysicalSurface::Wood, EPhysicalSurface::Stone, 0.5f, minVel, maxVel);
    EXPECT_FALSE(quietHit.ShouldPlay);

    // Gentle tap at exactly minVelocity
    auto tapHit = matrix.EvaluateImpact(EPhysicalSurface::Wood, EPhysicalSurface::Stone, 1.0f, minVel, maxVel);
    EXPECT_TRUE(tapHit.ShouldPlay);
    EXPECT_NEAR(tapHit.Volume, 0.25f, 0.05f);
    EXPECT_NEAR(tapHit.Pitch, 0.95f, 0.05f);

    // High velocity slam at maxVelocity
    auto slamHit = matrix.EvaluateImpact(EPhysicalSurface::Wood, EPhysicalSurface::Stone, 10.0f, minVel, maxVel);
    EXPECT_TRUE(slamHit.ShouldPlay);
    EXPECT_NEAR(slamHit.Volume, 1.0f, 0.05f);
    EXPECT_NEAR(slamHit.Pitch, 1.05f, 0.05f);

    // Extreme drop beyond maxVelocity (capped at 1.0f volume)
    auto extremeHit = matrix.EvaluateImpact(EPhysicalSurface::Wood, EPhysicalSurface::Stone, 25.0f, minVel, maxVel);
    EXPECT_TRUE(extremeHit.ShouldPlay);
    EXPECT_LE(extremeHit.Volume, 1.0f);
}

TEST(PhysicalMaterialTests, AudioFileGeneration) {
    std::string testDir = "build/test_generated_sounds";
    std::filesystem::remove_all(testDir);

    PhysicalImpactMatrix::EnsureDefaultAudioFilesExist(testDir);

    std::vector<std::string> expectedFiles = {
        "Impact_Wood.wav",
        "Impact_Stone.wav",
        "Impact_Metal.wav",
        "Impact_Dirt.wav",
        "Impact_Wood_Stone.wav",
        "Impact_Wood_Metal.wav",
        "Impact_Wood_Dirt.wav",
        "Impact_Metal_Stone.wav"
    };

    for (const auto& file : expectedFiles) {
        std::filesystem::path p = std::filesystem::path(testDir) / file;
        EXPECT_TRUE(std::filesystem::exists(p)) << "Missing generated WAV: " << file;
        EXPECT_GT(std::filesystem::file_size(p), 1000u) << "WAV file too small: " << file;

        // Verify RIFF WAVE header
        std::ifstream in(p.string(), std::ios::binary);
        char header[12];
        in.read(header, 12);
        EXPECT_EQ(std::string(header, 4), "RIFF");
        EXPECT_EQ(std::string(header + 8, 4), "WAVE");
    }

    std::filesystem::remove_all(testDir);
}

TEST(PhysicalMaterialTests, MatrixSaveLoadRoundtrip) {
    auto& matrix = PhysicalImpactMatrix::Get();
    matrix.ResetDefaults();

    PhysicalImpactCue customCue;
    customCue.SoundPath = "EngineContent/Sounds/Impact_CustomTest.wav";
    customCue.BaseVolume = 0.88f;
    customCue.BasePitch = 1.22f;
    customCue.PitchVariation = 0.08f;
    matrix.SetImpactCue(EPhysicalSurface::Metal, EPhysicalSurface::Water, customCue);

    std::string testJson = "build/test_physical_materials.json";
    EXPECT_TRUE(matrix.SaveToFile(testJson));
    EXPECT_TRUE(std::filesystem::exists(testJson));

    matrix.ResetDefaults();
    EXPECT_NE(matrix.GetImpactCue(EPhysicalSurface::Metal, EPhysicalSurface::Water).SoundPath,
              "EngineContent/Sounds/Impact_CustomTest.wav");

    EXPECT_TRUE(matrix.LoadFromFile(testJson));
    PhysicalImpactCue loadedCue = matrix.GetImpactCue(EPhysicalSurface::Water, EPhysicalSurface::Metal);
    EXPECT_EQ(loadedCue.SoundPath, "EngineContent/Sounds/Impact_CustomTest.wav");
    EXPECT_FLOAT_EQ(loadedCue.BaseVolume, 0.88f);
    EXPECT_FLOAT_EQ(loadedCue.BasePitch, 1.22f);

    std::filesystem::remove(testJson);
    matrix.ResetDefaults();
}

TEST(PhysicalMaterialTests, ECSIntegration) {
    auto scene = std::make_shared<Scene>();
    Entity crate = scene->CreateEntity("TestCrate");

    auto& pm = crate.AddComponent<PhysicalMaterialComponent>(EPhysicalSurface::Wood);
    pm.Friction = 0.55f;
    pm.Restitution = 0.18f;
    pm.Density = 200.0f;

    auto& impact = crate.AddComponent<PhysicsImpactSoundComponent>();
    impact.SurfaceType = EPhysicalSurface::Wood;
    impact.MinImpactVelocity = 0.8f;
    impact.MaxImpactVelocity = 15.0f;

    EXPECT_TRUE(crate.HasComponent<PhysicalMaterialComponent>());
    EXPECT_TRUE(crate.HasComponent<PhysicsImpactSoundComponent>());

    EXPECT_EQ(crate.GetComponent<PhysicalMaterialComponent>().SurfaceType, EPhysicalSurface::Wood);
    EXPECT_FLOAT_EQ(crate.GetComponent<PhysicalMaterialComponent>().Friction, 0.55f);
    EXPECT_FLOAT_EQ(crate.GetComponent<PhysicalMaterialComponent>().Restitution, 0.18f);

    EXPECT_EQ(crate.GetComponent<PhysicsImpactSoundComponent>().SurfaceType, EPhysicalSurface::Wood);
    EXPECT_FLOAT_EQ(crate.GetComponent<PhysicsImpactSoundComponent>().MinImpactVelocity, 0.8f);
    EXPECT_FLOAT_EQ(crate.GetComponent<PhysicsImpactSoundComponent>().MaxImpactVelocity, 15.0f);
}
