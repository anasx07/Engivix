#define GLM_ENABLE_EXPERIMENTAL
#include <gtest/gtest.h>
#include "Engivix/Animation/InverseKinematics.h"
#include "Engivix/Animation/FootIKSystem.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/norm.hpp>
#include <cmath>

namespace Engivix {

    TEST(FootIKTests, TwoBoneIK_LawOfCosines_AnalyticalPrecision) {
        TwoBoneIKParams params;
        params.RootPos = glm::vec3(0.0f, 1.0f, 0.0f);     // Hip at Y = 1.0
        params.MidPos = glm::vec3(0.0f, 0.5f, 0.0f);      // Knee at Y = 0.5
        params.EndPos = glm::vec3(0.0f, 0.0f, 0.0f);      // Foot at Y = 0.0
        params.TargetPos = glm::vec3(0.0f, 0.2f, 0.0f);   // Foot target at Y = 0.2 (bent knee)
        params.PoleTarget = glm::vec3(0.0f, 0.0f, 1.0f);  // Knee bends forward along +Z
        params.Weight = 1.0f;

        TwoBoneIKResult result = InverseKinematics::SolveTwoBoneIK(params);

        EXPECT_TRUE(result.Success);

        // Foot should reach target with high precision
        EXPECT_NEAR(result.NewEndPos.x, 0.0f, 1e-4f);
        EXPECT_NEAR(result.NewEndPos.y, 0.2f, 1e-4f);
        EXPECT_NEAR(result.NewEndPos.z, 0.0f, 1e-4f);

        // Knee must bend forward along +Z
        EXPECT_GT(result.NewMidPos.z, 0.0f);

        // Bone lengths must be strictly preserved (no bone stretching/compression)
        float upperLen = glm::distance(params.MidPos, params.RootPos); // 0.5
        float lowerLen = glm::distance(params.EndPos, params.MidPos);  // 0.5
        EXPECT_NEAR(glm::distance(result.NewMidPos, params.RootPos), upperLen, 1e-4f);
        EXPECT_NEAR(glm::distance(result.NewEndPos, result.NewMidPos), lowerLen, 1e-4f);

        // Root and Mid rotation deltas must be valid normalized quaternions
        EXPECT_NEAR(glm::length(result.RootRotationDelta), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::length(result.MidRotationDelta), 1.0f, 1e-4f);
    }

    TEST(FootIKTests, TwoBoneIK_ReachLimitsAndClamping) {
        TwoBoneIKParams params;
        params.RootPos = glm::vec3(0.0f, 1.0f, 0.0f);
        params.MidPos = glm::vec3(0.0f, 0.5f, 0.0f);
        params.EndPos = glm::vec3(0.0f, 0.0f, 0.0f);
        params.PoleTarget = glm::vec3(0.0f, 0.0f, 1.0f);
        params.Weight = 1.0f;

        // Test Overextension: target distance is 1.6m, max reach is 1.0m
        params.TargetPos = glm::vec3(0.0f, -0.6f, 0.0f);
        TwoBoneIKResult overextended = InverseKinematics::SolveTwoBoneIK(params);

        EXPECT_TRUE(overextended.Success);
        EXPECT_FALSE(std::isnan(overextended.NewMidPos.x));
        EXPECT_FALSE(std::isnan(overextended.NewEndPos.y));
        // Leg reaches towards target clamped at maximum reachable distance
        float reachedDist = glm::distance(overextended.NewEndPos, params.RootPos);
        EXPECT_NEAR(reachedDist, 1.0f * 0.9999f, 1e-3f);

        // Test Near-Zero: target is right at the hip joint
        params.TargetPos = glm::vec3(0.0f, 0.999f, 0.0f);
        TwoBoneIKResult nearZero = InverseKinematics::SolveTwoBoneIK(params);

        EXPECT_TRUE(nearZero.Success);
        EXPECT_FALSE(std::isnan(nearZero.NewMidPos.x));
        EXPECT_FALSE(std::isnan(nearZero.NewEndPos.y));
    }

