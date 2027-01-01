#include "Engivix/Navigation/NavMeshManager.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Core/Log.h"

namespace Engivix {

    NavMeshManager& NavMeshManager::Get() {
        static NavMeshManager instance;
        return instance;
    }

    NavMeshManager::NavMeshManager() {
        m_ActiveNavMesh = std::make_shared<NavMesh>(m_Settings);
        Initialize();
    }

    NavMeshManager::~NavMeshManager() {
        Shutdown();
    }

    void NavMeshManager::Initialize() {
        if (!m_WorkerRunning.load()) {
            m_WorkerRunning.store(true);
            m_WorkerThread = std::thread(&NavMeshManager::BackgroundWorkerLoop, this);
        }
    }

    void NavMeshManager::Shutdown() {
        if (m_WorkerRunning.load()) {
            m_WorkerRunning.store(false);
            {
                std::lock_guard<std::mutex> lock(m_WorkerMutex);
                m_WorkerCV.notify_all();
            }
            if (m_WorkerThread.joinable()) {
                m_WorkerThread.join();
            }
        }
    }

    void NavMeshManager::NotifySceneChanged(std::shared_ptr<Scene> scene) {
        if (!m_AutoGenerate.load()) return;

        if (scene) {
            std::lock_guard<std::mutex> lock(m_WorkerMutex);
            m_CurrentScene = scene;
        }

        m_IsDirty = true;
        m_DebounceTimer = 0.12f; // 120ms debounce
    }

    void NavMeshManager::Update(std::shared_ptr<Scene> scene, float deltaTime) {
        if (scene) {
            std::lock_guard<std::mutex> lock(m_WorkerMutex);
            m_CurrentScene = scene;
        }

        if (m_IsDirty && m_AutoGenerate.load()) {
            m_DebounceTimer -= deltaTime;
            if (m_DebounceTimer <= 0.0f) {
                m_IsDirty = false;
                std::shared_ptr<Scene> sc;
                {
                    std::lock_guard<std::mutex> lock(m_WorkerMutex);
                    sc = m_CurrentScene.lock();
                }
                if (sc) {
                    BakeAsync(sc);
                }
            }
        }
    }

    bool NavMeshManager::BakeSync(std::shared_ptr<Scene> scene) {
        if (!scene) return false;

        auto newNavMesh = std::make_shared<NavMesh>(m_Settings);
        newNavMesh->Build(scene.get());

        {
            std::lock_guard<std::mutex> lock(m_NavMeshMutex);
            m_ActiveNavMesh = newNavMesh;
        }

        OnNavMeshUpdated.Broadcast(newNavMesh);
        return true;
    }

    void NavMeshManager::BakeAsync(std::shared_ptr<Scene> scene) {
        if (!scene) return;

        {
            std::lock_guard<std::mutex> lock(m_WorkerMutex);
            m_CurrentScene = scene;
            m_PendingBake.store(true);
            m_WorkerCV.notify_one();
        }
    }

    void NavMeshManager::BackgroundWorkerLoop() {
        while (m_WorkerRunning.load()) {
            std::unique_lock<std::mutex> lock(m_WorkerMutex);
            m_WorkerCV.wait(lock, [this] {
                return !m_WorkerRunning.load() || m_PendingBake.load();
            });

            if (!m_WorkerRunning.load()) break;

            m_PendingBake.store(false);
            auto scene = m_CurrentScene.lock();
            lock.unlock();

            if (scene) {
                m_IsBaking.store(true);

                auto newNavMesh = std::make_shared<NavMesh>(m_Settings);
                newNavMesh->Build(scene.get());

                {
                    std::lock_guard<std::mutex> nmLock(m_NavMeshMutex);
                    m_ActiveNavMesh = newNavMesh;
                }

                m_IsBaking.store(false);
                OnNavMeshUpdated.Broadcast(newNavMesh);
            }
        }
    }

    std::shared_ptr<NavMesh> NavMeshManager::GetNavMesh() const {
        std::lock_guard<std::mutex> lock(m_NavMeshMutex);
        return m_ActiveNavMesh;
    }

    std::vector<glm::vec3> NavMeshManager::FindPath(const glm::vec3& start, const glm::vec3& goal) const {
        std::shared_ptr<NavMesh> navMesh;
        {
            std::lock_guard<std::mutex> lock(m_NavMeshMutex);
            navMesh = m_ActiveNavMesh;
        }

        if (navMesh) {
            return navMesh->FindPath(start, goal);
        }
        return {};
    }

    bool NavMeshManager::IsPointWalkable(const glm::vec3& point) const {
        std::shared_ptr<NavMesh> navMesh;
        {
            std::lock_guard<std::mutex> lock(m_NavMeshMutex);
            navMesh = m_ActiveNavMesh;
        }

        if (navMesh) {
            return navMesh->IsPointWalkable(point);
        }
        return false;
    }

    glm::vec3 NavMeshManager::GetClosestWalkablePoint(const glm::vec3& point) const {
        std::shared_ptr<NavMesh> navMesh;
        {
            std::lock_guard<std::mutex> lock(m_NavMeshMutex);
            navMesh = m_ActiveNavMesh;
        }

        if (navMesh) {
            return navMesh->GetClosestWalkablePoint(point);
        }
        return point;
    }

    void NavMeshManager::DrawDebugVisualization() const {
        if (!m_VisualizeNavMesh) return;

        std::shared_ptr<NavMesh> navMesh;
        {
            std::lock_guard<std::mutex> lock(m_NavMeshMutex);
            navMesh = m_ActiveNavMesh;
        }

        if (!navMesh) return;

        const auto& tiles = navMesh->GetTiles();
        glm::vec4 walkableColor = glm::vec4(0.15f, 0.95f, 0.35f, 0.85f); // Vibrant translucent green
        glm::vec4 diagonalColor = glm::vec4(0.10f, 0.75f, 0.25f, 0.40f);

        float halfSize = navMesh->GetSettings().CellSize * 0.48f;
        float yOffset = 0.03f; // Float slightly above ground to prevent Z-fighting

        for (const auto& tile : tiles) {
            if (!tile.Walkable) continue;

            glm::vec3 c = tile.Center + glm::vec3(0.0f, yOffset, 0.0f);
            glm::vec3 p0 = c + glm::vec3(-halfSize, 0.0f, -halfSize);
            glm::vec3 p1 = c + glm::vec3( halfSize, 0.0f, -halfSize);
            glm::vec3 p2 = c + glm::vec3( halfSize, 0.0f,  halfSize);
            glm::vec3 p3 = c + glm::vec3(-halfSize, 0.0f,  halfSize);

            // Perimeter wireframe
            Renderer3D::DrawLine(p0, p1, walkableColor);
            Renderer3D::DrawLine(p1, p2, walkableColor);
            Renderer3D::DrawLine(p2, p3, walkableColor);
            Renderer3D::DrawLine(p3, p0, walkableColor);

            // Subtle cross indicator
            Renderer3D::DrawLine(p0, p2, diagonalColor);
            Renderer3D::DrawLine(p1, p3, diagonalColor);
        }
    }

}
