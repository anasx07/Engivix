#define GLM_ENABLE_EXPERIMENTAL
#include <gtest/gtest.h>
#include "Engivix/Animation/BlendSpace2D.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "EngivixUI/Runtime/Animation/AnimGraph.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <filesystem>
#include <cmath>

namespace Engivix {

    TEST(BlendSpace2DTests, BarycentricTriangulationAndWeights) {
        auto bs = CreateRef<BlendSpace2D>();
        bs->XAxisName = "Direction";
        bs->XMin = -180.0f;
        bs->XMax = 180.0f;
        bs->YAxisName = "Speed";
        bs->YMin = 0.0f;
        bs->YMax = 10.0f;

        // Sample 0: (0, 0) Idle
        // Sample 1: (0, 5) Walk Forward
        // Sample 2: (90, 5) Walk Right
        // Sample 3: (-90, 5) Walk Left
        // Sample 4: (180, 5) Walk Backward Right
        // Sample 5: (-180, 5) Walk Backward Left
        bs->AddSample(glm::vec2(0.0f, 0.0f), nullptr, "Idle.fbx");
        bs->AddSample(glm::vec2(0.0f, 5.0f), nullptr, "WalkForward.fbx");
        bs->AddSample(glm::vec2(90.0f, 5.0f), nullptr, "WalkRight.fbx");
        bs->AddSample(glm::vec2(-90.0f, 5.0f), nullptr, "WalkLeft.fbx");
        bs->AddSample(glm::vec2(180.0f, 5.0f), nullptr, "WalkBackwardR.fbx");
        bs->AddSample(glm::vec2(-180.0f, 5.0f), nullptr, "WalkBackwardL.fbx");

        bs->AutoTriangulate();
        EXPECT_FALSE(bs->Triangles.empty());

        // 1. Exactly on Idle (0, 0)
        auto wIdle = bs->EvaluateWeights(0.0f, 0.0f);
        ASSERT_FALSE(wIdle.empty());
        EXPECT_EQ(wIdle[0].SampleIndex, 0);
        EXPECT_NEAR(wIdle[0].Weight, 1.0f, 1e-3f);

        // 2. Exactly on Walk Forward (0, 5)
        auto wFwd = bs->EvaluateWeights(0.0f, 5.0f);
        ASSERT_FALSE(wFwd.empty());
        EXPECT_EQ(wFwd[0].SampleIndex, 1);
        EXPECT_NEAR(wFwd[0].Weight, 1.0f, 1e-3f);

        // 3. Halfway between Walk Forward and Walk Right: (45, 5)
        auto wDiag = bs->EvaluateWeights(45.0f, 5.0f);
        ASSERT_GE(wDiag.size(), 2);
        float totalWeight = 0.0f;
        for (const auto& ws : wDiag) totalWeight += ws.Weight;
        EXPECT_NEAR(totalWeight, 1.0f, 1e-3f);

        // Walk Forward (1) and Walk Right (2) should be the dominant samples
        bool hasFwd = false, hasRight = false;
        for (const auto& ws : wDiag) {
            if (ws.SampleIndex == 1) hasFwd = true;
            if (ws.SampleIndex == 2) hasRight = true;
        }
        EXPECT_TRUE(hasFwd);
        EXPECT_TRUE(hasRight);

        // 4. Halfway between Idle and Walk Forward: (0, 2.5)
        auto wSlow = bs->EvaluateWeights(0.0f, 2.5f);
        ASSERT_GE(wSlow.size(), 2);
        float totalSlowWeight = 0.0f;
        for (const auto& ws : wSlow) totalSlowWeight += ws.Weight;
        EXPECT_NEAR(totalSlowWeight, 1.0f, 1e-3f);
    }

    TEST(BlendSpace2DTests, AngleWrappingAtBoundary) {
        auto bs = CreateRef<BlendSpace2D>();
        bs->XMin = -180.0f;
        bs->XMax = 180.0f;
        bs->XWrap = true;
        bs->YMin = 0.0f;
        bs->YMax = 10.0f;

        bs->AddSample(glm::vec2(0.0f, 0.0f), nullptr, "Idle.fbx");
        bs->AddSample(glm::vec2(0.0f, 5.0f), nullptr, "WalkFwd.fbx");
        bs->AddSampleWrapped(180.0f, 5.0f, nullptr, "WalkBwd.fbx");

        // Input 190 deg should wrap around to -170 deg without error
        auto wWrapped = bs->EvaluateWeights(190.0f, 5.0f);
        ASSERT_FALSE(wWrapped.empty());
        float totalWeight = 0.0f;
        for (const auto& ws : wWrapped) totalWeight += ws.Weight;
        EXPECT_NEAR(totalWeight, 1.0f, 1e-3f);
    }

