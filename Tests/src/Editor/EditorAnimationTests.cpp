#include <gtest/gtest.h>
#include "EngivixUI/Runtime/Animation/AnimGraph.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/AssetManager.h"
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
#include "Editor/Scripting/Python/PythonEngine.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "Editor/Viewport/AnimViewportClient.h"
#include <glm/gtc/quaternion.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>

using namespace Engivix;

TEST(SkeletalAnimationTests, KimodoDownloadProgressReportingAndTracking) {
    float lastPct = 0.0f;
    uint64_t lastDownloaded = 0;
    uint64_t lastTotal = 0;
    int callbackCalls = 0;

    PythonEngine::SetDownloadProgressCallback([&](float pct, uint64_t downloaded, uint64_t total) {
        lastPct = pct;
        lastDownloaded = downloaded;
        lastTotal = total;
        callbackCalls++;
    });

    // Report initial progress (streaming 25%)
    PythonEngine::ReportDownloadProgress(25.0f, 250000000ULL, 1000000000ULL);
    EXPECT_EQ(callbackCalls, 1);
    EXPECT_FLOAT_EQ(lastPct, 25.0f);
    EXPECT_EQ(lastDownloaded, 250000000ULL);
    EXPECT_EQ(lastTotal, 1000000000ULL);

    auto state1 = PythonEngine::GetDownloadProgress();
    EXPECT_FLOAT_EQ(state1.Pct, 25.0f);
    EXPECT_EQ(state1.DownloadedBytes, 250000000ULL);
    EXPECT_EQ(state1.TotalBytes, 1000000000ULL);
    EXPECT_TRUE(state1.IsDownloading);

    // Report completion (100%)
    PythonEngine::ReportDownloadProgress(100.0f, 1000000000ULL, 1000000000ULL);
    EXPECT_EQ(callbackCalls, 2);
    EXPECT_FLOAT_EQ(lastPct, 100.0f);

    auto state2 = PythonEngine::GetDownloadProgress();
    EXPECT_FLOAT_EQ(state2.Pct, 100.0f);
    EXPECT_FALSE(state2.IsDownloading);

    // Reset callback
    PythonEngine::SetDownloadProgressCallback(nullptr);
}

TEST(SkeletalAnimationTests, AnimViewportClientLifecycleAndTransportControls) {
    auto client = std::make_shared<AnimViewportClient>();
    ASSERT_NE(client, nullptr);

    // 1. Verify default humanoid rig is initialized
    auto skeleton = client->GetSkeleton();
    ASSERT_NE(skeleton, nullptr);
    EXPECT_TRUE(skeleton->HasBone("Root"));
    EXPECT_TRUE(skeleton->HasBone("Hips"));
    EXPECT_TRUE(skeleton->HasBone("Spine"));
    EXPECT_TRUE(skeleton->HasBone("Head"));
    EXPECT_TRUE(skeleton->HasBone("LeftHand"));
    EXPECT_TRUE(skeleton->HasBone("RightHand"));
    EXPECT_TRUE(skeleton->HasBone("LeftFoot"));
    EXPECT_TRUE(skeleton->HasBone("RightFoot"));

    auto animator = client->GetAnimator();
    ASSERT_NE(animator, nullptr);
    EXPECT_NE(client->GetCurrentClip(), nullptr);

    // 2. Camera Controls & Reset
    client->ResetCamera();
    EXPECT_FLOAT_EQ(client->GetCamera().GetFocalPoint().y, 1.0f);
    EXPECT_FLOAT_EQ(client->GetCamera().GetDistance(), 3.5f);

    // 3. Transport Controls: Play, Pause, SetTime, Scrubbing
    EXPECT_TRUE(client->IsPlaying());
    client->Pause();
    EXPECT_FALSE(client->IsPlaying());
    client->Play();
    EXPECT_TRUE(client->IsPlaying());

    // Duration & Frame metrics
    float duration = client->GetDuration();
    EXPECT_GT(duration, 0.0f);
    EXPECT_FLOAT_EQ(client->GetFPS(), 30.0f);
    uint32_t totalFrames = client->GetTotalFrames();
    EXPECT_GT(totalFrames, 0u);

    // Timeline Scrubbing: SetTime(0.5s)
    client->SetTime(0.5f);
    EXPECT_NEAR(client->GetTime(), 0.5f, 0.01f);
    EXPECT_EQ(client->GetCurrentFrame(), 15u); // 0.5s * 30 fps = 15

    // Step frame forward (+1)
    client->StepFrame(1);
    EXPECT_NEAR(client->GetTime(), 0.5f + (1.0f / 30.0f), 0.01f);

    // Playback Speed & Looping
    client->SetPlaybackSpeed(2.0f);
    EXPECT_FLOAT_EQ(client->GetPlaybackSpeed(), 2.0f);
    client->SetLoop(false);
    EXPECT_FALSE(client->IsLooping());
    client->SetLoop(true);
    EXPECT_TRUE(client->IsLooping());

    // 4. View Mode & Grid / Bones Toggles
    client->SetViewMode(EAnimViewportViewMode::Wireframe);
    EXPECT_EQ(client->GetViewMode(), EAnimViewportViewMode::Wireframe);
    client->SetViewMode(EAnimViewportViewMode::Lit);
    EXPECT_EQ(client->GetViewMode(), EAnimViewportViewMode::Lit);

    EXPECT_TRUE(client->IsShowGrid());
    client->SetShowGrid(false);
    EXPECT_FALSE(client->IsShowGrid());

    EXPECT_TRUE(client->IsShowBones());
    client->SetShowBones(false);
    EXPECT_FALSE(client->IsShowBones());
    client->SetShowBones(true);

    // Bone Highlighting
    EXPECT_EQ(client->GetHighlightedBone(), "");
    client->SetHighlightedBone("Head");
    EXPECT_EQ(client->GetHighlightedBone(), "Head");

    // 5. Test Animation Clip Loading with companion BVH
    std::string testExanim = "EngineContent/Animations/Kimodo/kimodo_ninja_flip_and_roll_1794666665.exanim";
    if (std::filesystem::exists(testExanim)) {
        bool loadOk = client->LoadAnimationClip(testExanim);
        EXPECT_TRUE(loadOk);
        EXPECT_NE(client->GetCurrentClip(), nullptr);
        EXPECT_GT(client->GetDuration(), 0.0f);
    }
}

