#include <gtest/gtest.h>
#include "EngivixUI/Runtime/Animation/AnimGraph.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/DerivedDataCache.h"
#include "Engivix/Core/GraphSerialization.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/Scripting/BlueprintScriptInstance.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include <fstream>
#include <filesystem>
#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include <glm/gtc/quaternion.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>

using namespace Engivix;

TEST(SkeletalAnimationTests, BoneChannelKeyInterpolation) {
    BoneChannel channel;
    channel.Name = "TestBone";

    // Position keys: at t=0s -> (0,0,0), at t=1s -> (10, 20, 30)
    channel.Positions.push_back({ glm::vec3(0.0f), 0.0f });
    channel.Positions.push_back({ glm::vec3(10.0f, 20.0f, 30.0f), 1.0f });

    // Rotation keys: at t=0s -> identity, at t=1s -> 90 deg around Y
    glm::quat rot0 = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::quat rot1 = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    channel.Rotations.push_back({ rot0, 0.0f });
    channel.Rotations.push_back({ rot1, 1.0f });

    // Scale keys: at t=0s -> (1,1,1), at t=1s -> (2,2,2)
    channel.Scales.push_back({ glm::vec3(1.0f), 0.0f });
    channel.Scales.push_back({ glm::vec3(2.0f), 1.0f });

    // Evaluate at midpoint t=0.5s
    glm::vec3 posMid = channel.InterpolatePosition(0.5f);
    EXPECT_NEAR(posMid.x, 5.0f, 0.001f);
    EXPECT_NEAR(posMid.y, 10.0f, 0.001f);
    EXPECT_NEAR(posMid.z, 15.0f, 0.001f);

    glm::vec3 scaleMid = channel.InterpolateScale(0.5f);
    EXPECT_NEAR(scaleMid.x, 1.5f, 0.001f);
    EXPECT_NEAR(scaleMid.y, 1.5f, 0.001f);
    EXPECT_NEAR(scaleMid.z, 1.5f, 0.001f);

    // Evaluate full matrix
    glm::mat4 midTransform = channel.Interpolate(0.5f);
    glm::vec4 origin(0.0f, 0.0f, 0.0f, 1.0f);
    glm::vec4 transformedPos = midTransform * origin;
    EXPECT_NEAR(transformedPos.x, 5.0f, 0.01f);
    EXPECT_NEAR(transformedPos.y, 10.0f, 0.01f);
    EXPECT_NEAR(transformedPos.z, 15.0f, 0.01f);
}

TEST(SkeletalAnimationTests, BoneChannelMultiKeyBinarySearchInterpolation) {
    BoneChannel channel;
    channel.Name = "MultiKeyBone";

    // 20 keyframes (t = 0.0s to 19.0s)
    for (int i = 0; i < 20; ++i) {
        float t = static_cast<float>(i);
        channel.Positions.push_back({ glm::vec3(t * 10.0f, 0.0f, 0.0f), t });
        channel.Rotations.push_back({ glm::angleAxis(glm::radians(t * 10.0f), glm::vec3(0.0f, 1.0f, 0.0f)), t });
        channel.Scales.push_back({ glm::vec3(1.0f + t * 0.1f), t });
    }

    // Early keys
    glm::vec3 pos0 = channel.InterpolatePosition(0.0f);
    EXPECT_NEAR(pos0.x, 0.0f, 0.001f);

    glm::vec3 posEarly = channel.InterpolatePosition(0.5f);
    EXPECT_NEAR(posEarly.x, 5.0f, 0.001f);

    // Mid keys (t = 7.25s)
    glm::vec3 posMid = channel.InterpolatePosition(7.25f);
    EXPECT_NEAR(posMid.x, 72.5f, 0.001f);

    glm::vec3 scaleMid = channel.InterpolateScale(7.5f);
    EXPECT_NEAR(scaleMid.x, 1.75f, 0.001f);

    // Late keys (t = 18.5s)
    glm::vec3 posLate = channel.InterpolatePosition(18.5f);
    EXPECT_NEAR(posLate.x, 185.0f, 0.001f);

    // End key and beyond
    glm::vec3 posEnd = channel.InterpolatePosition(19.0f);
    EXPECT_NEAR(posEnd.x, 190.0f, 0.001f);

    glm::vec3 posBeyond = channel.InterpolatePosition(25.0f);
    EXPECT_NEAR(posBeyond.x, 190.0f, 0.001f);
}

TEST(SkeletalAnimationTests, MixamoPrefixAutoRetargeting) {
    // Skeleton uses "mixamorig:*" (e.g. Vanguard)
    auto skeleton = CreateRef<Skeleton>();
    skeleton->BoneCounter = 2;
    skeleton->GlobalInverseTransform = glm::mat4(1.0f);
    skeleton->BoneInfoMap["mixamorig:Hips"] = { 0, glm::mat4(1.0f) };
    skeleton->BoneInfoMap["mixamorig:Spine"] = { 1, glm::mat4(1.0f) };

    SkeletonNode hips;
    hips.Name = "mixamorig:Hips";
    hips.Transformation = glm::mat4(1.0f);
    SkeletonNode spine;
    spine.Name = "mixamorig:Spine";
    spine.Transformation = glm::mat4(1.0f);
    hips.Children.push_back(spine);
    skeleton->RootNode = hips;

    // Animation clip uses "mixamorig5:*" (e.g. Footballer) and "Armature|*" (Blender)
    auto clip = CreateRef<AnimationClip>();
    clip->Name = "CrossMixamoRetargetTest";
    clip->Duration = 1.0f;
    clip->TicksPerSecond = 1.0f;

    BoneChannel hipsCh;
    hipsCh.Name = "mixamorig5:Hips";
    hipsCh.Positions.push_back({ glm::vec3(1.0f, 2.0f, 3.0f), 0.0f });
    hipsCh.Positions.push_back({ glm::vec3(1.0f, 2.0f, 3.0f), 1.0f });
    clip->Channels[hipsCh.Name] = hipsCh;

    BoneChannel spineCh;
    spineCh.Name = "Armature|Spine";
    spineCh.Positions.push_back({ glm::vec3(0.0f, 0.5f, 0.0f), 0.0f });
    spineCh.Positions.push_back({ glm::vec3(0.0f, 0.5f, 0.0f), 1.0f });
    clip->Channels[spineCh.Name] = spineCh;

    Animator animator(skeleton);
    animator.PlayAnimation(clip, true);
    animator.UpdateAnimation(0.5f);

    glm::mat4 hipsWorld(1.0f), spineWorld(1.0f);
    ASSERT_TRUE(animator.GetSocketTransform("mixamorig:Hips", hipsWorld));
    ASSERT_TRUE(animator.GetSocketTransform("mixamorig:Spine", spineWorld));
    EXPECT_NEAR(hipsWorld[3].x, 1.0f, 0.001f);
    EXPECT_NEAR(hipsWorld[3].y, 2.0f, 0.001f);
    EXPECT_NEAR(hipsWorld[3].z, 3.0f, 0.001f);
    EXPECT_NEAR(spineWorld[3].y, 2.5f, 0.001f);
}

TEST(SkeletalAnimationTests, SkeletonHierarchyAndSocketTransform) {
    // Construct a mock humanoid skeleton:
    // Root -> Spine -> RightHand
    auto skeleton = CreateRef<Skeleton>();
    skeleton->BoneCounter = 3;
    skeleton->GlobalInverseTransform = glm::mat4(1.0f);

    skeleton->BoneInfoMap["Root"] = { 0, glm::mat4(1.0f) };
    skeleton->BoneInfoMap["Spine"] = { 1, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f)) };
    skeleton->BoneInfoMap["RightHand"] = { 2, glm::translate(glm::mat4(1.0f), glm::vec3(-0.5f, -1.5f, 0.0f)) };

    SkeletonNode rootNode;
    rootNode.Name = "Root";
    rootNode.Transformation = glm::mat4(1.0f);

    SkeletonNode spineNode;
    spineNode.Name = "Spine";
    spineNode.Transformation = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    SkeletonNode handNode;
    handNode.Name = "RightHand";
    handNode.Transformation = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 0.5f, 0.0f));

    spineNode.Children.push_back(handNode);
    rootNode.Children.push_back(spineNode);
    skeleton->RootNode = rootNode;

    Animator animator(skeleton);
    EXPECT_EQ(animator.GetSkeleton(), skeleton);

    // Create an animation clip
    auto clip = CreateRef<AnimationClip>();
    clip->Duration = 10.0f;
    clip->TicksPerSecond = 1.0f;

    BoneChannel spineChannel;
    spineChannel.Name = "Spine";
    spineChannel.Positions.push_back({ glm::vec3(0.0f, 1.0f, 0.0f), 0.0f });
    spineChannel.Rotations.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f });
    spineChannel.Scales.push_back({ glm::vec3(1.0f), 0.0f });
    clip->Channels["Spine"] = spineChannel;

    animator.PlayAnimation(clip, true);
    animator.UpdateAnimation(0.1f);

    // Final bone matrices should have 100 slots
    EXPECT_EQ(animator.GetFinalBoneMatrices().size(), 100);

    // Verify Socket transform for "RightHand"
    glm::mat4 handSocket(1.0f);
    bool foundSocket = animator.GetSocketTransform("RightHand", handSocket);
    EXPECT_TRUE(foundSocket);

    // RightHand world position = Root(0,0,0) + Spine(0,1,0) + Hand(0.5, 0.5, 0) = (0.5, 1.5, 0)
    glm::vec3 handPos = glm::vec3(handSocket[3]);
    EXPECT_NEAR(handPos.x, 0.5f, 0.001f);
    EXPECT_NEAR(handPos.y, 1.5f, 0.001f);
    EXPECT_NEAR(handPos.z, 0.0f, 0.001f);
}

