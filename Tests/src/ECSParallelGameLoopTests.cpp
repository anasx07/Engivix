#include <gtest/gtest.h>
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Animation/FootIKSystem.h"
#include "Engivix/Crowd/CrowdSimulationSystem.h"
#include <atomic>
#include <memory>
#include <vector>

namespace Engivix {

    namespace {
        struct TaskSchedulerTestGuard {
            bool DidInit = false;
            TaskSchedulerTestGuard() {
                if (!TaskScheduler::Get().IsRunning()) {
                    TaskScheduler::Get().Initialize(4);
                    DidInit = true;
                }
            }
            ~TaskSchedulerTestGuard() {
                if (DidInit) {
                    TaskScheduler::Get().Shutdown();
                }
            }
        };

        Ref<Skeleton> CreateBipedTestSkeleton() {
            auto skel = CreateRef<Skeleton>();
            auto addBone = [&](const std::string& name, int id, const std::string& parent) {
                BoneInfo info;
                info.ID = id;
                info.OffsetMatrix = glm::mat4(1.0f);
                skel->BoneInfoMap[name] = info;
                skel->BoneCounter = std::max(skel->BoneCounter, id + 1);
                SkeletonNode node;
                node.Name = name;
                node.Transformation = glm::mat4(1.0f);
                if (parent.empty()) {
                    skel->RootNode = node;
                } else {
                    std::function<bool(SkeletonNode&)> insertChild = [&](SkeletonNode& cur) -> bool {
                        if (cur.Name == parent) {
                            cur.Children.push_back(node);
                            return true;
                        }
                        for (auto& c : cur.Children) {
                            if (insertChild(c)) return true;
                        }
                        return false;
                    };
                    insertChild(skel->RootNode);
                }
            };

            addBone("Pelvis", 0, "");
            addBone("Thigh_L", 1, "Pelvis");
            addBone("Calf_L", 2, "Thigh_L");
            addBone("Foot_L", 3, "Calf_L");
            addBone("Thigh_R", 4, "Pelvis");
            addBone("Calf_R", 5, "Thigh_R");
            addBone("Foot_R", 6, "Calf_R");
            return skel;
        }

        Ref<AnimationClip> CreateNotifyClip(const std::string& notifyName, float triggerSec) {
            auto clip = CreateRef<AnimationClip>();
            clip->Name = "ParallelTestClip";
            clip->TicksPerSecond = 1.0f;
            clip->Duration = 1.0f;

            BoneChannel pelvisChan;
            pelvisChan.Name = "Pelvis";
            pelvisChan.Positions = { { {0.0f, 0.9f, 0.0f}, 0.0f }, { {0.0f, 0.95f, 0.0f}, 1.0f } };
            pelvisChan.Rotations = { { glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f }, { glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 1.0f } };
            pelvisChan.Scales = { { glm::vec3(1.0f), 0.0f }, { glm::vec3(1.0f), 1.0f } };
            clip->Channels["Pelvis"] = pelvisChan;

            AnimNotifyEvent ev;
            ev.Name = notifyName;
            ev.TimeStamp = triggerSec;
            ev.Payload = "parallel_ok";
            clip->Notifies.push_back(ev);
            return clip;
        }
    }

