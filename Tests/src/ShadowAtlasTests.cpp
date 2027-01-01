#include <gtest/gtest.h>
#include "Engivix/Renderer/NVRHI/ShadowAtlas.h"
#include <unordered_set>
#include <vector>

using Engivix::DynamicShadowAtlas;

namespace {
    bool TilesOverlap(const DynamicShadowAtlas::TileAllocation& a, const DynamicShadowAtlas::TileAllocation& b) {
        if (!a.valid || !b.valid) return false;
        const bool sepX = (a.x + a.size <= b.x) || (b.x + b.size <= a.x);
        const bool sepY = (a.y + a.size <= b.y) || (b.y + b.size <= a.y);
        return !(sepX || sepY);
    }
}

TEST(ShadowAtlasTests, AllocateTile_NoOverlapAndHalfTexelInset) {
    DynamicShadowAtlas atlas(4096);
    std::vector<DynamicShadowAtlas::TileAllocation> allocated;

    // Mix of Spot (single tiles) and varying sizes.
    const uint32_t requests[] = {
        512, 512, 256, 256, 128, 512, 128, 256, 512, 128, 128, 256, 512, 512, 256, 128
    };
    for (uint32_t sz : requests) {
        auto tile = atlas.AllocateTile(sz);
        ASSERT_TRUE(tile.valid);
        EXPECT_EQ(tile.size, sz);
        EXPECT_LE(tile.x + tile.size, atlas.GetAtlasSize());
        EXPECT_LE(tile.y + tile.size, atlas.GetAtlasSize());

        // Verify exact half-texel UV inset (prevents PCF bleeding across neighbor tiles).
        const float invAtlas = 1.0f / static_cast<float>(atlas.GetAtlasSize());
        const float pad = 0.5f * invAtlas;
        EXPECT_NEAR(tile.uvRect.x, static_cast<float>(tile.x) * invAtlas + pad, 1e-6f);
        EXPECT_NEAR(tile.uvRect.y, static_cast<float>(tile.y) * invAtlas + pad, 1e-6f);
        EXPECT_NEAR(tile.uvRect.z, static_cast<float>(tile.size) * invAtlas - 2.0f * pad, 1e-6f);
        EXPECT_NEAR(tile.uvRect.w, static_cast<float>(tile.size) * invAtlas - 2.0f * pad, 1e-6f);

        for (const auto& prev : allocated) {
            EXPECT_FALSE(TilesOverlap(prev, tile));
        }
        allocated.push_back(tile);
    }

    EXPECT_GT(atlas.GetOccupancyRatio(), 0.0f);
    EXPECT_LT(atlas.GetOccupancyRatio(), 1.0f);
}

TEST(ShadowAtlasTests, AllocatePointLight_SixFacesDegradeAndRollbackCleanly) {
    // Small 1024x1024 atlas (8x8 base cells of 128x128 = 64 cells total).
    DynamicShadowAtlas atlas(1024);

    // 512x512 needs 4x4 = 16 cells per face -> 6 faces = 96 cells (impossible in 64 cells).
    // Must cleanly roll back 512 attempt and degrade to 256x256 (2x2 = 4 cells -> 24 cells).
    DynamicShadowAtlas::TileAllocation faces1[6];
    uint32_t actual1 = 0;
    ASSERT_TRUE(atlas.AllocatePointLight(512, faces1, actual1));
    EXPECT_EQ(actual1, 256u);
    EXPECT_EQ(atlas.GetUsedCellCount(), 24u);
    for (int f = 0; f < 6; ++f) {
        ASSERT_TRUE(faces1[f].valid);
        EXPECT_EQ(faces1[f].size, 256u);
        for (int g = f + 1; g < 6; ++g) {
            EXPECT_FALSE(TilesOverlap(faces1[f], faces1[g]));
        }
    }

    // Second point light at 256x256 consumes another 24 cells -> 48/64 used.
    DynamicShadowAtlas::TileAllocation faces2[6];
    uint32_t actual2 = 0;
    ASSERT_TRUE(atlas.AllocatePointLight(256, faces2, actual2));
    EXPECT_EQ(actual2, 256u);
    EXPECT_EQ(atlas.GetUsedCellCount(), 48u);

    // Third point light degrades cleanly to 128x128 (6 cells -> 54/64 used).
    DynamicShadowAtlas::TileAllocation faces3[6];
    uint32_t actual3 = 0;
    ASSERT_TRUE(atlas.AllocatePointLight(256, faces3, actual3));
    EXPECT_EQ(actual3, 128u);
    EXPECT_EQ(atlas.GetUsedCellCount(), 54u);

    // Fourth point light (needs 6 cells -> 60/64 used).
    DynamicShadowAtlas::TileAllocation faces4[6];
    uint32_t actual4 = 0;
    ASSERT_TRUE(atlas.AllocatePointLight(128, faces4, actual4));
    EXPECT_EQ(actual4, 128u);
    EXPECT_EQ(atlas.GetUsedCellCount(), 60u);

    // Fifth point light cannot fit (only 4 cells left) -> must return false with ZERO leaked cells.
    DynamicShadowAtlas::TileAllocation faces5[6];
    uint32_t actual5 = 0;
    EXPECT_FALSE(atlas.AllocatePointLight(512, faces5, actual5));
    EXPECT_EQ(actual5, 0u);
    EXPECT_EQ(atlas.GetUsedCellCount(), 60u);
    for (int f = 0; f < 6; ++f) {
        EXPECT_FALSE(faces5[f].valid);
    }
}