TEST(SkeletalAnimationTests, LocomotionBlendSpace1D) {
    auto skeleton = CreateRef<Skeleton>();
    skeleton->BoneCounter = 2;
    skeleton->GlobalInverseTransform = glm::mat4(1.0f);
    skeleton->BoneInfoMap["Root"] = { 0, glm::mat4(1.0f) };
    skeleton->BoneInfoMap["Leg"] = { 1, glm::mat4(1.0f) };

    SkeletonNode rootNode;
    rootNode.Name = "Root";
    rootNode.Transformation = glm::mat4(1.0f);

    SkeletonNode legNode;
    legNode.Name = "Leg";
    legNode.Transformation = glm::mat4(1.0f);
    rootNode.Children.push_back(legNode);
    skeleton->RootNode = rootNode;

    // Walk clip: Leg reaches position (0, 0, 1.0)
    auto walkClip = CreateRef<AnimationClip>();
    walkClip->Duration = 1.0f;
    walkClip->TicksPerSecond = 1.0f;
    BoneChannel walkLeg;
    walkLeg.Name = "Leg";
    walkLeg.Positions.push_back({ glm::vec3(0.0f, 0.0f, 1.0f), 0.0f });
    walkLeg.Rotations.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f });
    walkLeg.Scales.push_back({ glm::vec3(1.0f), 0.0f });
    walkClip->Channels["Leg"] = walkLeg;

    // Run clip: Leg reaches position (0, 0, 3.0)
    auto runClip = CreateRef<AnimationClip>();
    runClip->Duration = 1.0f;
    runClip->TicksPerSecond = 1.0f;
    BoneChannel runLeg;
    runLeg.Name = "Leg";
    runLeg.Positions.push_back({ glm::vec3(0.0f, 0.0f, 3.0f), 0.0f });
    runLeg.Rotations.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f });
    runLeg.Scales.push_back({ glm::vec3(1.0f), 0.0f });
    runClip->Channels["Leg"] = runLeg;

    Animator animator(skeleton);

    // Blend at 50% (factor = 0.5f) -> Expected Leg position Z = 2.0
    animator.SetBlendSpace(walkClip, runClip, 0.5f);
    animator.UpdateAnimation(0.01f);

    glm::mat4 legSocket(1.0f);
    EXPECT_TRUE(animator.GetSocketTransform("Leg", legSocket));
    EXPECT_NEAR(legSocket[3].z, 2.0f, 0.01f);

    // Blend at 100% (factor = 1.0f) -> Expected Leg position Z = 3.0
    animator.SetBlendSpaceFactor(1.0f);
    animator.UpdateAnimation(0.01f);
    EXPECT_TRUE(animator.GetSocketTransform("Leg", legSocket));
    EXPECT_NEAR(legSocket[3].z, 3.0f, 0.01f);
}

TEST(SkeletalAnimationTests, AimOffsetUpperBodyPitch) {
    auto skeleton = CreateRef<Skeleton>();
    skeleton->BoneCounter = 3;
    skeleton->GlobalInverseTransform = glm::mat4(1.0f);
    skeleton->BoneInfoMap["Root"] = { 0, glm::mat4(1.0f) };
    skeleton->BoneInfoMap["Spine"] = { 1, glm::mat4(1.0f) };
    skeleton->BoneInfoMap["Head"] = { 2, glm::mat4(1.0f) };

    SkeletonNode rootNode;
    rootNode.Name = "Root";
    rootNode.Transformation = glm::mat4(1.0f);

    SkeletonNode spineNode;
    spineNode.Name = "Spine";
    spineNode.Transformation = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    SkeletonNode headNode;
    headNode.Name = "Head";
    headNode.Transformation = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.5f, 0.0f));

    spineNode.Children.push_back(headNode);
    rootNode.Children.push_back(spineNode);
    skeleton->RootNode = rootNode;

    Animator animator(skeleton);

    auto baseClip = CreateRef<AnimationClip>();
    baseClip->Duration = 1.0f;
    baseClip->TicksPerSecond = 1.0f;
    animator.PlayAnimation(baseClip);

    // Without Aim Offset
    animator.UpdateAnimation(0.01f);
    glm::mat4 baseHead(1.0f);
    EXPECT_TRUE(animator.GetSocketTransform("Head", baseHead));

    // Apply +45 degrees pitch aim offset
    animator.SetAimPitch(45.0f);
    animator.UpdateAnimation(0.01f);
    glm::mat4 aimedHead(1.0f);
    EXPECT_TRUE(animator.GetSocketTransform("Head", aimedHead));

    // The transform orientation should be rotated by the aim pitch
    EXPECT_NE(baseHead[1][1], aimedHead[1][1]);
}

TEST(SkeletalAnimationTests, ECSComponentsIntegration) {
    auto scene = std::make_shared<Scene>();
    Entity charEntity = scene->CreateEntity("TPSPlayer");

    auto& smc = charEntity.AddComponent<SkeletalMeshComponent>();
    smc.MeshPath = "EngineContent/Meshes/Character.fbx";
    EXPECT_EQ(smc.MeshPath, "EngineContent/Meshes/Character.fbx");
    EXPECT_TRUE(smc.CastShadows);

    auto& anim = charEntity.AddComponent<AnimatorComponent>();
    anim.SetAimOffset(20.0f, 0.0f);
    EXPECT_NEAR(anim.AimPitch, 20.0f, 0.001f);

    anim.SetBlendWeight(0.75f);
    EXPECT_NEAR(anim.BlendWeight, 0.75f, 0.001f);

    // Initial dummy socket query returns identity
    glm::mat4 socketMat = anim.GetSocketTransform("WeaponSocket");
    EXPECT_FLOAT_EQ(socketMat[0][0], 1.0f);
    EXPECT_FLOAT_EQ(socketMat[1][1], 1.0f);
    EXPECT_FLOAT_EQ(socketMat[2][2], 1.0f);
}

TEST(SkeletalAnimationTests, Anim3DGraphNodesSerialization) {
    using namespace Engivix::UI;

    // 1. Test 3D State Node
    Anim3DStateNode stateNode("state_idle", "IdleState");
    stateNode.animationClipPath = "Content/Characters/Idle.fbx";
    stateNode.isLooping = true;
    stateNode.playbackSpeed = 1.25f;

    auto jsonState = stateNode.toJson();
    EXPECT_EQ(jsonState["type"], "Anim3DStateNode");
    EXPECT_EQ(jsonState["animationClipPath"], "Content/Characters/Idle.fbx");
    EXPECT_TRUE(jsonState["isLooping"].get<bool>());
    EXPECT_FLOAT_EQ(jsonState["playbackSpeed"].get<float>(), 1.25f);

    Anim3DStateNode loadedState;
    loadedState.fromJson(jsonState);
    EXPECT_EQ(loadedState.title, "IdleState");
    EXPECT_EQ(loadedState.animationClipPath, "Content/Characters/Idle.fbx");
    EXPECT_TRUE(loadedState.isLooping);
    EXPECT_FLOAT_EQ(loadedState.playbackSpeed, 1.25f);
    EXPECT_NE(loadedState.findOutputPin("Out Pose"), nullptr);

    // 2. Test 1D BlendSpace Node
    Anim3DBlendSpaceNode bsNode("bs_loco", "Locomotion1D");
    bsNode.parameterName = "Speed";
    bsNode.minValue = 0.0f;
    bsNode.maxValue = 600.0f;
    bsNode.clipAPath = "Content/Walk.fbx";
    bsNode.clipBPath = "Content/Run.fbx";

    auto jsonBs = bsNode.toJson();
    EXPECT_EQ(jsonBs["type"], "Anim3DBlendSpaceNode");
    EXPECT_EQ(jsonBs["parameterName"], "Speed");
    EXPECT_FLOAT_EQ(jsonBs["maxValue"].get<float>(), 600.0f);

    Anim3DBlendSpaceNode loadedBs;
    loadedBs.fromJson(jsonBs);
    EXPECT_EQ(loadedBs.parameterName, "Speed");
    EXPECT_EQ(loadedBs.clipAPath, "Content/Walk.fbx");
    EXPECT_EQ(loadedBs.clipBPath, "Content/Run.fbx");
    EXPECT_NE(loadedBs.findOutputPin("Out Pose"), nullptr);

    // 3. Test TPS Aim Offset Node
    Anim3DAimOffsetNode aimNode("aim_tps", "AimOffset");
    aimNode.pitchParam = "AimPitch";
    aimNode.yawParam = "AimYaw";
    aimNode.spineBoneName = "Spine1";

    auto jsonAim = aimNode.toJson();
    EXPECT_EQ(jsonAim["type"], "Anim3DAimOffsetNode");
    EXPECT_EQ(jsonAim["pitchParam"], "AimPitch");
    EXPECT_EQ(jsonAim["yawParam"], "AimYaw");
    EXPECT_EQ(jsonAim["spineBoneName"], "Spine1");

    Anim3DAimOffsetNode loadedAim;
    loadedAim.fromJson(jsonAim);
    EXPECT_EQ(loadedAim.pitchParam, "AimPitch");
    EXPECT_EQ(loadedAim.spineBoneName, "Spine1");
    EXPECT_NE(loadedAim.findInputPin("Base Pose"), nullptr);
    EXPECT_NE(loadedAim.findOutputPin("Out Pose"), nullptr);
}

TEST(SkeletalAnimationTests, KimodoBVHAnimationLoadingAndAnimatorPlayback) {
    auto scene = std::make_shared<Scene>();
    Entity entity = scene->CreateEntity("KimodoTestActor");

    auto& anim = entity.AddComponent<AnimatorComponent>();
    EXPECT_TRUE(anim.RuntimeAnimator != nullptr);

    // Test PlayAnimation with path overload
    std::string testBvhPath = "EngineContent/Animations/Kimodo/kimodo_ninja_flip_and_roll_1794666665.bvh";
    anim.PlayAnimation(testBvhPath, nullptr, true);

    EXPECT_EQ(anim.CurrentAnimationPath, testBvhPath);
    EXPECT_TRUE(anim.IsPlaying);
    EXPECT_TRUE(anim.IsLooping);

    // If file is available on disk, verify Assimp BVH parsing into AnimationClip
    if (std::filesystem::exists(testBvhPath)) {
        auto clip = AnimationClip::LoadFromFile(testBvhPath, nullptr);
        ASSERT_NE(clip, nullptr);
        EXPECT_GT(clip->Duration, 0.0f);
        EXPECT_GT(clip->Channels.size(), 0u);

        anim.PlayAnimation(clip, true);
        EXPECT_TRUE(anim.IsPlaying);
        EXPECT_TRUE(anim.IsLooping);
        if (anim.RuntimeAnimator) {
            anim.RuntimeAnimator->UpdateAnimation(0.033f);
        }
    }
}