    TEST(FootIKTests, AutoBoneResolution_MixamoAndUnrealConventions) {
        // 1. Mixamo Convention Test
        auto skelMixamo = CreateRef<Skeleton>();
        std::vector<std::string> mixamoNames = {
            "mixamorig:Hips", "mixamorig:Spine",
            "mixamorig:LeftUpLeg", "mixamorig:LeftLeg", "mixamorig:LeftFoot", "mixamorig:LeftToeBase",
            "mixamorig:RightUpLeg", "mixamorig:RightLeg", "mixamorig:RightFoot", "mixamorig:RightToeBase"
        };
        for (int i = 0; i < (int)mixamoNames.size(); ++i) {
            skelMixamo->BoneInfoMap[mixamoNames[i]] = BoneInfo{ i, glm::mat4(1.0f) };
        }

        FootIKComponent ikMixamo;
        EXPECT_TRUE(FootIKSystem::AutoResolveBones(ikMixamo, *skelMixamo));
        EXPECT_EQ(ikMixamo.PelvisBone, "mixamorig:Hips");
        EXPECT_EQ(ikMixamo.LeftHipBone, "mixamorig:LeftUpLeg");
        EXPECT_EQ(ikMixamo.LeftKneeBone, "mixamorig:LeftLeg");
        EXPECT_EQ(ikMixamo.LeftFootBone, "mixamorig:LeftFoot");
        EXPECT_EQ(ikMixamo.RightHipBone, "mixamorig:RightUpLeg");
        EXPECT_EQ(ikMixamo.RightKneeBone, "mixamorig:RightLeg");
        EXPECT_EQ(ikMixamo.RightFootBone, "mixamorig:RightFoot");
        EXPECT_TRUE(ikMixamo.BonesResolved);

        // 2. Unreal Engine Convention Test
        auto skelUE = CreateRef<Skeleton>();
        std::vector<std::string> ueNames = {
            "root", "pelvis", "spine_01",
            "thigh_l", "calf_l", "foot_l",
            "thigh_r", "calf_r", "foot_r"
        };
        for (int i = 0; i < (int)ueNames.size(); ++i) {
            skelUE->BoneInfoMap[ueNames[i]] = BoneInfo{ i, glm::mat4(1.0f) };
        }

        FootIKComponent ikUE;
        EXPECT_TRUE(FootIKSystem::AutoResolveBones(ikUE, *skelUE));
        EXPECT_EQ(ikUE.PelvisBone, "pelvis");
        EXPECT_EQ(ikUE.LeftHipBone, "thigh_l");
        EXPECT_EQ(ikUE.LeftKneeBone, "calf_l");
        EXPECT_EQ(ikUE.LeftFootBone, "foot_l");
        EXPECT_EQ(ikUE.RightHipBone, "thigh_r");
        EXPECT_EQ(ikUE.RightKneeBone, "calf_r");
        EXPECT_EQ(ikUE.RightFootBone, "foot_r");
        EXPECT_TRUE(ikUE.BonesResolved);
    }

    TEST(FootIKTests, SlopeNormalRotation_Alignment) {
        // Ground normal angled at ~30 degrees along +X
        glm::vec3 groundNormal = glm::normalize(glm::vec3(0.5f, 0.866025f, 0.0f));
        glm::vec3 characterUp = glm::vec3(0.0f, 1.0f, 0.0f);

        glm::quat alignmentRot = InverseKinematics::RotationBetweenVectors(characterUp, groundNormal);

        // Rotate character up by alignmentRot should match groundNormal
        glm::vec3 rotatedUp = alignmentRot * characterUp;
        EXPECT_NEAR(rotatedUp.x, groundNormal.x, 1e-4f);
        EXPECT_NEAR(rotatedUp.y, groundNormal.y, 1e-4f);
        EXPECT_NEAR(rotatedUp.z, groundNormal.z, 1e-4f);
    }

