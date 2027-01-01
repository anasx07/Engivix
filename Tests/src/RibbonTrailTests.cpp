#include <gtest/gtest.h>
#include "Engivix/VFX/RibbonTrail.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include <fstream>
#include <sstream>
#include <vector>

using namespace Engivix;

TEST(RibbonTrailTests, AllSixPresetsAreValidAndDistinct) {
    const auto steel  = RibbonTrailBuilder::GetPresetStyle(RibbonTrailPreset::SwordSlash);
    const auto fire   = RibbonTrailBuilder::GetPresetStyle(RibbonTrailPreset::Fire);
    const auto frost  = RibbonTrailBuilder::GetPresetStyle(RibbonTrailPreset::Frost);
    const auto neon   = RibbonTrailBuilder::GetPresetStyle(RibbonTrailPreset::Neon);
    const auto arcane = RibbonTrailBuilder::GetPresetStyle(RibbonTrailPreset::Arcane);
    const auto blood  = RibbonTrailBuilder::GetPresetStyle(RibbonTrailPreset::Blood);

    EXPECT_NE(steel.MidColor, fire.MidColor);
    EXPECT_NE(fire.MidColor, frost.MidColor);
    EXPECT_NE(frost.MidColor, neon.MidColor);
    EXPECT_NE(neon.MidColor, arcane.MidColor);
    EXPECT_NE(arcane.MidColor, blood.MidColor);
    EXPECT_GE(fire.Layers, 1);
    EXPECT_LE(fire.Layers, 3);
    EXPECT_GT(arcane.Intensity, 0.5f);
}

TEST(RibbonTrailTests, FastSwingArcInterpolationAndFadeLifecycle) {
    RibbonTrailBuilder builder;
    builder.Reset();

    // Frame 1: blade pointing straight up
    builder.Update(0.016f, true, {0,0,0}, {0,1,0}, 0.30f);
    EXPECT_FALSE(builder.IsVisible());

    // Frame 2: sudden 90-degree swing — arc interpolation must insert intermediate samples (3-deg steps)
    builder.Update(0.016f, true, {0,0,0}, {1,0,0}, 0.30f);
    EXPECT_TRUE(builder.IsVisible());
    EXPECT_GT(builder.GetSampleCount(), 4u);

    std::vector<RibbonTrailVertex> verts;
    std::vector<uint32_t> indices;
    builder.BuildGeometry(0.9f, 1.3f, verts, indices);
    EXPECT_EQ(verts.size(), builder.GetSampleCount() * 2u);
    EXPECT_EQ(indices.size(), (builder.GetSampleCount() - 1u) * 6u);

    // Stop emitting: ribbon enters breakup fade and disappears after Lifetime
    builder.Update(0.15f, false, {0,0,0}, {1,0,0}, 0.30f);
    EXPECT_GT(builder.GetFade(), 0.3f);
    EXPECT_TRUE(builder.IsVisible());

    builder.Update(0.25f, false, {0,0,0}, {1,0,0}, 0.30f);
    EXPECT_GE(builder.GetFade(), 1.0f);
    EXPECT_FALSE(builder.IsVisible());
}

TEST(RibbonTrailTests, LoadsRealRigmatikArcaneTrailJsonIfPresent) {
    const std::string path = "FreeGameAssets/Rigmatik_Free_Slash_VFX_Pack_v1.3/Slashes/Arcane_Sword_Trail/Godot/arcane_trail.json";
    std::ifstream probe(path);
    if (!probe.is_open()) {
        GTEST_SKIP() << "Rigmatik sample pack not found in working directory.";
    }
    probe.close();

    RibbonTrailStyle style;
    ASSERT_TRUE(RibbonTrailBuilder::LoadRigmatikTrailJson(path, style));
    EXPECT_EQ(style.Layers, 3);
    EXPECT_NEAR(style.Reach, 1.35f, 1e-3f);
    EXPECT_NEAR(style.Intensity, 1.50f, 1e-3f);
    EXPECT_NEAR(style.MidColor.r, 0x7C / 255.0f, 1e-2f);
}

TEST(RibbonTrailTests, RibbonTrailShaderCompilesCleanlyOnD3D12) {
    std::ifstream f("EngineContent/Shaders/NVRHI/RibbonTrail.hlsl");
    if (!f.is_open()) {
        f.open("build-ninja/bin/EngineContent/Shaders/NVRHI/RibbonTrail.hlsl");
    }
    ASSERT_TRUE(f.is_open()) << "RibbonTrail.hlsl not found";
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string src = ss.str();

    ShaderCompileOptions vsOpt;
    vsOpt.source = src; vsOpt.entryPoint = "VSMain"; vsOpt.stage = nvrhi::ShaderType::Vertex;
    vsOpt.targetBackend = NVRHIBackend::D3D12; vsOpt.debugName = "RibbonTrail_VS_Test";
    EXPECT_TRUE(NVRHIShaderCompiler::Compile(vsOpt).success);

    ShaderCompileOptions psOpt;
    psOpt.source = src; psOpt.entryPoint = "PSMain"; psOpt.stage = nvrhi::ShaderType::Pixel;
    psOpt.targetBackend = NVRHIBackend::D3D12; psOpt.debugName = "RibbonTrail_PS_Test";
    EXPECT_TRUE(NVRHIShaderCompiler::Compile(psOpt).success);
}