TEST(SkeletalAnimationTests, AnimatorScrubbingAndAnimNotifies) {
    // 1. Build a test humanoid skeleton hierarchy: Root -> Spine -> RightHand
    auto skeleton = CreateRef<Skeleton>();
    skeleton->BoneCounter = 3;
    skeleton->GlobalInverseTransform = glm::mat4(1.0f);

    skeleton->BoneInfoMap["Root"] = { 0, glm::mat4(1.0f) };
    skeleton->BoneInfoMap["Spine"] = { 1, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f)) };
    skeleton->BoneInfoMap["RightHand"] = { 2, glm::translate(glm::mat4(1.0f), glm::vec3(-0.5f, -1.5f, 0.0f)) };

    SkeletonNode rootNode;
    rootNode.Name = "Root";
    rootNode.Transformation = glm::mat4(1.0f);

    SkeletonNode spineNode;
    spineNode.Name = "Spine";
    spineNode.Transformation = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    SkeletonNode handNode;
    handNode.Name = "RightHand";
    handNode.Transformation = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 0.5f, 0.0f));

    spineNode.Children.push_back(handNode);
    rootNode.Children.push_back(spineNode);
    skeleton->RootNode = rootNode;

    // 2. Build an AnimationClip with translation on Root over 2.0 seconds (ticks = 50.0, TPS = 25.0)
    auto clip = CreateRef<AnimationClip>();
    clip->Name = "TestScrubClip";
    clip->Duration = 50.0f; // 50 ticks
    clip->TicksPerSecond = 25.0f; // 2.0 seconds
    clip->SkeletonRef = skeleton;

    BoneChannel rootChannel;
    rootChannel.Name = "Root";
    // t=0 -> x=0, t=25 (1s) -> x=10, t=50 (2s) -> x=20
    rootChannel.Positions.push_back({ glm::vec3(0.0f, 0.0f, 0.0f), 0.0f });
    rootChannel.Positions.push_back({ glm::vec3(10.0f, 0.0f, 0.0f), 25.0f });
    rootChannel.Positions.push_back({ glm::vec3(20.0f, 0.0f, 0.0f), 50.0f });
    rootChannel.Rotations.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f });
    rootChannel.Rotations.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 50.0f });
    rootChannel.Scales.push_back({ glm::vec3(1.0f), 0.0f });
    rootChannel.Scales.push_back({ glm::vec3(1.0f), 50.0f });
    clip->Channels["Root"] = rootChannel;

    // 3. Test Animator timeline scrubbing with SetCurrentTime
    Animator animator(skeleton);
    animator.PlayAnimation(clip, true);

    // Scrub to t=0
    animator.SetCurrentTime(0.0f);
    EXPECT_FLOAT_EQ(animator.GetCurrentTime(), 0.0f);
    glm::mat4 socketT0;
    EXPECT_TRUE(animator.GetSocketTransform("Root", socketT0));
    EXPECT_NEAR(socketT0[3][0], 0.0f, 0.001f);

    // Scrub to t=25.0f (midpoint, 1.0s) -> position.x must immediately be 10.0f without tick
    animator.SetCurrentTime(25.0f);
    EXPECT_FLOAT_EQ(animator.GetCurrentTime(), 25.0f);
    glm::mat4 socketT1;
    EXPECT_TRUE(animator.GetSocketTransform("Root", socketT1));
    EXPECT_NEAR(socketT1[3][0], 10.0f, 0.001f);

    // Scrub to t=50.0f (end, 2.0s) -> position.x must immediately be 20.0f
    animator.SetCurrentTime(50.0f);
    EXPECT_FLOAT_EQ(animator.GetCurrentTime(), 50.0f);
    glm::mat4 socketT2;
    EXPECT_TRUE(animator.GetSocketTransform("Root", socketT2));
    EXPECT_NEAR(socketT2[3][0], 20.0f, 0.001f);

    // Test looping scrub: t=60.0f with looping -> 60 % 50 = 10.0f -> position.x should be 4.0f
    animator.SetCurrentTime(60.0f);
    EXPECT_NEAR(animator.GetCurrentTime(), 10.0f, 0.001f);
    glm::mat4 socketLoop;
    EXPECT_TRUE(animator.GetSocketTransform("Root", socketLoop));
    EXPECT_NEAR(socketLoop[3][0], 4.0f, 0.001f);

    // Test non-looping scrub: t=100.0f clamped to Duration (50.0f)
    animator.SetLoop(false);
    animator.SetCurrentTime(100.0f);
    EXPECT_FLOAT_EQ(animator.GetCurrentTime(), 50.0f);
    glm::mat4 socketClamp;
    EXPECT_TRUE(animator.GetSocketTransform("Root", socketClamp));
    EXPECT_NEAR(socketClamp[3][0], 20.0f, 0.001f);

    // 4. Test GetDebugBoneLines()
    animator.SetCurrentTime(0.0f);
    auto debugLines = animator.GetDebugBoneLines();
    // Must contain 2 segments: Root -> Spine, Spine -> RightHand
    EXPECT_GE(debugLines.size(), 2u);
    // First segment starts at Root (0,0,0) and ends at Spine (0,1,0)
    EXPECT_NEAR(debugLines[0].first.x, 0.0f, 0.001f);
    EXPECT_NEAR(debugLines[0].first.y, 0.0f, 0.001f);
    EXPECT_NEAR(debugLines[0].second.y, 1.0f, 0.001f);
    // Second segment starts at Spine (0,1,0) and ends at RightHand (0.5, 1.5, 0.0)
    EXPECT_NEAR(debugLines[1].first.y, 1.0f, 0.001f);
    EXPECT_NEAR(debugLines[1].second.x, 0.5f, 0.001f);
    EXPECT_NEAR(debugLines[1].second.y, 1.5f, 0.001f);

    // 5. Test GetAllBoneNames()
    std::vector<std::string> boneNames;
    animator.GetAllBoneNames(boneNames);
    EXPECT_EQ(boneNames.size(), 3u);
    EXPECT_EQ(boneNames[0], "Root");
    EXPECT_EQ(boneNames[1], "Spine");
    EXPECT_EQ(boneNames[2], "RightHand");

    // 6. Test AnimNotifyEvent adding, removal, and .exanim JSON serialization
    clip->AddNotify("Footstep_L", 0.35f, "Concrete");
    clip->AddNotify("Footstep_R", 0.85f, "Grass");
    clip->AddNotify("Attack_Slash", 1.25f, "Heavy");
    EXPECT_EQ(clip->Notifies.size(), 3u);

    std::filesystem::path tempExanim = std::filesystem::temp_directory_path() / "test_scrub_notifies.exanim";
    bool saveOk = clip->SaveNotifiesToExanim(tempExanim.string());
    EXPECT_TRUE(saveOk);
    EXPECT_TRUE(std::filesystem::exists(tempExanim));

    auto clipLoaded = CreateRef<AnimationClip>();
    clipLoaded->Duration = 50.0f;
    clipLoaded->TicksPerSecond = 25.0f;
    bool loadOk = clipLoaded->LoadNotifiesFromExanim(tempExanim.string());
    EXPECT_TRUE(loadOk);
    EXPECT_EQ(clipLoaded->Notifies.size(), 3u);

    EXPECT_EQ(clipLoaded->Notifies[0].Name, "Footstep_L");
    EXPECT_FLOAT_EQ(clipLoaded->Notifies[0].TimeStamp, 0.35f);
    EXPECT_EQ(clipLoaded->Notifies[0].Payload, "Concrete");

    EXPECT_EQ(clipLoaded->Notifies[1].Name, "Footstep_R");
    EXPECT_FLOAT_EQ(clipLoaded->Notifies[1].TimeStamp, 0.85f);
    EXPECT_EQ(clipLoaded->Notifies[1].Payload, "Grass");

    EXPECT_EQ(clipLoaded->Notifies[2].Name, "Attack_Slash");
    EXPECT_FLOAT_EQ(clipLoaded->Notifies[2].TimeStamp, 1.25f);
    EXPECT_EQ(clipLoaded->Notifies[2].Payload, "Heavy");

    // Test notify removal
    EXPECT_TRUE(clipLoaded->RemoveNotify(1)); // removes Footstep_R
    EXPECT_EQ(clipLoaded->Notifies.size(), 2u);
    EXPECT_EQ(clipLoaded->Notifies[1].Name, "Attack_Slash");

    clipLoaded->ClearNotifies();
    EXPECT_EQ(clipLoaded->Notifies.size(), 0u);

    // Clean up temp file
    std::filesystem::remove(tempExanim);

    // 7. Test AnimatorComponent wrapper methods
    AnimatorComponent animComp;
    animComp.Play(clip, true);
    animComp.SetCurrentTime(25.0f);
    EXPECT_FLOAT_EQ(animComp.GetCurrentTime(), 25.0f);

    auto compLines = animComp.GetDebugBoneLines();
    EXPECT_GE(compLines.size(), 2u);

    std::vector<std::string> compNames;
    animComp.GetAllBoneNames(compNames);
    EXPECT_EQ(compNames.size(), 3u);
}

TEST(SkeletalAnimationTests, LocomotionStateMachine_IdleWalkRunJumpEvaluation) {
    UI::Anim3DStateMachine stateMachine;

    stateMachine.SetParameter("Speed", 0.0f);
    stateMachine.SetParameter("IsGrounded", 1.0f);
    EXPECT_FLOAT_EQ(stateMachine.GetParameter("Speed"), 0.0f);
    EXPECT_FLOAT_EQ(stateMachine.GetParameter("IsGrounded"), 1.0f);

    stateMachine.SetState("Idle");
    EXPECT_EQ(stateMachine.GetCurrentStateName(), "Idle");

    stateMachine.SetState("Walk");
    EXPECT_EQ(stateMachine.GetCurrentStateName(), "Walk");

    stateMachine.SetState("Run");
    EXPECT_EQ(stateMachine.GetCurrentStateName(), "Run");

    stateMachine.SetState("Jump");
    EXPECT_EQ(stateMachine.GetCurrentStateName(), "Jump");
}

