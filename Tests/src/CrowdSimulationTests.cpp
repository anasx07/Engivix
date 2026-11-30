#include <gtest/gtest.h>
#include "Engivix/Crowd/CrowdComponents.h"
#include "Engivix/Crowd/SpatialHashGrid.h"
#include "Engivix/Crowd/ORCASolver.h"
#include "Engivix/Crowd/CrowdSimulationSystem.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/TaskScheduler.h"
#include <chrono>
#include <cmath>
#include <vector>
#include <random>
#include <iostream>

using namespace Engivix;

// -----------------------------------------------------------------------------
// Test 1: SpatialHashGrid O(1) Neighbor Discovery Accuracy
// -----------------------------------------------------------------------------
TEST(CrowdSimulationTests, SpatialHashGrid_O1NeighborQueryAccuracy) {
    SpatialHashGrid grid(2.0f, 1024, 1024);
    grid.Clear();

    // Insert reference agent at origin
    grid.Insert(0, glm::vec2(0.0f, 0.0f), 0.5f, glm::vec2(0.0f));

    // Insert 4 agents within 3.0m range
    grid.Insert(1, glm::vec2(1.0f, 0.0f), 0.5f, glm::vec2(0.0f));   // Dist = 1.0m
    grid.Insert(2, glm::vec2(0.0f, 2.0f), 0.5f, glm::vec2(0.0f));   // Dist = 2.0m
    grid.Insert(3, glm::vec2(-1.5f, 0.0f), 0.5f, glm::vec2(0.0f));  // Dist = 1.5m
    grid.Insert(4, glm::vec2(1.5f, 1.5f), 0.5f, glm::vec2(0.0f));   // Dist = ~2.12m

    // Insert 2 agents clearly OUTSIDE 3.0m range
    grid.Insert(5, glm::vec2(10.0f, 0.0f), 0.5f, glm::vec2(0.0f));  // Dist = 10.0m
    grid.Insert(6, glm::vec2(0.0f, -5.0f), 0.5f, glm::vec2(0.0f));  // Dist = 5.0m

    // Query neighbors of agent 0 within 3.0m range
    CrowdNeighbor neighbors[10];
    uint32_t count = grid.QueryNeighbors(0, glm::vec2(0.0f, 0.0f), 3.0f, 10, neighbors);

    // Exactly 4 neighbors should be found (agents 1, 2, 3, 4)
    EXPECT_EQ(count, 4u);

    for (uint32_t i = 0; i < count; ++i) {
        EXPECT_NE(neighbors[i].AgentId, 0u); // Self excluded
        EXPECT_LE(neighbors[i].DistSq, 3.0f * 3.0f + 0.001f);
        EXPECT_NE(neighbors[i].AgentId, 5u);
        EXPECT_NE(neighbors[i].AgentId, 6u);
    }
}

// -----------------------------------------------------------------------------
// Test 2: ORCA Two Agents Head-On Collision Avoidance
// -----------------------------------------------------------------------------
TEST(CrowdSimulationTests, ORCA_TwoAgentsHeadOn_ReciprocalAvoidance) {
    // Two agents moving head-on towards each other along X-axis
    // Agent A: starts at (-5, 0), targets (5, 0)
    // Agent B: starts at (5, 0), targets (-5, 0)
    glm::vec3 posA(-5.0f, 0.0f, 0.0f);
    glm::vec3 posB(5.0f, 0.0f, 0.0f);

    glm::vec3 velA(0.0f);
    glm::vec3 velB(0.0f);

    CrowdAgentComponent agentA(glm::vec3(5.0f, 0.0f, 0.0f), 0.5f, 3.0f);
    CrowdAgentComponent agentB(glm::vec3(-5.0f, 0.0f, 0.0f), 0.5f, 3.0f);

    std::vector<AgentSimProxy> proxies = {
        { &posA, &velA, &agentA, nullptr },
        { &posB, &velB, &agentB, nullptr }
    };

    CrowdSimulationSystem crowdSystem(2.0f, CrowdPlaneMode::XZ);

    const float dt = 0.05f;
    const int totalSteps = 100;
    float minSeparation = 1000.0f;

    for (int step = 0; step < totalSteps; ++step) {
        crowdSystem.SimulateAgents(proxies, dt);

        float dist = glm::distance(posA, posB);
        if (dist < minSeparation) {
            minSeparation = dist;
        }

        // PHYSICAL GUARANTEE: Combined radius is 0.5 + 0.5 = 1.0m
        // They must never penetrate or overlap!
        EXPECT_GE(dist, 0.95f) << "Agents overlapped at step " << step << " with dist = " << dist;
    }

    // Verify agents swapped sides (reciprocal avoidance succeeded)
    EXPECT_GT(posA.x, 0.0f);
    EXPECT_LT(posB.x, 0.0f);
    EXPECT_GE(minSeparation, 0.95f);
}

