#include "Engivix/Crowd/CrowdSimulationSystem.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/TaskScheduler.h"
#include <chrono>
#include <cmath>

namespace Engivix {

    CrowdSimulationSystem& CrowdSimulationSystem::Get() {
        static CrowdSimulationSystem s_Instance;
        return s_Instance;
    }

    CrowdSimulationSystem::CrowdSimulationSystem(float cellSize, CrowdPlaneMode planeMode)
        : m_PlaneMode(planeMode),
          m_SpatialGrid(cellSize, 65536, 65536)
    {
        m_CachedProxies.reserve(65536);
        m_ComputedVelocities.reserve(65536);
    }

    void CrowdSimulationSystem::Update(Scene* scene, float deltaTime) {
        if (!scene || !std::isfinite(deltaTime) || deltaTime <= 0.0f) return;

        auto view = scene->GetRegistry().view<TransformComponent, VelocityComponent, CrowdAgentComponent>();
        m_CachedProxies.clear();
        m_CachedProxies.reserve(view.size_hint());

        for (auto entity : view) {
            auto& trans = view.get<TransformComponent>(entity);
            auto& vel = view.get<VelocityComponent>(entity);
            auto& agent = view.get<CrowdAgentComponent>(entity);

            m_CachedProxies.push_back({
                &trans.Translation,
                &vel.LinearVelocity,
                &agent,
                &trans
            });
        }

        SimulateAgents(m_CachedProxies, deltaTime);
    }