TEST(SkeletalAnimationTests, BlueprintVM_AnimationNodesExecution) {
    auto scene = std::make_shared<Scene>();
    auto entity = scene->CreateEntity("AnimTestChar");
    auto& cmc = entity.AddComponent<CharacterMovementComponent>();
    cmc.WalkSpeed = 5.5f;
    cmc.SprintSpeed = 9.5f;
    cmc.IsGrounded = true;
    cmc.Velocity = glm::vec3(0.0f);

    auto& anim = entity.AddComponent<AnimatorComponent>();
    anim.BlendWeight = 0.0f;

    auto graph = std::make_shared<RuntimeGraph>();

    // Event Tick
    RuntimeNode tickNode;
    tickNode.Id = "tick";
    tickNode.NodeType = "event_tick";
    tickNode.OutputPins.push_back({ "tick_out_exec", "Exec", "Flow", "", RuntimePinDirection::Output, false, false, "", {{"set_bs", "Exec"}} });
    tickNode.OutputPins.push_back({ "tick_out_dt", "Delta Seconds", "Float", "0.016", RuntimePinDirection::Output, false, false, "", {} });
    graph->Nodes[tickNode.Id] = tickNode;

    // Pure Node: anim_get_locomotion_state
    RuntimeNode getLocoNode;
    getLocoNode.Id = "get_loco";
    getLocoNode.NodeType = "anim_get_locomotion_state";
    getLocoNode.InputPins.push_back({ "loco_in_target", "Target", "Object", "", RuntimePinDirection::Input, false, false, "", {} });
    getLocoNode.OutputPins.push_back({ "loco_out_statename", "StateName", "String", "", RuntimePinDirection::Output, false, false, "", {} });
    getLocoNode.OutputPins.push_back({ "loco_out_speed", "Speed", "Float", "", RuntimePinDirection::Output, false, false, "", {} });
    getLocoNode.OutputPins.push_back({ "loco_out_grounded", "IsGrounded", "Boolean", "", RuntimePinDirection::Output, false, false, "", {} });
    getLocoNode.OutputPins.push_back({ "loco_out_blend", "BlendFactor", "Float", "", RuntimePinDirection::Output, false, false, "", {{"set_bs", "Factor"}} });
    graph->Nodes[getLocoNode.Id] = getLocoNode;

    // Exec Node: anim_set_blend_space
    RuntimeNode setBsNode;
    setBsNode.Id = "set_bs";
    setBsNode.NodeType = "anim_set_blend_space";
    setBsNode.InputPins.push_back({ "bs_in_exec", "Exec", "Execution", "", RuntimePinDirection::Input, false, false, "", {{"tick", "Exec"}} });
    setBsNode.InputPins.push_back({ "bs_in_target", "Target", "Object", "", RuntimePinDirection::Input, false, false, "", {} });
    setBsNode.InputPins.push_back({ "bs_in_factor", "Factor", "Float", "0.0", RuntimePinDirection::Input, false, false, "", {{"get_loco", "BlendFactor"}} });
    setBsNode.OutputPins.push_back({ "bs_out_exec", "Exec", "Execution", "", RuntimePinDirection::Output, false, false, "", {{"play_anim", "Exec"}} });
    graph->Nodes[setBsNode.Id] = setBsNode;

    // Exec Node: anim_play
    RuntimeNode playNode;
    playNode.Id = "play_anim";
    playNode.NodeType = "anim_play";
    playNode.InputPins.push_back({ "play_in_exec", "Exec", "Execution", "", RuntimePinDirection::Input, false, false, "", {{"set_bs", "Exec"}} });
    playNode.InputPins.push_back({ "play_in_target", "Target", "Object", "", RuntimePinDirection::Input, false, false, "", {} });
    playNode.InputPins.push_back({ "play_in_path", "AnimationPath", "String", "", RuntimePinDirection::Input, false, false, "", {} });
    playNode.InputPins.push_back({ "play_in_loop", "Loop", "Boolean", "true", RuntimePinDirection::Input, false, false, "", {} });
    playNode.InputPins.push_back({ "play_in_speed", "PlaybackSpeed", "Float", "1.5", RuntimePinDirection::Input, false, false, "", {} });
    playNode.OutputPins.push_back({ "play_out_exec", "Exec", "Execution", "", RuntimePinDirection::Output, false, false, "", {} });
    graph->Nodes[playNode.Id] = playNode;

    auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(graph.get());
    ASSERT_NE(ir, nullptr);
    auto ctx = BlueprintFiberVM::CreateContext(*ir, entity, scene.get());

    // Frame 1: Speed = 0.0 m/s (Idle)
    cmc.Velocity = glm::vec3(0.0f);
    BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_tick", { 0.016f });
    EXPECT_NEAR(anim.BlendWeight, 0.0f, 0.01f);
    EXPECT_TRUE(anim.IsPlaying);
    EXPECT_FLOAT_EQ(anim.PlaybackSpeed, 1.5f);

    // Frame 2: Speed = 7.5 m/s (Midway Walk->Run Blend)
    cmc.Velocity = glm::vec3(7.5f, 0.0f, 0.0f);
    BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_tick", { 0.016f });
    EXPECT_NEAR(anim.BlendWeight, 0.5f, 0.05f);

    // Frame 3: Speed = 9.5 m/s (Full Sprint)
    cmc.Velocity = glm::vec3(9.5f, 0.0f, 0.0f);
    BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_tick", { 0.016f });
    EXPECT_NEAR(anim.BlendWeight, 1.0f, 0.01f);
}

TEST(SkeletalAnimationTests, ThirdPersonCharacterScript_LocomotionAnimationUpdate) {
    auto scene = std::make_shared<Scene>();
    auto entity = scene->CreateEntity("TPS_Char");
    auto& cmc = entity.AddComponent<CharacterMovementComponent>();
    cmc.WalkSpeed = 5.5f;
    cmc.SprintSpeed = 9.5f;
    cmc.IsGrounded = true;

    auto& anim = entity.AddComponent<AnimatorComponent>();
    auto& nsc = entity.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    scene->OnRuntimeStart();

    auto* script = dynamic_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);
    script->IdleAnimPath = "EngineContent/Animations/Mannequin/Idle.exanim";
    script->WalkAnimPath = "EngineContent/Animations/Mannequin/Walk.exanim";
    script->RunAnimPath = "EngineContent/Animations/Mannequin/Run.exanim";
    script->JumpAnimPath = "EngineContent/Animations/Mannequin/Jump.exanim";

    // 1. Idle
    cmc.Velocity = glm::vec3(0.0f);
    script->UpdateAnimation(0.016f);
    EXPECT_NEAR(anim.BlendWeight, 0.0f, 0.01f);

    // 2. Sprinting -> blend weight should reach 1.0
    cmc.Velocity = glm::vec3(9.5f, 0.0f, 0.0f);
    script->UpdateAnimation(0.016f);
    EXPECT_NEAR(anim.BlendWeight, 1.0f, 0.01f);

    // 3. Airborne -> jumping
    cmc.IsGrounded = false;
    script->UpdateAnimation(0.016f);
    EXPECT_EQ(anim.TargetAnimationPath, "EngineContent/Animations/Mannequin/Jump.exanim");

    scene->OnRuntimeStop();
}

TEST(SkeletalAnimationTests, ThirdPersonCharacterAutomation_WithSkeletalMesh) {
    auto scene = std::make_shared<Scene>();
    CharacterSetupSettings settings;
    settings.CharacterName = "BP_ThirdPersonCharacter";
    settings.UseSkeletalMesh = true;
    settings.SkeletalMeshPath = "EngineContent/models/Characters/Mannequin/EngivixMannequin.glb";

    Entity player = GameplayPhysicsAutomations::SetupThirdPersonCharacter(scene, settings, false);
    ASSERT_TRUE(player.IsValid());

    EXPECT_TRUE(player.HasComponent<SkeletalMeshComponent>());
    EXPECT_TRUE(player.HasComponent<AnimatorComponent>());
    EXPECT_EQ(player.GetComponent<SkeletalMeshComponent>().MeshPath, "EngineContent/models/Characters/Mannequin/EngivixMannequin.glb");
}

TEST(SkeletalAnimationTests, JumpCycleLifecycle_TakeoffApexLandTransitions) {
    auto scene = std::make_shared<Scene>();
    auto entity = scene->CreateEntity("JumpLifecycleChar");
    auto& cmc = entity.AddComponent<CharacterMovementComponent>();
    cmc.WalkSpeed = 5.5f;
    cmc.SprintSpeed = 9.5f;
    cmc.IsGrounded = true;

    auto& anim = entity.AddComponent<AnimatorComponent>();
    auto& nsc = entity.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    scene->OnRuntimeStart();

    auto* script = dynamic_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);

    script->IdleAnimPath = "Idle.exanim";
    script->WalkAnimPath = "Walk.exanim";
    script->RunAnimPath = "Run.exanim";
    script->JumpStartAnimPath = "JumpStart.exanim";
    script->InAirAnimPath = "InAir.exanim";
    script->LandAnimPath = "Land.exanim";

    // 1. Grounded Idle
    cmc.Velocity = glm::vec3(0.0f);
    cmc.IsGrounded = true;
    script->UpdateAnimation(0.016f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::Idle);
    EXPECT_FALSE(script->IsAirborne());
    EXPECT_FALSE(script->IsLanding());

    // 2. Liftoff: Jump Triggered
    cmc.IsGrounded = false;
    cmc.Velocity.y = 8.5f;
    if (cmc.OnJumped) cmc.OnJumped();
    script->UpdateAnimation(0.016f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::JumpStart);
    EXPECT_TRUE(script->IsAirborne());
    EXPECT_EQ(anim.TargetAnimationPath, "JumpStart.exanim");

    // 3. Apex / Falling: Transition to InAir loop
    cmc.Velocity.y = -1.5f; // falling
    script->UpdateAnimation(0.26f); // past JumpStartDuration
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::InAir);
    EXPECT_TRUE(script->IsAirborne());
    EXPECT_EQ(anim.TargetAnimationPath, "InAir.exanim");

    // 4. Touchdown: Landing Recovery
    cmc.IsGrounded = true;
    cmc.Velocity = glm::vec3(0.0f);
    if (cmc.OnLanded) cmc.OnLanded(6.5f);
    script->UpdateAnimation(0.016f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::LandRecovery);
    EXPECT_TRUE(script->IsLanding());
    EXPECT_FLOAT_EQ(script->GetImpactSpeedOnLanding(), 6.5f);
    EXPECT_EQ(anim.TargetAnimationPath, "Land.exanim");

    // 5. Stationary Recovery Timeout -> Back to Idle
    script->UpdateAnimation(0.25f); // past LandRecoveryDuration (0.22s)
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::Idle);
    EXPECT_FALSE(script->IsLanding());
    EXPECT_FALSE(script->IsAirborne());

    scene->OnRuntimeStop();
}

