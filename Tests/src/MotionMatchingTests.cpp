#include <gtest/gtest.h>
#include "Engivix/Animation/MotionMatching.h"
#include "Engivix/Animation/PhysicalHitReaction.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include <cmath>

namespace Engivix {

    TEST(MotionMatchingTests, SelectsBestTrajectoryMatchAndHysteresis) {
        MotionMatchingDatabase db;
        db.AddPose(MotionMatchingDatabase::MakeLocomotionFeature(0, 0.0f, { 0.0f, 0.0f }, { 0.0f, 1.0f })); // Idle
        db.AddPose(MotionMatchingDatabase::MakeLocomotionFeature(1, 0.0f, { 0.0f, 2.0f }, { 0.0f, 1.0f })); // Walk
        db.AddPose(MotionMatchingDatabase::MakeLocomotionFeature(2, 0.0f, { 0.0f, 6.0f }, { 0.0f, 1.0f })); // Sprint
        db.AddPose(MotionMatchingDatabase::MakeLocomotionFeature(3, 0.0f, { -3.0f, 0.0f }, { 0.0f, 1.0f })); // Strafe Left

        MotionMatchingQuery query{};
        query.FuturePos = { glm::vec2(0.0f, 1.2f), glm::vec2(0.0f, 2.4f), glm::vec2(0.0f, 3.6f) };
        query.FutureDir = { glm::vec2(0.0f, 1.0f), glm::vec2(0.0f, 1.0f), glm::vec2(0.0f, 1.0f) };
        query.HipVel = { 0.0f, 0.0f, 6.0f };

        const auto match = db.QueryBestMatch(query);
        ASSERT_TRUE(match.Valid);
        EXPECT_EQ(match.ClipIndex, 2u); // Sprint!

        // MotionMatcher rate-limits searches to SearchInterval Hz
        MotionMatcher matcher;
        matcher.SearchInterval = 0.10f;
        const auto first = matcher.Update(db, query, 0.016f);
        EXPECT_EQ(first.ClipIndex, 2u);
        EXPECT_TRUE(first.ChangedClip);

        const auto skipped = matcher.Update(db, query, 0.016f);
        EXPECT_EQ(skipped.ClipIndex, 2u);
        EXPECT_FALSE(skipped.ChangedClip);
    }

    TEST(PhysicalHitReactionTests, ImpactRecoilClampsAndRecoversSmoothly) {
        HitReactionConfig cfg{};
        cfg.MaxTiltAngleDegrees = 30.0f;
        cfg.RecoveryDuration = 0.5f;

        HitReactionState state{};
        PhysicalHitReactionSolver::ApplyImpact(state, cfg, glm::vec3(0.0f, 0.0f, -1.0f), 120.0f);
        EXPECT_TRUE(state.Active);
        EXPECT_FLOAT_EQ(state.BlendWeight, 1.0f);

        // Step a few frames -> torso tilts and remains clamped <= 30 deg
        for (int i = 0; i < 6; ++i) {
            PhysicalHitReactionSolver::Step(state, cfg, 1.0f / 60.0f);
        }
        const float maxTiltRad = glm::radians(cfg.MaxTiltAngleDegrees) + 1e-3f;
        EXPECT_GT(glm::length(state.AngularOffset), 0.01f);
        EXPECT_LE(glm::length(state.AngularOffset), maxTiltRad);

        // Quaternion offset is valid unit-length
        const glm::quat q = PhysicalHitReactionSolver::GetBoneRotationOffset(state);
        EXPECT_NEAR(glm::length(q), 1.0f, 1e-4f);

        // Step past RecoveryDuration -> fades cleanly back to rest
        for (int i = 0; i < 60; ++i) {
            PhysicalHitReactionSolver::Step(state, cfg, 1.0f / 60.0f);
        }
        EXPECT_FLOAT_EQ(state.BlendWeight, 0.0f);
        EXPECT_FALSE(state.Active);
    }

    TEST(PhysicalHitReactionTests, AnimatorEndToEndHitReactionAndMotionMatchingState) {
        auto skeleton = CreateRef<Skeleton>();
        skeleton->RootNode.Name = "Hips";
        SkeletonNode spine{};
        spine.Name = "mixamorig:Spine1";
        skeleton->RootNode.Children.push_back(spine);
        skeleton->BoneInfoMap["Hips"] = BoneInfo{ 0, glm::mat4(1.0f) };
        skeleton->BoneInfoMap["mixamorig:Spine1"] = BoneInfo{ 1, glm::mat4(1.0f) };

        Animator animator(skeleton);
        EXPECT_FALSE(animator.IsHitReactionActive());
        animator.TriggerHitReaction(glm::vec3(0.0f, 0.0f, -1.0f), 140.0f);
        EXPECT_TRUE(animator.IsHitReactionActive());
        animator.UpdateAnimation(1.0f / 60.0f);
        const glm::quat offset = animator.GetHitReactionBoneOffset();
        EXPECT_NEAR(glm::length(offset), 1.0f, 1e-4f);
        EXPECT_LT(offset.w, 0.9999f); // visibly tilted by PD spring!

        animator.SetMotionMatchingEnabled(true);
        EXPECT_TRUE(animator.IsMotionMatchingEnabled());
        animator.AddMotionPose("nonexistent_idle.exanim", 0.0f, { 0.0f, 0.0f }, { 0.0f, 1.0f });
        animator.SetMotionMatchingEnabled(false);
        EXPECT_FALSE(animator.IsMotionMatchingEnabled());
    }

}