    TEST(ECSParallelGameLoopTests, Scene_CrowdSimulationSystem_RunsViaRuntimeTaskGraph) {
        TaskSchedulerTestGuard taskGuard;
        auto scene = std::make_shared<Scene>();

        // Spawn 20 crowd agents arranged on a circle heading toward opposite sides (head-on ORCA test)
        std::vector<Entity> agents;
        const int agentCount = 20;
        for (int i = 0; i < agentCount; ++i) {
            float angle = (static_cast<float>(i) / agentCount) * glm::two_pi<float>();
            glm::vec3 startPos(std::cos(angle) * 6.0f, 0.0f, std::sin(angle) * 6.0f);
            glm::vec3 targetPos(-startPos.x, 0.0f, -startPos.z);

            Entity e = scene->CreateEntity("CrowdAgent_" + std::to_string(i));
            e.GetComponent<TransformComponent>().Translation = startPos;

            auto& vel = e.AddComponent<VelocityComponent>();
            vel.LinearVelocity = glm::vec3(0.0f);

            auto& crowd = e.AddComponent<CrowdAgentComponent>();
            crowd.Active = true;
            crowd.Radius = 0.5f;
            crowd.MaxSpeed = 4.0f;
            crowd.AutoCalculatePreferredVelocity = true;
            crowd.TargetPosition = targetPos;
            agents.push_back(e);
        }

        scene->OnRuntimeStart();

        // Confirm Engine::CrowdSimulationSystem was wired into the Scene system scheduler
        EXPECT_GE(scene->GetSystemCount(), 2u);

        for (int frame = 0; frame < 15; ++frame) {
            scene->UpdateRuntime(1.0f / 60.0f);
        }

        EXPECT_EQ(CrowdSimulationSystem::Get().GetLastSimulatedAgentCount(), static_cast<uint32_t>(agentCount));
        for (size_t i = 0; i < agents.size(); ++i) {
            const auto& tc = agents[i].GetComponent<TransformComponent>();
            float distFromOrigin = glm::length(glm::vec2(tc.Translation.x, tc.Translation.z));
            // Agents started at radius 6.0 and should have moved inward without tunneling/NaN
            EXPECT_FALSE(std::isnan(distFromOrigin));
            EXPECT_LT(distFromOrigin, 5.95f);
        }

        scene->OnRuntimeStop();
    }

    TEST(ECSParallelGameLoopTests, Scene_ParallelAnimatorsAndNotifies_DispatchDeterministically) {
        TaskSchedulerTestGuard taskGuard;
        auto scene = std::make_shared<Scene>();

        auto skeleton = CreateBipedTestSkeleton();
        auto clip = CreateNotifyClip("Footstep_Left", 0.02f);

        struct CounterScript : public ScriptableEntity {
            std::atomic<int>* NotifyCount = nullptr;
            void OnAnimNotify(const AnimNotifyEvent& notify) override {
                if (NotifyCount && notify.Name == "Footstep_Left" && notify.Payload == "parallel_ok") {
                    NotifyCount->fetch_add(1, std::memory_order_relaxed);
                }
            }
        };

        std::atomic<int> totalNotifies{ 0 };
        std::vector<Entity> actors;
        const int actorCount = 8;

        for (int i = 0; i < actorCount; ++i) {
            Entity e = scene->CreateEntity("AnimActor_" + std::to_string(i));
            e.GetComponent<TransformComponent>().Translation = { static_cast<float>(i) * 2.0f, 0.0f, 0.0f };

            auto& anim = e.AddComponent<AnimatorComponent>();
            anim.IsPlaying = true;
            anim.SocketBoneName = "Pelvis";
            anim.RuntimeAnimator = CreateRef<Animator>(skeleton);
            anim.RuntimeAnimator->PlayAnimation(clip, true);

            auto& nsc = e.AddComponent<NativeScriptComponent>();
            nsc.Bind<CounterScript>();

            actors.push_back(e);
        }

        scene->OnRuntimeStart();
        for (auto& e : actors) {
            auto* script = static_cast<CounterScript*>(e.GetComponent<NativeScriptComponent>().Instance);
            ASSERT_NE(script, nullptr);
            script->NotifyCount = &totalNotifies;
        }

        // Advance past triggerSec = 0.02s
        scene->UpdateRuntime(0.05f);

        EXPECT_EQ(totalNotifies.load(), actorCount);
        for (auto& e : actors) {
            const auto& anim = e.GetComponent<AnimatorComponent>();
            EXPECT_TRUE(anim.HasCachedSocketTransform);
            glm::mat4 pelvisMat(1.0f);
            EXPECT_TRUE(anim.TryGetSocketTransform("Pelvis", pelvisMat));
            EXPECT_NEAR(anim.CachedSocketTransform[3][1], 0.9f, 0.1f);
            EXPECT_NEAR(pelvisMat[3][1], 0.9f, 0.1f);
        }

        scene->OnRuntimeStop();
    }