TEST(SkeletalAnimationTests, JumpCycle_WalkOffLedgeEntersInAirDirectly) {
    auto scene = std::make_shared<Scene>();
    auto entity = scene->CreateEntity("LedgeChar");
    auto& cmc = entity.AddComponent<CharacterMovementComponent>();
    cmc.WalkSpeed = 5.5f;
    cmc.IsGrounded = true;

    auto& anim = entity.AddComponent<AnimatorComponent>();
    auto& nsc = entity.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    scene->OnRuntimeStart();
    auto* script = dynamic_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);

    script->IdleAnimPath = "Idle.exanim";
    script->WalkAnimPath = "Walk.exanim";
    script->JumpStartAnimPath = "JumpStart.exanim";
    script->InAirAnimPath = "InAir.exanim";

    // Walking forward
    cmc.Velocity = glm::vec3(4.0f, 0.0f, 0.0f);
    script->UpdateAnimation(0.016f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::Walk);

    // Suddenly walks off ledge into air without jumping (Velocity.y <= 0.5f)
    cmc.IsGrounded = false;
    cmc.Velocity = glm::vec3(4.0f, -0.2f, 0.0f);
    script->UpdateAnimation(0.016f);
    // Must skip JumpStart and enter InAir directly!
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::InAir);
    EXPECT_TRUE(script->IsAirborne());
    EXPECT_EQ(anim.TargetAnimationPath, "InAir.exanim");

    scene->OnRuntimeStop();
}

TEST(SkeletalAnimationTests, JumpCycle_LandRecoveryCanceledByFastMovement) {
    auto scene = std::make_shared<Scene>();
    auto entity = scene->CreateEntity("FastLandChar");
    auto& cmc = entity.AddComponent<CharacterMovementComponent>();
    cmc.WalkSpeed = 5.5f;
    cmc.SprintSpeed = 9.5f;

    auto& anim = entity.AddComponent<AnimatorComponent>();
    auto& nsc = entity.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    scene->OnRuntimeStart();
    auto* script = dynamic_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);

    script->RunAnimPath = "Run.exanim";
    script->LandAnimPath = "Land.exanim";

    // Airborne falling
    cmc.IsGrounded = false;
    cmc.Velocity = glm::vec3(6.0f, -5.0f, 0.0f);
    script->UpdateAnimation(0.016f);

    // Touchdown while running at 6.0 m/s >= LandCancelSpeed (1.5 m/s)
    cmc.IsGrounded = true;
    cmc.Velocity = glm::vec3(6.0f, 0.0f, 0.0f);
    if (cmc.OnLanded) cmc.OnLanded(5.0f);
    script->UpdateAnimation(0.016f);

    // Land recovery is triggered initially
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::LandRecovery);

    // Next update while actively moving fast -> cancels landing squat and blends directly into Run
    script->UpdateAnimation(0.06f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::Run);
    EXPECT_EQ(anim.TargetAnimationPath, "Run.exanim");

    scene->OnRuntimeStop();
}

TEST(SkeletalAnimationTests, Anim3DJumpStateMachineNode_GraphSerialization) {
    UI::Anim3DJumpStateMachineNode node("jsm_1", "Player Jump Machine");
    node.jumpStartClipPath = "Animations/JumpStart.exanim";
    node.inAirClipPath = "Animations/InAir.exanim";
    node.landRecoveryClipPath = "Animations/LandRecovery.exanim";
    node.jumpStartDuration = 0.28f;
    node.landRecoveryDuration = 0.20f;
    node.landCancelSpeedThreshold = 1.8f;

    nlohmann::json j = node.toJson();
    EXPECT_EQ(j["jumpStartClipPath"], "Animations/JumpStart.exanim");
    EXPECT_EQ(j["inAirClipPath"], "Animations/InAir.exanim");
    EXPECT_EQ(j["landRecoveryClipPath"], "Animations/LandRecovery.exanim");
    EXPECT_FLOAT_EQ(j["jumpStartDuration"], 0.28f);
    EXPECT_FLOAT_EQ(j["landRecoveryDuration"], 0.20f);
    EXPECT_FLOAT_EQ(j["landCancelSpeedThreshold"], 1.8f);

    UI::Anim3DJumpStateMachineNode loadedNode("jsm_2", "Loaded");
    loadedNode.fromJson(j);
    EXPECT_EQ(loadedNode.jumpStartClipPath, "Animations/JumpStart.exanim");
    EXPECT_EQ(loadedNode.inAirClipPath, "Animations/InAir.exanim");
    EXPECT_EQ(loadedNode.landRecoveryClipPath, "Animations/LandRecovery.exanim");
    EXPECT_FLOAT_EQ(loadedNode.jumpStartDuration, 0.28f);
    EXPECT_FLOAT_EQ(loadedNode.landRecoveryDuration, 0.20f);
    EXPECT_FLOAT_EQ(loadedNode.landCancelSpeedThreshold, 1.8f);

    UI::Anim3DStateMachine sm;
    std::string s1 = sm.EvaluateJumpCycle(true, 0.0f, 0.0f, 0.016f);
    EXPECT_EQ(s1, "Idle");

    std::string s2 = sm.EvaluateJumpCycle(false, 8.5f, 0.0f, 0.016f);
    EXPECT_EQ(s2, "JumpStart");

    std::string s3 = sm.EvaluateJumpCycle(false, -2.0f, 0.0f, 0.30f);
    EXPECT_EQ(s3, "InAir");

    std::string s4 = sm.EvaluateJumpCycle(true, 0.0f, 0.0f, 0.016f);
    EXPECT_EQ(s4, "LandRecovery");
}

TEST(SkeletalAnimationTests, Anim3DJumpStateMachine_FullLifecycleAndLedgeFall) {
    auto graph = CreateRef<UI::Graph>();
    auto jsm = CreateRef<UI::Anim3DJumpStateMachineNode>("jump_sm_1", "Jump_Fall_Land");
    jsm->jumpStartDuration = 0.25f;
    jsm->landRecoveryDuration = 0.22f;
    jsm->landCancelSpeedThreshold = 1.5f;
    jsm->jumpVelocityThreshold = 0.5f;
    graph->addNode(jsm);

    UI::Anim3DStateMachine sm;
    sm.LoadFromGraph(graph);

    // 1. Walk off a cliff/ledge with downward velocity -> directly enters InAir
    EXPECT_EQ(sm.EvaluateJumpCycle(true, 0.0f, 3.0f, 0.016f), "Walk");
    EXPECT_EQ(sm.EvaluateJumpCycle(false, -1.2f, 3.0f, 0.016f), "InAir");

    // 2. Touchdown from cliff fall -> MUST trigger LandRecovery
    EXPECT_EQ(sm.EvaluateJumpCycle(true, 0.0f, 0.0f, 0.016f), "LandRecovery");

    // 3. Fast movement during LandRecovery cancels recovery early into Walk/Run
    EXPECT_EQ(sm.EvaluateJumpCycle(true, 0.0f, 6.5f, 0.016f), "Run");

    // 4. Jump from standstill -> JumpStart -> timer expires -> InAir -> LandRecovery -> Idle
    EXPECT_EQ(sm.EvaluateJumpCycle(false, 7.5f, 0.0f, 0.05f), "JumpStart");
    EXPECT_EQ(sm.EvaluateJumpCycle(false, 4.0f, 0.0f, 0.10f), "JumpStart");
    EXPECT_EQ(sm.EvaluateJumpCycle(false, 1.0f, 0.0f, 0.15f), "InAir"); // Total > 0.25s
    EXPECT_EQ(sm.EvaluateJumpCycle(true, 0.0f, 0.0f, 0.016f), "LandRecovery");
    EXPECT_EQ(sm.EvaluateJumpCycle(true, 0.0f, 0.0f, 0.25f), "Idle");
}

TEST(SkeletalAnimationTests, Anim3DStateMachine_EvaluateWithGraphClipsAndBlendTimes) {
    auto graph = CreateRef<UI::Graph>();

    auto idle = CreateRef<UI::Anim3DStateNode>("idle", "Idle");
    idle->animationClipPath = "assets/animations/Idle.fbx";
    graph->addNode(idle);

    auto loco = CreateRef<UI::Anim3DBlendSpaceNode>("loco", "Locomotion_1D");
    loco->clipAPath = "assets/animations/Walk.fbx";
    loco->clipBPath = "assets/animations/Run.fbx";
    graph->addNode(loco);

    auto jsm = CreateRef<UI::Anim3DJumpStateMachineNode>("jump_sm", "Jump_Fall_Land");
    jsm->jumpStartClipPath = "assets/animations/Jump_Start.fbx";
    jsm->inAirClipPath = "assets/animations/In_Air_Loop.fbx";
    jsm->landRecoveryClipPath = "assets/animations/Land_Recovery.fbx";
    jsm->jumpStartBlendTime = 0.07f;
    jsm->inAirBlendTime = 0.14f;
    jsm->landRecoveryBlendTime = 0.05f;
    jsm->locomotionBlendTime = 0.19f;
    graph->addNode(jsm);

    UI::Anim3DStateMachine sm;
    sm.LoadFromGraph(graph);

    auto rIdle = sm.Evaluate(true, 0.0f, 0.0f, 0.016f);
    EXPECT_EQ(rIdle.StateName, "Idle");
    EXPECT_EQ(rIdle.ClipPath, "assets/animations/Idle.fbx");
    EXPECT_TRUE(rIdle.IsLooping);

    auto rJump = sm.Evaluate(false, 8.0f, 0.0f, 0.016f);
    EXPECT_EQ(rJump.StateName, "JumpStart");
    EXPECT_EQ(rJump.ClipPath, "assets/animations/Jump_Start.fbx");
    EXPECT_FALSE(rJump.IsLooping);
    EXPECT_FLOAT_EQ(rJump.BlendDuration, 0.07f);
    EXPECT_TRUE(rJump.StateChanged);

    auto rAir = sm.Evaluate(false, -1.5f, 0.0f, 0.016f);
    EXPECT_EQ(rAir.StateName, "InAir");
    EXPECT_EQ(rAir.ClipPath, "assets/animations/In_Air_Loop.fbx");
    EXPECT_TRUE(rAir.IsLooping);
    EXPECT_FLOAT_EQ(rAir.BlendDuration, 0.14f);
    EXPECT_TRUE(rAir.StateChanged);

    auto rLand = sm.Evaluate(true, 0.0f, 0.0f, 0.016f);
    EXPECT_EQ(rLand.StateName, "LandRecovery");
    EXPECT_EQ(rLand.ClipPath, "assets/animations/Land_Recovery.fbx");
    EXPECT_FALSE(rLand.IsLooping);
    EXPECT_FLOAT_EQ(rLand.BlendDuration, 0.05f);
    EXPECT_TRUE(rLand.StateChanged);

    auto rRun = sm.Evaluate(true, 0.0f, 7.0f, 0.016f);
    EXPECT_EQ(rRun.StateName, "Run");
    EXPECT_EQ(rRun.ClipPath, "assets/animations/Run.fbx");
    EXPECT_TRUE(rRun.IsLooping);
    EXPECT_FLOAT_EQ(rRun.BlendDuration, 0.19f);
    EXPECT_TRUE(rRun.StateChanged);
}