    void CrowdSimulationSystem::SimulateAgents(std::vector<AgentSimProxy>& agents, float deltaTime) {
        const size_t totalAgents = agents.size();
        if (totalAgents == 0 || !std::isfinite(deltaTime) || deltaTime <= 0.0f) {
            m_LastSimulatedAgentCount = 0;
            m_LastSimulationDurationMs = 0.0;
            return;
        }

        auto start = std::chrono::high_resolution_clock::now();
        m_LastSimulatedAgentCount = static_cast<uint32_t>(totalAgents);

        // 1. Reset Spatial Hash Grid and pre-allocate flat buffers
        m_SpatialGrid.Clear();
        m_SpatialGrid.Reserve(static_cast<uint32_t>(totalAgents));
        m_ComputedVelocities.resize(totalAgents);

        const bool isXZ = (m_PlaneMode == CrowdPlaneMode::XZ);

        // 2. Insert all agents into SpatialHashGrid
        for (uint32_t i = 0; i < totalAgents; ++i) {
            if (!agents[i].Agent || !agents[i].Position || !agents[i].LinearVelocity) continue;
            agents[i].Agent->AgentId = i;
            glm::vec2 pos2d = isXZ ? glm::vec2(agents[i].Position->x, agents[i].Position->z)
                                   : glm::vec2(agents[i].Position->x, agents[i].Position->y);
            glm::vec2 vel2d = isXZ ? glm::vec2(agents[i].LinearVelocity->x, agents[i].LinearVelocity->z)
                                   : glm::vec2(agents[i].LinearVelocity->x, agents[i].LinearVelocity->y);

            m_SpatialGrid.Insert(i, pos2d, agents[i].Agent->Radius, vel2d);
        }

        // 3. Parallel ORCA Velocity Obstacle Solving via TaskScheduler
        auto& scheduler = TaskScheduler::Get();
        const bool runParallel = scheduler.IsRunning() && scheduler.GetActiveWorkerCount() > 0 && (totalAgents > m_ParallelBatchSize);

        auto solveBatch = [&](uint32_t startIndex, uint32_t batchCount) {
            CrowdNeighbor localNeighbors[32];

            for (uint32_t idx = 0; idx < batchCount; ++idx) {
                uint32_t i = startIndex + idx;
                CrowdAgentComponent& agent = *agents[i].Agent;

                if (!agent.Active) {
                    m_ComputedVelocities[i] = glm::vec2(0.0f);
                    continue;
                }

                glm::vec2 pos2d = isXZ ? glm::vec2(agents[i].Position->x, agents[i].Position->z)
                                       : glm::vec2(agents[i].Position->x, agents[i].Position->y);
                glm::vec2 vel2d = isXZ ? glm::vec2(agents[i].LinearVelocity->x, agents[i].LinearVelocity->z)
                                       : glm::vec2(agents[i].LinearVelocity->x, agents[i].LinearVelocity->y);

                // Compute preferred velocity towards target
                glm::vec2 pref2d(0.0f);
                if (agent.AutoCalculatePreferredVelocity) {
                    glm::vec2 target2d = isXZ ? glm::vec2(agent.TargetPosition.x, agent.TargetPosition.z)
                                              : glm::vec2(agent.TargetPosition.x, agent.TargetPosition.y);
                    glm::vec2 toTarget = target2d - pos2d;
                    float distToTarget = glm::length(toTarget);

                    if (distToTarget <= agent.StoppingDistance) {
                        pref2d = glm::vec2(0.0f);
                        agent.State = CrowdAgentState::Arrived;
                    } else {
                        pref2d = (toTarget / distToTarget) * agent.MaxSpeed;
                        agent.State = CrowdAgentState::Moving;
                    }
                } else {
                    pref2d = isXZ ? glm::vec2(agent.PreferredVelocity.x, agent.PreferredVelocity.z)
                                  : glm::vec2(agent.PreferredVelocity.x, agent.PreferredVelocity.y);
                }

                // Query neighbors from spatial grid
                uint32_t queryMax = std::min<uint32_t>(agent.MaxNeighbors, 32);
                uint32_t neighborCount = m_SpatialGrid.QueryNeighbors(
                    i, pos2d, agent.NeighborDistance, queryMax, localNeighbors
                );

                // Solve reciprocal ORCA velocity
                glm::vec2 newV2d = ORCASolver::ComputeNewVelocity(
                    pos2d, vel2d, agent.Radius, agent.MaxSpeed, pref2d,
                    agent.TimeHorizon, deltaTime, agent.AvoidanceWeight,
                    localNeighbors, neighborCount
                );

                m_ComputedVelocities[i] = newV2d;
            }
        };

        if (runParallel) {
            scheduler.ParallelFor(static_cast<uint32_t>(totalAgents), m_ParallelBatchSize, solveBatch);
        } else {
            solveBatch(0, static_cast<uint32_t>(totalAgents));
        }

        // 4. Parallel Integration
        auto integrateBatch = [&](uint32_t startIndex, uint32_t batchCount) {
            for (uint32_t idx = 0; idx < batchCount; ++idx) {
                uint32_t i = startIndex + idx;
                glm::vec2 newV2d = m_ComputedVelocities[i];

                if (isXZ) {
                    agents[i].LinearVelocity->x = newV2d.x;
                    agents[i].LinearVelocity->z = newV2d.y;
                    agents[i].Position->x += newV2d.x * deltaTime;
                    agents[i].Position->z += newV2d.y * deltaTime;

                    if (agents[i].Transform) {
                        agents[i].Transform->SetDirty();
                        if (glm::length(newV2d) > 0.05f) {
                            float yaw = std::atan2(newV2d.x, newV2d.y);
                            agents[i].Transform->Rotation.y = glm::degrees(yaw);
                        }
                    }
                } else {
                    agents[i].LinearVelocity->x = newV2d.x;
                    agents[i].LinearVelocity->y = newV2d.y;
                    agents[i].Position->x += newV2d.x * deltaTime;
                    agents[i].Position->y += newV2d.y * deltaTime;

                    if (agents[i].Transform) {
                        agents[i].Transform->SetDirty();
                        if (glm::length(newV2d) > 0.05f) {
                            float angle = std::atan2(newV2d.y, newV2d.x);
                            agents[i].Transform->Rotation.z = glm::degrees(angle);
                        }
                    }
                }
            }
        };

        if (runParallel) {
            scheduler.ParallelFor(static_cast<uint32_t>(totalAgents), m_ParallelBatchSize, integrateBatch);
        } else {
            integrateBatch(0, static_cast<uint32_t>(totalAgents));
        }

        auto end = std::chrono::high_resolution_clock::now();
        m_LastSimulationDurationMs = std::chrono::duration<double, std::milli>(end - start).count();
    }

}