    TEST(ECSParallelGameLoopTests, FootIKSystem_ParallelBatchSolvesAllCharacters) {
        TaskSchedulerTestGuard taskGuard;
        auto scene = std::make_shared<Scene>();

        Entity ground = scene->CreateEntity("IKGround");
        ground.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        auto& gbc = ground.AddComponent<BoxColliderComponent>();
        gbc.Size = { 50.0f, 0.5f, 50.0f };
        auto& grb = ground.AddComponent<RigidbodyComponent>();
        grb.Type = RigidbodyComponent::BodyType::Static;

        auto skeleton = CreateBipedTestSkeleton();
        std::vector<Entity> actors;
        const int count = 6;
        for (int i = 0; i < count; ++i) {
            Entity e = scene->CreateEntity("IKActor_" + std::to_string(i));
            e.GetComponent<TransformComponent>().Translation = { static_cast<float>(i) * 2.0f, 1.0f, 0.0f };

            auto& anim = e.AddComponent<AnimatorComponent>();
            anim.IsPlaying = true;
            anim.SocketBoneName = "Foot_L";
            anim.RuntimeAnimator = CreateRef<Animator>(skeleton);

            auto& ik = e.AddComponent<FootIKComponent>();
            ik.Enabled = true;
            ik.Weight = 1.0f;
            ik.DisableInAir = false;
            actors.push_back(e);
        }

        scene->OnRuntimeStart();
        scene->UpdateRuntime(0.016f);

        for (auto& e : actors) {
            const auto& ik = e.GetComponent<FootIKComponent>();
            EXPECT_TRUE(ik.BonesResolved);
            EXPECT_EQ(ik.LeftFootBone, "Foot_L");
            EXPECT_EQ(ik.RightFootBone, "Foot_R");
        }

        scene->OnRuntimeStop();
    }

    TEST(ECSParallelGameLoopTests, PrecomputeRenderTransforms_DirtyTreeAndInterpolatedMemoization) {
        auto scene = std::make_shared<Scene>();
        Entity parent = scene->CreateEntity("ParentNode");
        Entity child = scene->CreateEntity("ChildNode");
        child.SetParent(parent);

        parent.GetComponent<TransformComponent>().Translation = { 10.0f, 0.0f, 0.0f };
        child.GetComponent<TransformComponent>().Translation = { 2.0f, 0.0f, 0.0f };
        child.GetComponent<TransformComponent>().PrevTranslation = { 2.0f, 0.0f, 0.0f };

        scene->PrecomputeRenderTransforms(1.0f);

        const auto& parentTc = parent.GetComponent<TransformComponent>();
        const auto& childTc = child.GetComponent<TransformComponent>();
        EXPECT_FALSE(parentTc.FirstFrame);
        EXPECT_FALSE(childTc.FirstFrame);
        EXPECT_NEAR(childTc.CachedRenderTransform[3][0], 12.0f, 1e-3f);
        EXPECT_NEAR(childTc.PrevTransform[3][0], 12.0f, 1e-3f);

        // Simulate sub-tick motion on parent only while child stays locally static
        auto& mutParentTc = parent.GetComponent<TransformComponent>();
        mutParentTc.PrevTranslation = { 10.0f, 0.0f, 0.0f };
        mutParentTc.Translation = { 20.0f, 0.0f, 0.0f };

        scene->PrecomputeRenderTransforms(0.5f);
        EXPECT_NEAR(mutParentTc.CachedRenderTransform[3][0], 15.0f, 1e-3f);
        EXPECT_NEAR(childTc.CachedRenderTransform[3][0], 17.0f, 1e-3f);
        EXPECT_TRUE(childTc.CachedRenderInterpolated);
    }