    TEST(BlendSpace2DTests, MultiBoneInterpolation_InAnimator) {
        auto skeleton = CreateRef<Skeleton>();
        skeleton->BoneCounter = 2;
        skeleton->GlobalInverseTransform = glm::mat4(1.0f);
        skeleton->BoneInfoMap["Root"] = { 0, glm::mat4(1.0f) };
        skeleton->BoneInfoMap["Leg"] = { 1, glm::mat4(1.0f) };

        SkeletonNode legNode{ "Leg", glm::mat4(1.0f), {} };
        SkeletonNode rootNode{ "Root", glm::mat4(1.0f), { legNode } };
        skeleton->RootNode = rootNode;

        // Clip 1: Idle - Leg at (0, 0, 0)
        auto idleClip = CreateRef<AnimationClip>();
        idleClip->Name = "Idle";
        idleClip->Duration = 25.0f;
        idleClip->TicksPerSecond = 25.0f;
        idleClip->SkeletonRef = skeleton;
        BoneChannel idleChan;
        idleChan.Name = "Leg";
        idleChan.Positions.push_back({ glm::vec3(0.0f, 0.0f, 0.0f), 0.0f });
        idleClip->Channels["Leg"] = idleChan;

        // Clip 2: Walk Forward - Leg at (0, 0, 2)
        auto fwdClip = CreateRef<AnimationClip>();
        fwdClip->Name = "WalkFwd";
        fwdClip->Duration = 25.0f;
        fwdClip->TicksPerSecond = 25.0f;
        fwdClip->SkeletonRef = skeleton;
        BoneChannel fwdChan;
        fwdChan.Name = "Leg";
        fwdChan.Positions.push_back({ glm::vec3(0.0f, 0.0f, 2.0f), 0.0f });
        fwdClip->Channels["Leg"] = fwdChan;

        // Clip 3: Walk Right - Leg at (2, 0, 0)
        auto rightClip = CreateRef<AnimationClip>();
        rightClip->Name = "WalkRight";
        rightClip->Duration = 25.0f;
        rightClip->TicksPerSecond = 25.0f;
        rightClip->SkeletonRef = skeleton;
        BoneChannel rightChan;
        rightChan.Name = "Leg";
        rightChan.Positions.push_back({ glm::vec3(2.0f, 0.0f, 0.0f), 0.0f });
        rightClip->Channels["Leg"] = rightChan;

        auto bs = CreateRef<BlendSpace2D>();
        bs->AddSample(glm::vec2(0.0f, 0.0f), idleClip, "Idle");
        bs->AddSample(glm::vec2(0.0f, 5.0f), fwdClip, "WalkFwd");
        bs->AddSample(glm::vec2(90.0f, 5.0f), rightClip, "WalkRight");
        bs->AutoTriangulate();

        Animator animator(skeleton);
        animator.SetBlendSpace2D(bs);

        // Evaluate at 45 deg, 5.0 m/s (diagonal forward-right)
        animator.SetBlendSpace2DPosition(45.0f, 5.0f);
        animator.UpdateAnimation(0.016f);

        glm::mat4 legSocket(1.0f);
        EXPECT_TRUE(animator.GetSocketTransform("Leg", legSocket));

        // Both forward (+Z) and right (+X) should be blended ~1.0m each
        EXPECT_NEAR(legSocket[3].x, 1.0f, 0.15f);
        EXPECT_NEAR(legSocket[3].z, 1.0f, 0.15f);
    }