TEST(ShadowAtlasTests, ChooseTileSize_DistanceAndCoverageHeuristic) {
    EXPECT_EQ(DynamicShadowAtlas::ChooseTileSize(8.0f, 15.0f), 512u);   // Close hero light
    EXPECT_EQ(DynamicShadowAtlas::ChooseTileSize(30.0f, 12.0f), 256u);  // Mid-range light
    EXPECT_EQ(DynamicShadowAtlas::ChooseTileSize(100.0f, 12.0f), 128u); // Far light
}

TEST(ShadowAtlasTests, PerTileDirtyTracking_OnlyOverlappingLightsInvalidate) {
    DynamicShadowAtlas atlas(4096);

    DynamicShadowAtlas::LightKey lightA{};
    lightA.entityID = 101;
    lightA.position = glm::vec3(0.0f, 3.0f, 0.0f);
    lightA.radius = 10.0f;
    lightA.tileSize = 512;
    lightA.isSpot = false;

    DynamicShadowAtlas::LightKey lightB{};
    lightB.entityID = 202;
    lightB.position = glm::vec3(100.0f, 3.0f, 0.0f);
    lightB.radius = 10.0f;
    lightB.tileSize = 512;
    lightB.isSpot = false;

    DynamicShadowAtlas::LightKey spotC{};
    spotC.entityID = 303;
    spotC.position = glm::vec3(200.0f, 5.0f, 0.0f);
    spotC.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    spotC.radius = 15.0f;
    spotC.outerAngle = 35.0f;
    spotC.tileSize = 256;
    spotC.isSpot = true;

    // Commit initial clean state.
    for (uint32_t f = 0; f < 6; ++f) {
        atlas.CommitTileState(lightA.entityID, f, false, f * 512, 0, 512, lightA);
        atlas.CommitTileState(lightB.entityID, f, false, f * 512, 512, 512, lightB);
    }
    atlas.CommitTileState(spotC.entityID, 0, true, 0, 1024, 256, spotC);
    atlas.ClearFullClearPending();

    // No moved casters -> every tile stays cached.
    std::vector<glm::vec4> noMovement;
    EXPECT_FALSE(atlas.IsTileDirty(lightA.entityID, 0, false, 0, 0, 512, lightA, noMovement));
    EXPECT_FALSE(atlas.IsTileDirty(lightB.entityID, 0, false, 0, 512, 512, lightB, noMovement));
    EXPECT_FALSE(atlas.IsTileDirty(spotC.entityID, 0, true, 0, 1024, 256, spotC, noMovement));

    // Character moves near lightA (distance 3m <= 10 + 1).
    std::vector<glm::vec4> movedNearA = { glm::vec4(3.0f, 1.0f, 0.0f, 1.0f) };
    EXPECT_TRUE(atlas.IsTileDirty(lightA.entityID, 0, false, 0, 0, 512, lightA, movedNearA));
    EXPECT_FALSE(atlas.IsTileDirty(lightB.entityID, 0, false, 0, 512, 512, lightB, movedNearA));
    EXPECT_FALSE(atlas.IsTileDirty(spotC.entityID, 0, true, 0, 1024, 256, spotC, movedNearA));

    // Rotating spotC invalidates ONLY spotC.
    DynamicShadowAtlas::LightKey rotatedSpotC = spotC;
    rotatedSpotC.direction = glm::normalize(glm::vec3(0.5f, -1.0f, 0.0f));
    EXPECT_TRUE(atlas.IsTileDirty(spotC.entityID, 0, true, 0, 1024, 256, rotatedSpotC, noMovement));
    EXPECT_FALSE(atlas.IsTileDirty(lightA.entityID, 0, false, 0, 0, 512, lightA, noMovement));
}