    TEST(ECSParallelGameLoopTests, CameraSpringArm_CachesTargetEntityAcrossFrames) {
        auto scene = std::make_shared<Scene>();
        Entity player = scene->CreateEntity("SpringPlayer");
        player.GetComponent<TransformComponent>().Translation = { 0.0f, 2.0f, 0.0f };
        auto& arm = player.AddComponent<CameraSpringArmComponent>();
        arm.TargetArmLength = 4.0f;
        arm.DoCollisionTest = false;

        Entity camEnt = scene->CreateEntity("SpringPlayer_Camera");
        auto& cam = camEnt.AddComponent<CameraComponent>();
        cam.Primary = false;

        Entity otherCamEnt = scene->CreateEntity("SecondaryCamera");
        auto& otherCam = otherCamEnt.AddComponent<CameraComponent>();
        otherCam.Primary = true;

        scene->OnRuntimeStart();
        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(player.GetComponent<CameraSpringArmComponent>().CachedCameraEntity, camEnt.GetHandle());
        EXPECT_TRUE(camEnt.GetComponent<CameraComponent>().Primary);
        EXPECT_FALSE(otherCamEnt.GetComponent<CameraComponent>().Primary);

        // Rename both tags so tag search would fail if not cached!
        player.GetComponent<TagComponent>().Tag = "RenamedPlayer";
        camEnt.GetComponent<TagComponent>().Tag = "RenamedCamera";
        player.GetComponent<TransformComponent>().Translation = { 5.0f, 2.0f, 0.0f };

        const float prevCamX = camEnt.GetComponent<TransformComponent>().Translation.x;
        scene->UpdateRuntime(0.016f);

        EXPECT_EQ(player.GetComponent<CameraSpringArmComponent>().CachedCameraEntity, camEnt.GetHandle());
        EXPECT_NE(camEnt.GetComponent<TransformComponent>().Translation.x, prevCamX);

        scene->OnRuntimeStop();
    }

    TEST(ECSParallelGameLoopTests, TaskScheduler_RepeatedHighWorkerInitializeShutdownDoesNotRace) {
        for (int round = 0; round < 10; ++round) {
            auto& ts = TaskScheduler::Get();
            if (ts.IsRunning()) ts.Shutdown();
            ts.Initialize(12);

            std::atomic<int> completed{ 0 };
            ts.ParallelFor(100, 10, [&](uint32_t, uint32_t batchCount) {
                completed.fetch_add(static_cast<int>(batchCount), std::memory_order_relaxed);
            });

            EXPECT_EQ(completed.load(), 100);
            ts.Shutdown();
        }
    }

    TEST(ECSParallelGameLoopTests, AddTypedSystem_ParallelizesDisjointAndSerializesConflicts) {
        struct CompA { int v = 0; };
        struct CompB { int v = 0; };

        auto& ts = TaskScheduler::Get();
        if (ts.IsRunning()) ts.Shutdown();
        ts.Initialize(4);

        auto scene = std::make_shared<Scene>();
        std::atomic<int> order{ 0 };
        std::atomic<int> sys1Step{ 0 };
        std::atomic<int> sys2Step{ 0 };
        std::atomic<int> sys3Step{ 0 };

        // Disjoint writers (CompA vs CompB) -> can run concurrently in the same DAG wave
        scene->AddTypedSystem<Read<>, Write<CompA>>([&](entt::registry&) {
            sys1Step.store(order.fetch_add(1) + 1);
        }).Named("Test::WriteA");

        // Depends on CompA (RAW hazard!) -> must run strictly AFTER WriteA
        scene->AddTypedSystem<Read<CompA>, Write<>>([&](entt::registry&) {
            sys2Step.store(order.fetch_add(1) + 1);
        }).Named("Test::ReadA");

        // Disjoint writer on CompB -> zero conflict with either WriteA or ReadA
        scene->AddTypedSystem<Read<>, Write<CompB>>([&](entt::registry&) {
            sys3Step.store(order.fetch_add(1) + 1);
        }).Named("Test::WriteB");

        scene->OnRuntimeStart();
        scene->UpdateRuntime(0.016f);

        EXPECT_GT(sys1Step.load(), 0);
        EXPECT_GT(sys2Step.load(), 0);
        EXPECT_GT(sys3Step.load(), 0);
        EXPECT_LT(sys1Step.load(), sys2Step.load()); // WriteA must strictly precede ReadA

        scene->OnRuntimeStop();
        ts.Shutdown();
    }

}