    TEST(BlendSpace2DTests, StrafingDirectionCalculation) {
        // Forward: local vel = (0, 0, -1) -> 0 deg
        {
            glm::vec3 localVel(0.0f, 0.0f, -1.0f);
            float angle = glm::degrees(std::atan2(localVel.x, -localVel.z));
            EXPECT_NEAR(angle, 0.0f, 1e-3f);
        }

        // Right (Strafe Right): local vel = (1, 0, 0) -> +90 deg
        {
            glm::vec3 localVel(1.0f, 0.0f, 0.0f);
            float angle = glm::degrees(std::atan2(localVel.x, -localVel.z));
            EXPECT_NEAR(angle, 90.0f, 1e-3f);
        }

        // Left (Strafe Left): local vel = (-1, 0, 0) -> -90 deg
        {
            glm::vec3 localVel(-1.0f, 0.0f, 0.0f);
            float angle = glm::degrees(std::atan2(localVel.x, -localVel.z));
            EXPECT_NEAR(angle, -90.0f, 1e-3f);
        }

        // Backward: local vel = (0, 0, 1) -> 180 deg
        {
            glm::vec3 localVel(0.0f, 0.0f, 1.0f);
            float angle = glm::degrees(std::atan2(localVel.x, -localVel.z));
            EXPECT_NEAR(std::abs(angle), 180.0f, 1e-3f);
        }

        // Forward-Right: local vel = (1, 0, -1) -> +45 deg
        {
            glm::vec3 localVel(1.0f, 0.0f, -1.0f);
            float angle = glm::degrees(std::atan2(localVel.x, -localVel.z));
            EXPECT_NEAR(angle, 45.0f, 1e-3f);
        }

        // Backward-Left: local vel = (-1, 0, 1) -> -135 deg
        {
            glm::vec3 localVel(-1.0f, 0.0f, 1.0f);
            float angle = glm::degrees(std::atan2(localVel.x, -localVel.z));
            EXPECT_NEAR(angle, -135.0f, 1e-3f);
        }
    }

    TEST(BlendSpace2DTests, Serialization_SaveAndLoad) {
        std::string testPath = "test_locomotion2d.exbs2d";

        auto bs = CreateRef<BlendSpace2D>();
        bs->Name = "BS_Locomotion2D_Test";
        bs->XAxisName = "Direction";
        bs->XMin = -180.0f;
        bs->XMax = 180.0f;
        bs->YAxisName = "Speed";
        bs->YMin = 0.0f;
        bs->YMax = 10.0f;

        bs->AddSample(glm::vec2(0.0f, 0.0f), nullptr, "Idle.fbx");
        bs->AddSample(glm::vec2(0.0f, 5.0f), nullptr, "WalkFwd.fbx");
        bs->AddSample(glm::vec2(90.0f, 5.0f), nullptr, "WalkRight.fbx");
        bs->AutoTriangulate();

        EXPECT_TRUE(bs->SaveToFile(testPath));

        auto loadedBs = CreateRef<BlendSpace2D>();
        EXPECT_TRUE(loadedBs->LoadFromFile(testPath));

        EXPECT_EQ(loadedBs->Name, "BS_Locomotion2D_Test");
        EXPECT_EQ(loadedBs->XAxisName, "Direction");
        EXPECT_FLOAT_EQ(loadedBs->XMin, -180.0f);
        EXPECT_FLOAT_EQ(loadedBs->XMax, 180.0f);
        EXPECT_EQ(loadedBs->Samples.size(), 3);
        EXPECT_FALSE(loadedBs->Triangles.empty());

        std::error_code ec;
        std::filesystem::remove(testPath, ec);
    }

    TEST(BlendSpace2DTests, AnimGraph_BlendSpace2DNode_JsonRoundTrip) {
        using namespace Engivix::UI;
        Anim3DBlendSpace2DNode bsNode("bs2d_strafing", "Locomotion2D");
        bsNode.xParamName = "Direction";
        bsNode.xMin = -180.0f;
        bsNode.xMax = 180.0f;
        bsNode.yParamName = "Speed";
        bsNode.yMin = 0.0f;
        bsNode.yMax = 600.0f;
        bsNode.blendSpacePath = "assets/Animations/BS_PlayerLocomotion.exbs2d";

        auto j = bsNode.toJson();
        EXPECT_EQ(j["type"], "Anim3DBlendSpace2DNode");
        EXPECT_EQ(j["xParamName"], "Direction");
        EXPECT_EQ(j["yParamName"], "Speed");
        EXPECT_FLOAT_EQ(j["yMax"].get<float>(), 600.0f);

        Anim3DBlendSpace2DNode loadedNode;
        loadedNode.fromJson(j);
        EXPECT_EQ(loadedNode.xParamName, "Direction");
        EXPECT_EQ(loadedNode.yParamName, "Speed");
        EXPECT_EQ(loadedNode.blendSpacePath, "assets/Animations/BS_PlayerLocomotion.exbs2d");
        EXPECT_NE(loadedNode.findOutputPin("Out Pose"), nullptr);
    }

} // namespace Engivix