TEST(SkeletalAnimationTests, ThirdPersonCharacterScript_AnimGraphJumpCycleIntegration) {
    // 1. Create and serialize a 3D AnimGraph asset with Jump_Fall_Land state machine
    auto graph = CreateRef<UI::Graph>();
    auto idle = CreateRef<UI::Anim3DStateNode>("idle", "Idle");
    idle->animationClipPath = "assets/test/Idle.fbx";
    graph->addNode(idle);

    auto jsm = CreateRef<UI::Anim3DJumpStateMachineNode>("jump_sm", "Jump_Fall_Land");
    jsm->jumpStartClipPath = "assets/test/Jump_Start.fbx";
    jsm->inAirClipPath = "assets/test/In_Air_Loop.fbx";
    jsm->landRecoveryClipPath = "assets/test/Land_Recovery.fbx";
    jsm->jumpStartDuration = 0.20f;
    jsm->landRecoveryDuration = 0.18f;
    jsm->landCancelSpeedThreshold = 2.0f;
    graph->addNode(jsm);

    std::string tempGraphPath = (std::filesystem::temp_directory_path() / "engivix_test_jump_animgraph.exanim").string();
    {
        nlohmann::json j;
        GraphSerialization::SerializeGraph(j, graph.get());
        std::ofstream out(tempGraphPath, std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out << j.dump(2);
    }

    auto scene = std::make_shared<Scene>();
    Entity player = scene->CreateEntity("JumpPlayer");
    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();
    auto& anim = player.AddComponent<AnimatorComponent>();
    anim.AnimGraphPath = tempGraphPath;

    scene->OnRuntimeStart();

    auto* script = static_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);

    // First UpdateAnimation triggers LoadAnimGraph
    script->UpdateAnimation(0.016f);
    EXPECT_EQ(script->IdleAnimPath, "assets/test/Idle.fbx");
    EXPECT_EQ(script->JumpStartAnimPath, "assets/test/Jump_Start.fbx");
    EXPECT_EQ(script->InAirAnimPath, "assets/test/In_Air_Loop.fbx");
    EXPECT_EQ(script->LandAnimPath, "assets/test/Land_Recovery.fbx");
    EXPECT_FLOAT_EQ(script->JumpStartDuration, 0.20f);
    EXPECT_FLOAT_EQ(script->LandRecoveryDuration, 0.18f);

    // Simulate Jump takeoff -> JumpStart -> InAir -> LandRecovery -> Idle
    auto& move = script->GetMovement();
    move.IsGrounded = false;
    move.Velocity = glm::vec3(0.0f, 7.5f, 0.0f);
    script->UpdateAnimation(0.016f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::JumpStart);
    EXPECT_EQ(anim.CurrentAnimState, "JumpStart");
    EXPECT_EQ(anim.TargetAnimationPath, "assets/test/Jump_Start.fbx");

    // Reach apex / fall
    move.Velocity = glm::vec3(0.0f, -2.0f, 0.0f);
    script->UpdateAnimation(0.05f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::InAir);
    EXPECT_EQ(anim.CurrentAnimState, "InAir");
    EXPECT_EQ(anim.TargetAnimationPath, "assets/test/In_Air_Loop.fbx");

    // Touchdown
    move.IsGrounded = true;
    move.Velocity = glm::vec3(0.0f, 0.0f, 0.0f);
    script->UpdateAnimation(0.016f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::LandRecovery);
    EXPECT_EQ(anim.CurrentAnimState, "LandRecovery");
    EXPECT_EQ(anim.TargetAnimationPath, "assets/test/Land_Recovery.fbx");

    // Finish recovery
    script->UpdateAnimation(0.25f);
    EXPECT_EQ(script->GetLocomotionState(), CharacterLocomotionState::Idle);
    EXPECT_EQ(anim.CurrentAnimState, "Idle");
    EXPECT_EQ(anim.TargetAnimationPath, "assets/test/Idle.fbx");

    scene->OnRuntimeStop();
    std::filesystem::remove(tempGraphPath);
}

TEST(SkeletalAnimationTests, AnimNotify_TimelineFiringAndLoopWrap) {
    auto clip = CreateRef<AnimationClip>();
    clip->Name = "CombatWalk";
    clip->TicksPerSecond = 25.0f;
    clip->Duration = 50.0f; // 2.0 seconds

    clip->AddNotify("Footstep_Left", 0.0f, "L");
    clip->AddNotify("Footstep_Right", 0.5f, "R");
    clip->AddNotify("Attack_Swing_Start", 1.2f, "0.35");
    clip->AddNotify("Attack_Swing_End", 1.8f, "");

    Animator animator;
    std::vector<AnimNotifyEvent> callbackHistory;
    animator.SetNotifyCallback([&](const AnimNotifyEvent& ev) {
        callbackHistory.push_back(ev);
    });

    // 1. Looping playback + exact single trigger per crossing + loop wrap-around
    animator.PlayAnimation(clip, true);
    EXPECT_TRUE(animator.ActiveClipHasNotifyPrefix("Footstep"));
    EXPECT_FALSE(animator.ActiveClipHasNotifyPrefix("NonExistent"));

    // t: 0.0 -> 0.25s (triggers Footstep_Left @ 0.0s once)
    animator.UpdateAnimation(0.25f);
    ASSERT_EQ(animator.GetTriggeredNotifiesThisFrame().size(), 1u);
    EXPECT_EQ(animator.GetTriggeredNotifiesThisFrame()[0].Name, "Footstep_Left");

    // t: 0.25 -> 0.55s (triggers Footstep_Right @ 0.5s)
    animator.UpdateAnimation(0.30f);
    ASSERT_EQ(animator.GetTriggeredNotifiesThisFrame().size(), 1u);
    EXPECT_EQ(animator.GetTriggeredNotifiesThisFrame()[0].Name, "Footstep_Right");

    // t: 0.55 -> 1.25s (triggers Attack_Swing_Start @ 1.2s)
    animator.UpdateAnimation(0.70f);
    ASSERT_EQ(animator.GetTriggeredNotifiesThisFrame().size(), 1u);
    EXPECT_EQ(animator.GetTriggeredNotifiesThisFrame()[0].Name, "Attack_Swing_Start");
    EXPECT_EQ(animator.GetTriggeredNotifiesThisFrame()[0].Payload, "0.35");

    // t: 1.25 -> 2.15s wraps to 0.15s (triggers Attack_Swing_End @ 1.8s AND wrapped Footstep_Left @ 0.0s)
    animator.UpdateAnimation(0.90f);
    ASSERT_EQ(animator.GetTriggeredNotifiesThisFrame().size(), 2u);
    EXPECT_EQ(animator.GetTriggeredNotifiesThisFrame()[0].Name, "Attack_Swing_End");
    EXPECT_EQ(animator.GetTriggeredNotifiesThisFrame()[1].Name, "Footstep_Left");
    EXPECT_EQ(callbackHistory.size(), 5u);

    // 2. Non-looping clamp behavior: should NOT re-fire once clamped at Duration
    callbackHistory.clear();
    animator.PlayAnimation(clip, false);
    animator.UpdateAnimation(2.5f); // Plays all 4 once and clamps at 2.0s
    EXPECT_EQ(callbackHistory.size(), 4u);
    animator.UpdateAnimation(0.5f); // Clamped at end -> zero notifies
    EXPECT_TRUE(animator.GetTriggeredNotifiesThisFrame().empty());
    EXPECT_EQ(callbackHistory.size(), 4u);

    // 3. BlendSpace2D dominant sample notify dispatching (avoids duplicate multi-sample triggers)
    auto bsWalk = CreateRef<AnimationClip>();
    bsWalk->TicksPerSecond = 25.0f;
    bsWalk->Duration = 25.0f; // 1.0s
    bsWalk->AddNotify("Footstep_Left", 0.3f, "walk");

    auto bsRun = CreateRef<AnimationClip>();
    bsRun->TicksPerSecond = 25.0f;
    bsRun->Duration = 25.0f; // 1.0s
    bsRun->AddNotify("Footstep_Right", 0.3f, "run");

    auto bs2d = CreateRef<BlendSpace2D>();
    bs2d->AddSample(glm::vec2(0.0f, 1.0f), bsWalk);
    bs2d->AddSample(glm::vec2(0.0f, 5.0f), bsRun);

    animator.SetBlendSpace2D(bs2d);
    animator.SetBlendSpace2DPosition(glm::vec2(0.0f, 4.8f)); // Closest to bsRun
    EXPECT_TRUE(animator.ActiveClipHasNotifyPrefix("Footstep"));

    animator.UpdateAnimation(0.35f);
    ASSERT_EQ(animator.GetTriggeredNotifiesThisFrame().size(), 1u);
    EXPECT_EQ(animator.GetTriggeredNotifiesThisFrame()[0].Name, "Footstep_Right");
    EXPECT_EQ(animator.GetTriggeredNotifiesThisFrame()[0].Payload, "run");
}

