#include <gtest/gtest.h>
#include "Engivix/Renderer/NVRHI/NeDOClothSolver.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Scene/Components.h"

#include <filesystem>
#include <vector>

using namespace Engivix;

TEST(NeDOClothTests, BuildEdgesFromTrianglesDeduplicatesAndMeasuresRestLength) {
    // 1x1 quad split into 2 triangles: 4 perimeter edges + 1 shared diagonal = 5 unique edges
    std::vector<glm::vec3> verts = {
        { 0.0f, 1.0f, 0.0f },
        { 1.0f, 1.0f, 0.0f },
        { 0.0f, 0.0f, 0.0f },
        { 1.0f, 0.0f, 0.0f }
    };
    std::vector<uint32_t> indices = {
        0, 1, 2,
        1, 3, 2
    };

    auto edges = NeDOClothSolver::BuildEdgesFromTriangles(verts, indices);
    EXPECT_EQ(edges.size(), 5u);

    int unitEdges = 0;
    int diagEdges = 0;
    for (const auto& e : edges) {
        if (std::abs(e.RestLength - 1.0f) < 1e-4f) unitEdges++;
        else if (std::abs(e.RestLength - std::sqrt(2.0f)) < 1e-4f) diagEdges++;
    }
    EXPECT_EQ(unitEdges, 4);
    EXPECT_EQ(diagEdges, 1);
}

TEST(NeDOClothTests, ClothComponentDefaultsAreValid) {
    ClothComponent cloth;
    EXPECT_TRUE(cloth.Enabled);
    EXPECT_TRUE(cloth.WeightsPath.empty());
    EXPECT_GT(cloth.SolverIterations, 0u);
    EXPECT_GT(cloth.Substeps, 0u);
    EXPECT_LT(cloth.Gravity.y, 0.0f);
}

TEST(NeDOClothTests, GPUClothStepXPBDAndNeuralModes) {
    auto& devMgr = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig cfg;
    cfg.backend = NVRHIBackend::D3D12;
    cfg.enableValidation = true;
    cfg.width = 128;
    cfg.height = 128;
    cfg.windowHandle = nullptr;

    if (!devMgr.Init(cfg) || !devMgr.GetDevice()) {
        GTEST_SKIP() << "Headless D3D12 NVRHI device unavailable on this machine.";
    }

    nvrhi::IDevice* dev = devMgr.GetDevice();
    NeDOClothSolver solver;
    ASSERT_TRUE(solver.Initialize(dev).has_value());
    EXPECT_FALSE(solver.HasNeuralWeights());

    // 1x1 cloth hanging at y=2..1, top two vertices (0, 1) pinned
    std::vector<glm::vec3> verts = {
        { 0.0f, 2.0f, 0.0f },
        { 1.0f, 2.0f, 0.0f },
        { 0.0f, 1.0f, 0.0f },
        { 1.0f, 1.0f, 0.0f }
    };
    std::vector<uint32_t> indices = { 0, 1, 2, 1, 3, 2 };
    std::vector<uint32_t> pinned = { 0, 1 };

    nvrhi::CommandListHandle cl = dev->createCommandList();
    ASSERT_NE(cl, nullptr);

    cl->open();
    ASSERT_TRUE(solver.CreateClothMesh(cl.Get(), verts, indices, pinned).has_value());
    EXPECT_EQ(solver.GetVertexCount(), 4u);
    EXPECT_EQ(solver.GetEdgeCount(), 5u);

    NeDOClothStepParams params;
    params.DeltaTime = 1.0f / 60.0f;
    params.SolverIterations = 4;
    params.Substeps = 2;
    params.FloorHeight = 0.0f;
    params.FloorCollisionEnabled = true;

    // 1. Run XPBD fallback mode
    solver.Step(cl.Get(), params);

    // 2. Save & load .nedo weights file and run neural mode
    const std::string tempPath = (std::filesystem::temp_directory_path() / "engivix_test_cloth.nedo").string();
    NeDOWeightsHeader header{};
    header.HiddenDim = 32;
    header.NumMessagePassingLayers = 2;
    std::vector<float> weights = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f,
        0.1f, 0.1f, 0.1f
    };
    ASSERT_TRUE(NeDOClothSolver::SaveWeightsToFile(tempPath, header, weights).has_value());
    ASSERT_TRUE(solver.LoadWeightsFromFile(cl.Get(), tempPath).has_value());
    EXPECT_TRUE(solver.HasNeuralWeights());

    solver.Step(cl.Get(), params);

    // Readback positions to verify pinned vertices stayed fixed and free vertices stayed above floor
    nvrhi::BufferDesc stagingDesc;
    stagingDesc.byteSize = verts.size() * sizeof(glm::vec4);
    stagingDesc.cpuAccess = nvrhi::CpuAccessMode::Read;
    stagingDesc.debugName = "NeDOCloth_Readback";
    nvrhi::BufferHandle staging = dev->createBuffer(stagingDesc);
    ASSERT_NE(staging, nullptr);

    cl->copyBuffer(staging.Get(), 0, solver.GetPositionsBuffer(), 0, stagingDesc.byteSize);
    cl->close();
    dev->executeCommandList(cl.Get());
    dev->waitForIdle();

    const auto* mapped = static_cast<const glm::vec4*>(dev->mapBuffer(staging.Get(), nvrhi::CpuAccessMode::Read));
    ASSERT_NE(mapped, nullptr);

    // Pinned vertices (0, 1) must not move
    EXPECT_NEAR(mapped[0].x, 0.0f, 1e-4f);
    EXPECT_NEAR(mapped[0].y, 2.0f, 1e-4f);
    EXPECT_NEAR(mapped[1].x, 1.0f, 1e-4f);
    EXPECT_NEAR(mapped[1].y, 2.0f, 1e-4f);

    // Free vertices (2, 3) should stay finite and above floor
    EXPECT_TRUE(std::isfinite(mapped[2].y));
    EXPECT_TRUE(std::isfinite(mapped[3].y));
    EXPECT_GE(mapped[2].y, params.FloorHeight - 1e-4f);
    EXPECT_GE(mapped[3].y, params.FloorHeight - 1e-4f);

    dev->unmapBuffer(staging.Get());
    std::error_code ec;
    std::filesystem::remove(tempPath, ec);

    solver.Shutdown();
    devMgr.Shutdown();
}
