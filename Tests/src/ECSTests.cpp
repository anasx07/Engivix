#include <gtest/gtest.h>
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Crowd/CrowdComponents.h"
#include <chrono>
#include <glm/glm.hpp>

using namespace Engivix;

namespace {
    struct EcsPosition {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    struct EcsVelocity {
        float dx = 0.0f;
        float dy = 0.0f;
        float dz = 0.0f;
    };

    struct EcsDeadTag {};
}

// -----------------------------------------------------------------------------
// Test 1: Entity Lifecycle & EnTT Version Validation
// -----------------------------------------------------------------------------
TEST(ECSTests, EntityLifecycleAndGenerationValidation) {
    Scene scene;
    auto& reg = scene.GetRegistry();

    Entity e1 = scene.CreateEntity("E1");
    Entity e2 = scene.CreateEntity("E2");
    entt::entity h1 = e1.GetHandle();
    entt::entity h2 = e2.GetHandle();

    EXPECT_TRUE(reg.valid(h1));
    EXPECT_TRUE(reg.valid(h2));
    EXPECT_NE(h1, h2);

    scene.DestroyEntity(e1);
    EXPECT_FALSE(reg.valid(h1));
    EXPECT_TRUE(reg.valid(h2));

    Entity e3 = scene.CreateEntity("E3");
    entt::entity h3 = e3.GetHandle();
    EXPECT_TRUE(reg.valid(h3));
    EXPECT_EQ(entt::to_entity(h3), entt::to_entity(h1));
    EXPECT_NE(entt::to_version(h3), entt::to_version(h1));
    EXPECT_FALSE(reg.valid(h1));
}

// -----------------------------------------------------------------------------
// Test 2: Component Addition, Preservation & Removal in Official EnTT Scene
// -----------------------------------------------------------------------------
TEST(ECSTests, ComponentPreservationAndRemoval) {
    Scene scene;
    auto& reg = scene.GetRegistry();

    entt::entity e = reg.create();
    reg.emplace<EcsPosition>(e, 10.0f, 20.0f, 30.0f);
    EXPECT_TRUE(reg.all_of<EcsPosition>(e));
    EXPECT_FALSE(reg.all_of<EcsVelocity>(e));

    reg.emplace<EcsVelocity>(e, 1.0f, 2.0f, 3.0f);
    EXPECT_TRUE((reg.all_of<EcsPosition, EcsVelocity>(e)));
    EXPECT_FLOAT_EQ(reg.get<EcsPosition>(e).x, 10.0f);
    EXPECT_FLOAT_EQ(reg.get<EcsVelocity>(e).dx, 1.0f);

    reg.remove<EcsPosition>(e);
    EXPECT_FALSE(reg.all_of<EcsPosition>(e));
    EXPECT_TRUE(reg.all_of<EcsVelocity>(e));
    EXPECT_FLOAT_EQ(reg.get<EcsVelocity>(e).dx, 1.0f);
}

// -----------------------------------------------------------------------------
// Test 3: EnTT Exclusion Filtering
// -----------------------------------------------------------------------------
TEST(ECSTests, EnTTQueryExclusionFiltering) {
    Scene scene;
    auto& reg = scene.GetRegistry();

    for (int i = 0; i < 40; ++i) {
        entt::entity e = reg.create();
        reg.emplace<EcsPosition>(e, static_cast<float>(i), 0.0f, 0.0f);
    }
    for (int i = 0; i < 20; ++i) {
        entt::entity e = reg.create();
        reg.emplace<EcsPosition>(e, static_cast<float>(i), 0.0f, 0.0f);
        reg.emplace<EcsDeadTag>(e);
    }

    auto aliveView = reg.view<EcsPosition>(entt::exclude<EcsDeadTag>);
    size_t count = 0;
    for (auto ent : aliveView) {
        (void)ent;
        ++count;
    }
    EXPECT_EQ(count, 40u);
}

// -----------------------------------------------------------------------------
// Test 4: High-Scale Functional System Update on Official EnTT Scene
// -----------------------------------------------------------------------------
TEST(ECSTests, FunctionalSystemMassEntityIteration) {
    Scene scene;
    auto& reg = scene.GetRegistry();

    const uint32_t NUM_ENTITIES = 10000;
    std::vector<entt::entity> entities;
    entities.reserve(NUM_ENTITIES);

    for (uint32_t i = 0; i < NUM_ENTITIES; ++i) {
        entt::entity e = reg.create();
        reg.emplace<EcsPosition>(e, 0.0f, 0.0f, 0.0f);
        reg.emplace<EcsVelocity>(e, 10.0f, 20.0f, 30.0f);
        entities.push_back(e);
    }

    scene.AddSystem([](Query<EcsPosition, const EcsVelocity> q) {
        for (auto [ent, pos, vel] : q.each()) {
            pos.x += vel.dx * 0.016f;
            pos.y += vel.dy * 0.016f;
            pos.z += vel.dz * 0.016f;
        }
    }).Named("IntegrateMovement");

    scene.UpdateRuntime(0.016f);

    EXPECT_FLOAT_EQ(reg.get<EcsPosition>(entities.front()).x, 0.16f);
    EXPECT_FLOAT_EQ(reg.get<EcsPosition>(entities.back()).z, 0.48f);
}