TEST(SkeletalAnimationTests, AnimNotify_FootstepAndMeleeTracerDispatch) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    // Stone floor collider directly beneath the player
    Entity floor = scene->CreateEntity("StoneFloor");
    floor.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    auto& floorRb = floor.AddComponent<RigidbodyComponent>();
    floorRb.Type = RigidbodyComponent::BodyType::Static;
    auto& floorBox = floor.AddComponent<BoxColliderComponent>();
    floorBox.Size = glm::vec3(10.0f, 0.5f, 10.0f);
    floor.AddComponent<PhysicalMaterialComponent>(EPhysicalSurface::Stone);

    // Build combat+footstep clip driven by timeline AnimNotifies
    auto combatClip = CreateRef<AnimationClip>();
    combatClip->Name = "RunAndSwing";
    combatClip->TicksPerSecond = 25.0f;
    combatClip->Duration = 50.0f; // 2.0s
    combatClip->AddNotify("Footstep_Left", 0.2f);
    combatClip->AddNotify("Attack_Swing_Start", 0.5f, "0.35");
    combatClip->AddNotify("Attack_Swing_End", 0.8f);

    Entity player = scene->CreateEntity("Player");
    player.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.35f, 0.0f);
    auto& cmc = player.AddComponent<CharacterMovementComponent>();
    cmc.IsGrounded = true;
    cmc.Velocity = glm::vec3(3.0f, 0.0f, 0.0f); // Moving horizontally

    auto& cc = player.AddComponent<CapsuleColliderComponent>();
    cc.Radius = 0.35f;
    cc.Height = 1.7f;
    player.AddComponent<CharacterControllerComponent>();

    player.AddComponent<AudioSourceComponent>();

    auto& animComp = player.AddComponent<AnimatorComponent>();
    animComp.RuntimeAnimator = CreateRef<Animator>();
    animComp.RuntimeAnimator->PlayAnimation(combatClip, true);

    auto& tracer = player.AddComponent<MeleeWeaponTracerComponent>();
    EXPECT_FALSE(tracer.IsActive);

    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    scene->OnRuntimeStart();
    auto* script = dynamic_cast<ThirdPersonCharacterScript*>(player.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(script, nullptr);
    script->LastFootstepSound.clear();

    // Advance 0.1s (< 0.2s): StepInterval fallback is bypassed because clip has "Footstep*" notifies!
    scene->OnUpdateRuntime(0.10f);
    EXPECT_TRUE(script->LastFootstepSound.empty());
    EXPECT_TRUE(script->LastAnimNotify.empty());
    EXPECT_FALSE(player.GetComponent<MeleeWeaponTracerComponent>().IsActive);

    // Advance 0.15s -> 0.25s: crosses Footstep_Left @ 0.2s -> surface-aware Stone step!
    scene->OnUpdateRuntime(0.15f);
    EXPECT_EQ(script->LastAnimNotify, "Footstep_Left");
    EXPECT_EQ(script->CurrentGroundSurface, EPhysicalSurface::Stone);
    EXPECT_NE(script->LastFootstepSound.find("Footstep_Stone.wav"), std::string::npos);
    EXPECT_FALSE(player.GetComponent<MeleeWeaponTracerComponent>().IsActive);

    // Advance 0.30s -> 0.55s: crosses Attack_Swing_Start @ 0.5s with payload "0.35" -> starts tracer
    scene->OnUpdateRuntime(0.30f);
    EXPECT_EQ(script->LastAnimNotify, "Attack_Swing_Start");
    EXPECT_TRUE(player.GetComponent<MeleeWeaponTracerComponent>().IsActive);
    EXPECT_FLOAT_EQ(player.GetComponent<MeleeWeaponTracerComponent>().AttackDuration, 0.35f);

    // Advance 0.30s -> 0.85s: crosses Attack_Swing_End @ 0.8s -> stops tracer
    scene->OnUpdateRuntime(0.30f);
    EXPECT_EQ(script->LastAnimNotify, "Attack_Swing_End");
    EXPECT_FALSE(player.GetComponent<MeleeWeaponTracerComponent>().IsActive);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

TEST(SkeletalAnimationTests, AnimNotify_BlueprintVMAndLuaScriptDispatch) {
    ScriptEngine::Init();
    auto scene = std::make_shared<Scene>();

    // 1. Setup LuaScript entity receiving OnAnimNotify(name, payload) & direct Attack_Swing_Start(payload)
    std::string tempLuaPath = (std::filesystem::temp_directory_path() / "test_anim_notify.lua").string();
    {
        std::ofstream out(tempLuaPath);
        out << R"(
function OnAnimNotify(name, payload)
    _G.luaNotifyName = name
    _G.luaNotifyPayload = payload
end

function Attack_Swing_Start(payload)
    _G.luaDirectPayload = payload
end
)";
    }

    auto luaClip = CreateRef<AnimationClip>();
    luaClip->Name = "LuaSwing";
    luaClip->TicksPerSecond = 25.0f;
    luaClip->Duration = 25.0f; // 1.0s
    luaClip->AddNotify("Attack_Swing_Start", 0.2f, "heavy_slash");

    Entity luaEnt = scene->CreateEntity("LuaActor");
    auto& luaAnim = luaEnt.AddComponent<AnimatorComponent>();
    luaAnim.RuntimeAnimator = CreateRef<Animator>();
    luaAnim.RuntimeAnimator->PlayAnimation(luaClip, false);
    auto& luaNsc = luaEnt.AddComponent<NativeScriptComponent>();
    luaNsc.ScriptName = tempLuaPath;

    // 2. Setup BlueprintScriptInstance entity receiving both "event_anim_notify" and "AnimNotify_HeavyHit"
    auto bpAsset = CreateRef<BlueprintAsset>();
    bpAsset->BlueprintName = "NotifyTestBP";
    bpAsset->GeneratedClass->MainGraph = std::make_shared<RuntimeGraph>();
    auto graph = bpAsset->GeneratedClass->MainGraph;

    // Node A: event_anim_notify -> set_var("BPNotifyName") -> set_var("BPNotifyPayload")
    RuntimeNode evNotify;
    evNotify.Id = "ev_notify";
    evNotify.NodeType = "event_anim_notify";
    evNotify.OutputPins.push_back({ "ev_exec", "Exec", Pins::Exec, "", RuntimePinDirection::Output, false, false, "", {{"set_name", "Exec"}} });
    evNotify.OutputPins.push_back({ "ev_name", "NotifyName", Pins::String, "", RuntimePinDirection::Output, false, false, "", {{"set_name", "Value"}} });
    evNotify.OutputPins.push_back({ "ev_payload", "Payload", Pins::String, "", RuntimePinDirection::Output, false, false, "", {{"set_payload", "Value"}} });
    graph->Nodes[evNotify.Id] = evNotify;

    RuntimeNode setName;
    setName.Id = "set_name";
    setName.NodeType = "set_var";
    setName.VariableId = "BPNotifyName";
    setName.InputPins.push_back({ "sn_exec", "Exec", Pins::Exec, "", RuntimePinDirection::Input, false, false, "", {{"ev_notify", "Exec"}} });
    setName.InputPins.push_back({ "sn_val", "Value", Pins::String, "", RuntimePinDirection::Input, false, false, "", {{"ev_notify", "NotifyName"}} });
    setName.OutputPins.push_back({ "sn_out", "Exec", Pins::Exec, "", RuntimePinDirection::Output, false, false, "", {{"set_payload", "Exec"}} });
    graph->Nodes[setName.Id] = setName;

    RuntimeNode setPayload;
    setPayload.Id = "set_payload";
    setPayload.NodeType = "set_var";
    setPayload.VariableId = "BPNotifyPayload";
    setPayload.InputPins.push_back({ "sp_exec", "Exec", Pins::Exec, "", RuntimePinDirection::Input, false, false, "", {{"set_name", "Exec"}} });
    setPayload.InputPins.push_back({ "sp_val", "Value", Pins::String, "", RuntimePinDirection::Input, false, false, "", {{"ev_notify", "Payload"}} });
    setPayload.OutputPins.push_back({ "sp_out", "Exec", Pins::Exec, "", RuntimePinDirection::Output, false, false, "", {} });
    graph->Nodes[setPayload.Id] = setPayload;

    // Node B: AnimNotify_HeavyHit -> set_var("BPDirectPayload")
    RuntimeNode evHeavy;
    evHeavy.Id = "ev_heavy";
    evHeavy.NodeType = "AnimNotify_HeavyHit";
    evHeavy.OutputPins.push_back({ "eh_exec", "Exec", Pins::Exec, "", RuntimePinDirection::Output, false, false, "", {{"set_direct", "Exec"}} });
    evHeavy.OutputPins.push_back({ "eh_payload", "Payload", Pins::String, "", RuntimePinDirection::Output, false, false, "", {{"set_direct", "Value"}} });
    graph->Nodes[evHeavy.Id] = evHeavy;

    RuntimeNode setDirect;
    setDirect.Id = "set_direct";
    setDirect.NodeType = "set_var";
    setDirect.VariableId = "BPDirectPayload";
    setDirect.InputPins.push_back({ "sd_exec", "Exec", Pins::Exec, "", RuntimePinDirection::Input, false, false, "", {{"ev_heavy", "Exec"}} });
    setDirect.InputPins.push_back({ "sd_val", "Value", Pins::String, "", RuntimePinDirection::Input, false, false, "", {{"ev_heavy", "Payload"}} });
    setDirect.OutputPins.push_back({ "sd_out", "Exec", Pins::Exec, "", RuntimePinDirection::Output, false, false, "", {} });
    graph->Nodes[setDirect.Id] = setDirect;

    AssetHandle bpHandle = 999888777ULL;
    AssetManager::AddAssetToCache(bpHandle, bpAsset);

    auto bpClip = CreateRef<AnimationClip>();
    bpClip->Name = "BPCombo";
    bpClip->TicksPerSecond = 25.0f;
    bpClip->Duration = 25.0f; // 1.0s
    bpClip->AddNotify("HeavyHit", 0.25f, "crit_2x");

    Entity bpEnt = scene->CreateEntity("BPActor");
    auto& bpComp = bpEnt.AddComponent<BlueprintComponent>();
    bpComp.BlueprintAsset = bpHandle;
    bpComp.BlueprintName = "NotifyTestBP";
    auto& bpAnim = bpEnt.AddComponent<AnimatorComponent>();
    bpAnim.RuntimeAnimator = CreateRef<Animator>();
    bpAnim.RuntimeAnimator->PlayAnimation(bpClip, false);
    auto& bpNsc = bpEnt.AddComponent<NativeScriptComponent>();
    bpNsc.InstantiateScript = [bpHandle]() { return static_cast<ScriptableEntity*>(new BlueprintScriptInstance(bpHandle)); };
    bpNsc.DestroyScript = [](NativeScriptComponent* nsc) { delete nsc->Instance; nsc->Instance = nullptr; };

    scene->OnRuntimeStart();

    // Advance 0.30s -> triggers both Lua (0.2s) and Blueprint (0.25s) notifies via Scene::OnUpdateRuntime
    scene->OnUpdateRuntime(0.30f);

    // Re-fetch components (m_Registry.sort<NativeScriptComponent>() may swap storage slots)
    auto* luaScript = dynamic_cast<LuaScript*>(luaEnt.GetComponent<NativeScriptComponent>().Instance);
    EXPECT_NE(luaScript, nullptr);
    if (luaScript && luaScript->GetLuaState()) {
        EXPECT_EQ(luaScript->GetGlobalString("luaNotifyName"), "Attack_Swing_Start");
        EXPECT_EQ(luaScript->GetGlobalString("luaNotifyPayload"), "heavy_slash");
        EXPECT_EQ(luaScript->GetGlobalString("luaDirectPayload"), "heavy_slash");
    }

    // Verify FiberIR variables updated by event_anim_notify & AnimNotify_HeavyHit
    auto* bpInst = dynamic_cast<BlueprintScriptInstance*>(bpEnt.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(bpInst, nullptr);
    ASSERT_TRUE(bpInst->IsUsingFiberIR());
    const auto* ir = bpInst->GetCompiledIR();
    ASSERT_NE(ir, nullptr);
    const auto& slots = bpInst->GetFiberContext().InstanceVarSlots;
    EXPECT_EQ(std::get<std::string>(slots[ir->FindVariableSlot("BPNotifyName")]), "HeavyHit");
    EXPECT_EQ(std::get<std::string>(slots[ir->FindVariableSlot("BPNotifyPayload")]), "crit_2x");
    EXPECT_EQ(std::get<std::string>(slots[ir->FindVariableSlot("BPDirectPayload")]), "crit_2x");

    scene->OnRuntimeStop();
    std::filesystem::remove(tempLuaPath);
}

TEST(SkeletalAnimationTests, Inertialization_SingleClipSwitchDecayAndRapidInterrupts) {
    auto skeleton = CreateRef<Skeleton>();
    skeleton->RootNode.Name = "Root";
    skeleton->RootNode.Transformation = glm::mat4(1.0f);
    SkeletonNode hip;
    hip.Name = "Hips";
    hip.Transformation = glm::mat4(1.0f);
    skeleton->RootNode.Children.push_back(hip);
    BoneInfo info;
    info.ID = 0;
    info.OffsetMatrix = glm::mat4(1.0f);
    skeleton->BoneInfoMap["Hips"] = info;
    skeleton->BoneCounter = 1;
    skeleton->GlobalInverseTransform = glm::mat4(1.0f);

    auto makeSingleBoneClip = [&](const std::string& name, float posX, float rotZDeg, float durationTicks = 30.0f) {
        auto clip = CreateRef<AnimationClip>();
        clip->Name = name;
        clip->TicksPerSecond = 30.0f;
        clip->Duration = durationTicks;
        clip->SkeletonRef = skeleton;

        BoneChannel ch;
        ch.Name = "Hips";
        ch.Positions.push_back({ glm::vec3(posX, 1.0f, 0.0f), 0.0f });
        ch.Positions.push_back({ glm::vec3(posX, 1.0f, 0.0f), durationTicks });
        glm::quat q = glm::angleAxis(glm::radians(rotZDeg), glm::vec3(0.0f, 0.0f, 1.0f));
        ch.Rotations.push_back({ q, 0.0f });
        ch.Rotations.push_back({ q, durationTicks });
        ch.Scales.push_back({ glm::vec3(1.0f), 0.0f });
        ch.Scales.push_back({ glm::vec3(1.0f), durationTicks });
        clip->Channels["Hips"] = ch;
        return clip;
    };

    auto clipA = makeSingleBoneClip("Attack", 0.0f, 0.0f);
    auto clipB = makeSingleBoneClip("Dodge",  2.0f, 45.0f);
    auto clipC = makeSingleBoneClip("Run",   -1.0f, -30.0f);

    Animator animator(skeleton);
    animator.PlayAnimation(clipA, true);
    animator.SetInertializationEnabled(true);
    EXPECT_TRUE(animator.IsInertializationEnabled());

    // Start in Attack pose
    animator.UpdateAnimation(0.05f);
    EXPECT_FALSE(animator.IsInertializing());

    // CrossFade Attack -> Dodge: should route through single-clip Inertialization
    animator.CrossFade(clipB, 0.20f, true);
    EXPECT_FALSE(animator.IsCrossFading());
    EXPECT_TRUE(animator.IsInertializing());
    EXPECT_EQ(animator.GetCurrentAnimation(), clipB);
    EXPECT_NEAR(animator.GetInertializationWeight(), 1.0f, 1e-4f);

    // Advance halfway (0.10s / 0.20s): quintic weight should be 0.5 and smoothly blended
    animator.UpdateAnimation(0.10f);
    EXPECT_TRUE(animator.IsInertializing());
    EXPECT_NEAR(animator.GetInertializationWeight(), 0.5f, 1e-2f);
    const auto& matsMid = animator.GetFinalBoneMatrices();
    ASSERT_FALSE(matsMid.empty());
    EXPECT_TRUE(std::isfinite(matsMid[0][3][0]));
    EXPECT_GT(matsMid[0][3][0], 0.2f);
    EXPECT_LT(matsMid[0][3][0], 1.8f);

    // Rapid mid-blend interrupt Dodge -> Run (no double-blend explosion!)
    animator.CrossFade(clipC, 0.20f, true);
    EXPECT_FALSE(animator.IsCrossFading());
    EXPECT_TRUE(animator.IsInertializing());
    EXPECT_EQ(animator.GetCurrentAnimation(), clipC);

    // Advance past blend duration -> inertialization completes cleanly at Run pose
    animator.UpdateAnimation(0.25f);
    EXPECT_FALSE(animator.IsInertializing());
    EXPECT_NEAR(animator.GetInertializationWeight(), 0.0f, 1e-5f);
    const auto& matsEnd = animator.GetFinalBoneMatrices();
    ASSERT_FALSE(matsEnd.empty());
    EXPECT_NEAR(matsEnd[0][3][0], -1.0f, 1e-3f);
}

TEST(SkeletalAnimationTests, AnimationClip_DualFormatCookedBinaryDDCRoundTrip) {
    // 1. Direct binary round-trip preserves tracks & notifies
    AnimationClip src;
    src.Name = "CookedSlash";
    src.Duration = 22.0f;
    src.TicksPerSecond = 30.0f;
    src.AddNotify("Attack_Swing_Start", 0.25f, "sword");
    src.AddNotify("Footstep_Left", 0.60f, "L");
    BoneChannel ch;
    ch.Name = "Hips";
    ch.Positions.push_back({ glm::vec3(1.0f, 2.0f, 3.0f), 0.0f });
    ch.Positions.push_back({ glm::vec3(4.0f, 5.0f, 6.0f), 22.0f });
    ch.Rotations.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f });
    ch.Scales.push_back({ glm::vec3(1.0f), 0.0f });
    src.Channels["Hips"] = ch;

    std::vector<uint8_t> blob;
    ASSERT_TRUE(src.SerializeCookedBinary(blob));
    ASSERT_GT(blob.size(), 32u);

    AnimationClip dst;
    ASSERT_TRUE(dst.DeserializeCookedBinary(blob.data(), blob.size()));
    EXPECT_EQ(dst.Name, "CookedSlash");
    EXPECT_FLOAT_EQ(dst.Duration, 22.0f);
    EXPECT_FLOAT_EQ(dst.TicksPerSecond, 30.0f);
    ASSERT_EQ(dst.Channels.size(), 1u);
    ASSERT_TRUE(dst.Channels.count("Hips") == 1u);
    EXPECT_EQ(dst.Channels["Hips"].Positions.size(), 2u);
    EXPECT_FLOAT_EQ(dst.Channels["Hips"].Positions[1].Position.x, 4.0f);
    ASSERT_EQ(dst.Notifies.size(), 2u);
    EXPECT_EQ(dst.Notifies[0].Name, "Attack_Swing_Start");
    EXPECT_EQ(dst.Notifies[0].Payload, "sword");

    // 2. Truncated / corrupt blob safely fails
    EXPECT_FALSE(dst.DeserializeCookedBinary(blob.data(), 10));
    std::vector<uint8_t> bad = blob;
    bad[0] = 'X';
    EXPECT_FALSE(dst.DeserializeCookedBinary(bad.data(), bad.size()));

    // 3. End-to-end JSON .exanim -> DDC miss (cook) -> RAM clear -> DDC hit -> JSON edit invalidates
    const std::string prevDdc = DerivedDataCache::GetCacheDirectory();
    const auto tempDir = std::filesystem::temp_directory_path() / "engivix_anim_ddc_test";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);
    DerivedDataCache::SetCacheDirectory((tempDir / "ddc").string());
    DerivedDataCache::ResetStats();

    const std::string exanimPath = (tempDir / "test_run.exanim").string();
    auto writeExanimJson = [&](const std::string& clipName, float posX) {
        nlohmann::json j = {
            { "name", clipName },
            { "fps", 30.0f },
            { "duration", 1.0f },
            { "tracks", {
                { "Hips", {
                    { "positions", { { 0.0f, posX, 1.0f, 0.0f }, { 30.0f, posX, 1.0f, 0.0f } } },
                    { "rotations", { { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } } },
                    { "scales", { { 0.0f, 1.0f, 1.0f, 1.0f } } }
                }}
            }}
        };
        std::ofstream out(exanimPath);
        out << j.dump();
    };

    writeExanimJson("RunV1", 1.5f);
    AnimationClip::ClearCache();
    auto first = AnimationClip::LoadFromFile(exanimPath);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->Name, "RunV1");
    EXPECT_FLOAT_EQ(first->Channels["Hips"].Positions[0].Position.x, 1.5f);
    EXPECT_GE(DerivedDataCache::GetStats().Misses, 1u);

    // Clear RAM cache -> second load MUST hit binary DDC cache!
    const uint64_t hitsBefore = DerivedDataCache::GetStats().Hits;
    AnimationClip::ClearCache();
    auto second = AnimationClip::LoadFromFile(exanimPath);
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(second->Name, "RunV1");
    EXPECT_FLOAT_EQ(second->Channels["Hips"].Positions[0].Position.x, 1.5f);
    EXPECT_EQ(DerivedDataCache::GetStats().Hits, hitsBefore + 1u);

    // Edit source JSON (as AI or user would) -> content hash changes -> auto re-cooks RunV2!
    writeExanimJson("RunV2", 9.25f);
    AnimationClip::ClearCache();
    auto third = AnimationClip::LoadFromFile(exanimPath);
    ASSERT_NE(third, nullptr);
    EXPECT_EQ(third->Name, "RunV2");
    EXPECT_FLOAT_EQ(third->Channels["Hips"].Positions[0].Position.x, 9.25f);

    DerivedDataCache::SetCacheDirectory(prevDdc);
    std::filesystem::remove_all(tempDir, ec);
}