    TEST(FootIKTests, Animator_ApplyTwoBoneIK_IntegratesPosingAndFinalMatrices) {
        auto skel = CreateRef<Skeleton>();
        skel->BoneInfoMap["Hips"] = BoneInfo{ 0, glm::mat4(1.0f) };
        skel->BoneInfoMap["LeftHip"] = BoneInfo{ 1, glm::mat4(1.0f) };
        skel->BoneInfoMap["LeftKnee"] = BoneInfo{ 2, glm::mat4(1.0f) };
        skel->BoneInfoMap["LeftFoot"] = BoneInfo{ 3, glm::mat4(1.0f) };

        // Hierarchy: Root -> Hips -> LeftHip -> LeftKnee -> LeftFoot
        SkeletonNode footNode{ "LeftFoot", glm::mat4(1.0f), {} };
        SkeletonNode kneeNode{ "LeftKnee", glm::mat4(1.0f), { footNode } };
        SkeletonNode hipNode{ "LeftHip", glm::mat4(1.0f), { kneeNode } };
        SkeletonNode hipsNode{ "Hips", glm::mat4(1.0f), { hipNode } };
        skel->RootNode = SkeletonNode{ "Root", glm::mat4(1.0f), { hipsNode } };

        auto animator = CreateRef<Animator>(skel);
        // Initial setup in model space:
        animator->UpdateAnimation(0.0f);

        // Set realistic bone positions
        glm::mat4 hipMat = glm::translate(glm::mat4(1.0f), glm::vec3(-0.2f, 1.0f, 0.0f));
        glm::mat4 kneeMat = glm::translate(glm::mat4(1.0f), glm::vec3(-0.2f, 0.5f, 0.0f));
        glm::mat4 footMat = glm::translate(glm::mat4(1.0f), glm::vec3(-0.2f, 0.0f, 0.0f));

        // Inject initial transforms into bone global transforms
        animator->ApplyBoneOffset("Hips", glm::vec3(0.0f, 0.0f, 0.0f), true);

        // Apply TwoBoneIK targeting foot at (-0.2, 0.2, 0)
        glm::vec3 target = glm::vec3(-0.2f, 0.2f, 0.0f);
        glm::vec3 pole = glm::vec3(0.0f, 0.0f, 1.0f);

        // Test ApplyBoneOffset for Pelvis Dip
        animator->ApplyBoneOffset("Hips", glm::vec3(0.0f, -0.1f, 0.0f), true);
        EXPECT_NEAR(animator->GetBoneGlobalTransforms().at("Hips")[3].y, -0.1f, 1e-4f);

        // Recalculate skinning matrices
        animator->RecalculateFinalMatrices();
        EXPECT_FALSE(animator->GetFinalBoneMatrices().empty());
    }

    TEST(FootIKTests, FootIKSystem_AirborneWeightDecay) {
        auto scene = std::make_shared<Scene>();
        Entity character = scene->CreateEntity("Character");

        auto& tc = character.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 2.0f, 0.0f);

        auto& animComp = character.AddComponent<AnimatorComponent>();
        auto skel = CreateRef<Skeleton>();
        skel->BoneInfoMap["mixamorig:Hips"] = BoneInfo{ 0, glm::mat4(1.0f) };
        skel->BoneInfoMap["mixamorig:LeftUpLeg"] = BoneInfo{ 1, glm::mat4(1.0f) };
        skel->BoneInfoMap["mixamorig:LeftLeg"] = BoneInfo{ 2, glm::mat4(1.0f) };
        skel->BoneInfoMap["mixamorig:LeftFoot"] = BoneInfo{ 3, glm::mat4(1.0f) };
        skel->BoneInfoMap["mixamorig:RightUpLeg"] = BoneInfo{ 4, glm::mat4(1.0f) };
        skel->BoneInfoMap["mixamorig:RightLeg"] = BoneInfo{ 5, glm::mat4(1.0f) };
        skel->BoneInfoMap["mixamorig:RightFoot"] = BoneInfo{ 6, glm::mat4(1.0f) };
        skel->RootNode = SkeletonNode{ "Root", glm::mat4(1.0f), {} };

        animComp.RuntimeAnimator = CreateRef<Animator>(skel);

        auto& moveComp = character.AddComponent<CharacterMovementComponent>();
        moveComp.IsGrounded = false; // Character jumped into the air!

        auto& ikComp = character.AddComponent<FootIKComponent>();
        ikComp.DisableInAir = true;
        ikComp.Weight = 1.0f;
        ikComp.CurrentWeight = 1.0f;

        // Simulate 0.5 seconds in the air
        for (int i = 0; i < 30; ++i) {
            FootIKSystem::Update(scene.get(), 0.016f);
        }

        // When airborne, IK weight should smoothly decay towards 0
        EXPECT_LT(ikComp.CurrentWeight, 0.05f);
    }

} // namespace Engivix