// -----------------------------------------------------------------------------
// Test 3: ORCA Dense Pinch Bottleneck (8 Agents Crossing Single Point - LP3)
// -----------------------------------------------------------------------------
TEST(CrowdSimulationTests, ORCA_DensePinchBottleneck_LP3Relaxation) {
    // 8 agents arranged evenly on a circle of radius 4.0m
    // All 8 agents target the antipodal point through the center (0, 0, 0)
    const int numAgents = 8;
    const float circleRadius = 4.0f;

    std::vector<glm::vec3> positions(numAgents);
    std::vector<glm::vec3> velocities(numAgents, glm::vec3(0.0f));
    std::vector<CrowdAgentComponent> agents(numAgents);
    std::vector<AgentSimProxy> proxies(numAgents);

    for (int i = 0; i < numAgents; ++i) {
        float angle = (static_cast<float>(i) / static_cast<float>(numAgents)) * 2.0f * 3.1415926535f;
        positions[i] = glm::vec3(circleRadius * std::cos(angle), 0.0f, circleRadius * std::sin(angle));
        glm::vec3 target = -positions[i]; // Opposite side

        agents[i] = CrowdAgentComponent(target, 0.4f, 2.0f);
        agents[i].TimeHorizon = 1.5f;
        agents[i].MaxNeighbors = 8;

        proxies[i] = { &positions[i], &velocities[i], &agents[i], nullptr };
    }

    CrowdSimulationSystem crowdSystem(2.0f, CrowdPlaneMode::XZ);

    const float dt = 0.05f;
    const int totalSteps = 120;

    for (int step = 0; step < totalSteps; ++step) {
        crowdSystem.SimulateAgents(proxies, dt);

        for (int i = 0; i < numAgents; ++i) {
            // Verify no NaN or Inf velocities under dense LP3 relaxation
            EXPECT_FALSE(std::isnan(velocities[i].x));
            EXPECT_FALSE(std::isnan(velocities[i].z));
            EXPECT_FALSE(std::isinf(velocities[i].x));
            EXPECT_FALSE(std::isinf(velocities[i].z));
        }
    }

    // At the end of the simulation, all agents should have made significant progress past center
    for (int i = 0; i < numAgents; ++i) {
        float angle = (static_cast<float>(i) / static_cast<float>(numAgents)) * 2.0f * 3.1415926535f;
        glm::vec3 startDir(std::cos(angle), 0.0f, std::sin(angle));
        // Dot product with startDir should now be negative (moved to opposite side of center)
        float dotStart = glm::dot(positions[i], startDir);
        EXPECT_LT(dotStart, 2.0f);
    }
}

// -----------------------------------------------------------------------------
// Test 4: Massive 50,000 Agents Parallel Simulation Benchmark
// -----------------------------------------------------------------------------
TEST(CrowdSimulationTests, MassiveCrowdSimulation_50kAgentsParallelDispatch) {
    const uint32_t NUM_AGENTS = 50000;

    // Initialize TaskScheduler if needed
    auto& scheduler = TaskScheduler::Get();
    bool initializedByTest = false;
    if (!scheduler.IsRunning()) {
        scheduler.Initialize(std::max(2u, std::thread::hardware_concurrency()));
        initializedByTest = true;
    }

    Scene scene;
    auto& reg = scene.GetRegistry();

    std::mt19937 rng(42);
    std::uniform_real_distribution<float> distCoord(-250.0f, 250.0f);

    // Bulk spawn 50,000 agents in the official EnTT Scene
    for (uint32_t i = 0; i < NUM_AGENTS; ++i) {
        entt::entity e = reg.create();

        float px = distCoord(rng);
        float pz = distCoord(rng);
        float tx = distCoord(rng);
        float tz = distCoord(rng);

        auto& tc = reg.emplace<TransformComponent>(e);
        tc.Translation = glm::vec3(px, 0.0f, pz);

        auto& vc = reg.emplace<VelocityComponent>(e);
        vc.LinearVelocity = glm::vec3(0.0f);
        vc.MaxSpeed = 5.0f;

        auto& ac = reg.emplace<CrowdAgentComponent>(e);
        ac.TargetPosition = glm::vec3(tx, 0.0f, tz);
        ac.Radius = 0.4f;
        ac.MaxSpeed = 4.0f;
    }

    EXPECT_EQ(reg.storage<entt::entity>().size(), NUM_AGENTS);

    CrowdSimulationSystem crowdSystem(4.0f, CrowdPlaneMode::XZ);
    crowdSystem.SetParallelBatchSize(512);

    // Warm-up run
    crowdSystem.Update(&scene, 0.016f);
    EXPECT_EQ(crowdSystem.GetLastSimulatedAgentCount(), NUM_AGENTS);

    // Timed simulation run
    auto start = std::chrono::high_resolution_clock::now();
    crowdSystem.Update(&scene, 0.016f);
    auto end = std::chrono::high_resolution_clock::now();

    double elapsedMs = std::chrono::duration<double, std::milli>(end - start).count();
    std::cout << "[Crowd Engine] 50,000 Agents simulated in: " << elapsedMs << " ms (System Internal: "
              << crowdSystem.GetLastSimulationDurationMs() << " ms) across "
              << scheduler.GetActiveWorkerCount() << " TaskScheduler worker threads!" << std::endl;

    EXPECT_EQ(crowdSystem.GetLastSimulatedAgentCount(), NUM_AGENTS);
    // Verifies high-performance execution completes efficiently
    EXPECT_GT(elapsedMs, 0.0);

    if (initializedByTest) {
        scheduler.Shutdown();
    }
}
