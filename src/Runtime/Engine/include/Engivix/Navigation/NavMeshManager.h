#pragma once

#include "Engivix/Core.h"
#include "Engivix/Navigation/NavMesh.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Core/MulticastDelegate.h"
#include <memory>
#include <mutex>
#include <atomic>
#include <thread>
#include <condition_variable>

namespace Engivix {

    class ENGIVIX_API NavMeshManager {
    public:
        static NavMeshManager& Get();

        void Initialize();
        void Shutdown();

        // Scene Change Notification: triggers auto-bake with debouncing
        void NotifySceneChanged(std::shared_ptr<Scene> scene = nullptr);

        // Synchronous Bake (Immediate, useful in tests and offline building)
        bool BakeSync(std::shared_ptr<Scene> scene);

        // Asynchronous Background Bake (Auto-Navmesh background generator)
        void BakeAsync(std::shared_ptr<Scene> scene);

        // Ticks debounce timer on main thread
        void Update(std::shared_ptr<Scene> scene, float deltaTime);

        // State & Settings
        bool IsBaking() const { return m_IsBaking.load(); }
        bool IsAutoGenerateEnabled() const { return m_AutoGenerate.load(); }
        void SetAutoGenerate(bool enable) { m_AutoGenerate.store(enable); }

        bool IsVisualizationEnabled() const { return m_VisualizeNavMesh; }
        void SetVisualizationEnabled(bool enable) { m_VisualizeNavMesh = enable; }
        void ToggleVisualization() { m_VisualizeNavMesh = !m_VisualizeNavMesh; }

        std::shared_ptr<NavMesh> GetNavMesh() const;
        const NavMeshBuildSettings& GetSettings() const { return m_Settings; }
        void SetSettings(const NavMeshBuildSettings& settings) { m_Settings = settings; }

        // High-level Gameplay / AI Pathfinding queries
        std::vector<glm::vec3> FindPath(const glm::vec3& start, const glm::vec3& goal) const;
        bool IsPointWalkable(const glm::vec3& point) const;
        glm::vec3 GetClosestWalkablePoint(const glm::vec3& point) const;

        // Viewport Debug Visualization: Renders green walkable tiles & wireframe
        void DrawDebugVisualization() const;

        // Delegate fired when navmesh background generation finishes
        TMulticastDelegate<std::shared_ptr<NavMesh>> OnNavMeshUpdated;

    private:
        NavMeshManager();
        ~NavMeshManager();
        NavMeshManager(const NavMeshManager&) = delete;
        NavMeshManager& operator=(const NavMeshManager&) = delete;

        void BackgroundWorkerLoop();

    private:
        std::shared_ptr<NavMesh> m_ActiveNavMesh;
        mutable std::mutex m_NavMeshMutex;

        NavMeshBuildSettings m_Settings;
        std::atomic<bool> m_AutoGenerate{ true };
        bool m_VisualizeNavMesh = false;

        // Auto background worker thread state
        std::atomic<bool> m_IsBaking{ false };
        std::atomic<bool> m_WorkerRunning{ false };
        std::atomic<bool> m_PendingBake{ false };
        std::thread m_WorkerThread;
        std::mutex m_WorkerMutex;
        std::condition_variable m_WorkerCV;

        std::weak_ptr<Scene> m_CurrentScene;
        float m_DebounceTimer = 0.0f;
        bool m_IsDirty = false;
    };

}
