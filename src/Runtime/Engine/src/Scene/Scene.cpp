#include "Engivix/Gameplay/VehicleAISystem.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/WorldStreamingSystem.h"
#include "Engivix/Audio/AudioMixer.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ComponentRegistry.h"
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Renderer/Renderer2D.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/DrawCommand.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/Frustum.h"
#include "Engivix/Renderer/GPUMarker.h"
#include "Engivix/Renderer/CommandBuffer.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Crowd/CrowdSimulationSystem.h"
#include "Engivix/Core/Profiler.h"
#include "Engivix/Application.h"
#include "Engivix/UI/UIEngine.h"
#include "Engivix/UI/IGUI.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/AI/BehaviorTree.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "Engivix/Events.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Scripting/BlueprintScriptInstance.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/Gameplay/Combat/CombatSystem.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/Gameplay/VehicleRigScript.h"
#include "Engivix/Animation/FootIKSystem.h"
#include <algorithm>
#include <queue>
#include "Engivix/Renderer/OcclusionCuller.h"
#include <unordered_set>
#include <mutex>
#include <atomic>

namespace Engivix {

    static std::unordered_set<const Scene*> s_ActiveScenes;
    static std::recursive_mutex s_ActiveScenesMutex;
    static std::atomic<uint64_t> s_NextSceneInstanceId{ 1 };

    template<typename Func>
    static void DispatchParallelSceneRange(size_t itemCount, size_t minParallelCount, Func&& batchFn) {
        if (itemCount == 0) return;

        auto& ts = TaskScheduler::Get();
        if (itemCount >= minParallelCount && ts.IsRunning() && ts.GetActiveWorkerCount() > 0) {
            uint32_t workerCount = static_cast<uint32_t>(std::max<size_t>(2, ts.GetActiveWorkerCount()));
            uint32_t batchSize = std::max<uint32_t>(1u, static_cast<uint32_t>((itemCount + workerCount - 1) / workerCount));
            ts.ParallelFor(
                static_cast<uint32_t>(itemCount),
                batchSize,
                [&batchFn](uint32_t startIndex, uint32_t batchCount) {
                    batchFn(static_cast<size_t>(startIndex), static_cast<size_t>(startIndex + batchCount));
                }
            );
            return;
        }

        batchFn(0, itemCount);
    }

    struct Scene::Impl {
        Scene* Owner = nullptr;

        std::unordered_multimap<std::string, entt::entity> m_TagIndex;
        std::unordered_map<UUID, entt::entity> m_UUIDIndex;
        glm::mat4 m_ViewProjection = glm::mat4(1.0f);
        glm::mat4 m_ViewMatrix = glm::mat4(1.0f);
        glm::mat4 m_ProjectionMatrix = glm::mat4(1.0f);
        uint32_t m_ViewportWidth = 0, m_ViewportHeight = 0;
        bool m_HasPrimaryCamera = false;

        // HUD overlay camera state - independent screen-space projection
        glm::mat4 m_HUDViewProjection = glm::mat4(1.0f);
        bool m_HasHUDCamera = false;
        float m_Accumulator = 0.0f;
        float m_LastDeltaTime = 0.016f;
        bool m_AllowSpiralOfDeathClamp = true;
        bool m_HasRuntimeStepped = false;
        bool m_Paused = false;

        bool m_IsBlendingCamera = false;
        entt::entity m_BlendStartCamera = entt::null;
        entt::entity m_BlendTargetCamera = entt::null;
        float m_BlendDuration = 0.0f;
        float m_BlendTime = 0.0f;
        EBlendFunction m_BlendType = EBlendFunction::Cubic;

        glm::mat4 m_BlendStartViewMatrix = glm::mat4(1.0f);
        float m_BlendStartFOV = glm::radians(60.0f);
        float m_BlendStartOrthoSize = 5.0f;
        bool m_SkyEnabled = true;

        float m_ShakeIntensity = 0.0f;
        float m_ShakeDuration = 0.0f;
        float m_ShakeTimeRemaining = 0.0f;
        float m_ShakeElapsed = 0.0f;

        std::unordered_map<entt::entity, Ref<IGUIWidget>> m_ActiveUIWidgets;
        std::vector<ScreenMessage> m_ScreenMessages;

        std::function<void(Entity)> m_OnEntityCreated;
        std::function<void(Entity)> m_OnEntityDestroyed;

        std::vector<SystemEntry> m_Systems;
        bool m_SystemsDirty = true;
        bool m_ScriptsDirty = true;
        uint64_t m_TransformRevision = 1;
        bool m_SceneTransformDirty = true;
        std::vector<SystemBatch> m_ParallelBatches;

        // Persistent task scheduler buffers to eliminate per-tick heap allocations
        std::vector<uint64_t> m_SystemTaskIds;
        std::vector<uint64_t> m_LeafTaskIds;
        std::vector<uint8_t>  m_HasDependents;
        std::vector<uint64_t> m_DirectDependencies;

        bool m_IsUpdating = false;
        uint64_t m_RenderTransformFrameCounter = 0;
        std::vector<entt::entity> m_EntitiesToDestroy;

        void UpdateScripts(float deltaTime);
        glm::mat4 ResolveRenderTransformMemoized(entt::entity entity, float alpha, uint64_t frameId, bool& outInterpolated);
        void UpdateAnimationsAndSockets(float deltaTime, bool dispatchNotifies);
        void DispatchAnimNotifies(Entity entity, const std::vector<AnimNotifyEvent>& notifies);
        void ExecuteFixedUpdateStep(float fixedTimeStep);
        void OnNativeScriptComponentDestroy(entt::registry& registry, entt::entity entity);
        void OnNativeScriptComponentConstruct(entt::registry& registry, entt::entity entity);
        void OnNativeScriptComponentUpdate(entt::registry& registry, entt::entity entity);
        void OnTransformComponentConstruct(entt::registry& registry, entt::entity entity);
        void OnTransformComponentDestroy(entt::registry& registry, entt::entity entity);
        void OnTransformComponentUpdate(entt::registry& registry, entt::entity entity);
        void OnMeshComponentConstruct(entt::registry& registry, entt::entity entity);
        void OnMeshComponentDestroy(entt::registry& registry, entt::entity entity);
        void OnMeshComponentUpdate(entt::registry& registry, entt::entity entity);
        void OnRigidbodyComponentDestroy(entt::registry& registry, entt::entity entity);
        void OnRigidbody2DComponentDestroy(entt::registry& registry, entt::entity entity);
        void SortSystemsTopologically();
        void ScheduleParallelSystems();
        void CompileTaskGraphDependencies();
    };

    Scene::Scene() : m_Impl(std::make_unique<Impl>()), m_InstanceId(s_NextSceneInstanceId.fetch_add(1, std::memory_order_relaxed)) {
        m_Impl->Owner = this;
        m_Impl->m_AllowSpiralOfDeathClamp = (std::getenv("ENGIVIX_RUNNING_TESTS") == nullptr);
        {
            std::lock_guard lock(s_ActiveScenesMutex);
            s_ActiveScenes.insert(this);
        }
        m_Registry.on_construct<NativeScriptComponent>().connect<&Scene::Impl::OnNativeScriptComponentConstruct>(m_Impl.get());
        m_Registry.on_destroy<NativeScriptComponent>().connect<&Scene::Impl::OnNativeScriptComponentDestroy>(m_Impl.get());
        m_Registry.on_update<NativeScriptComponent>().connect<&Scene::Impl::OnNativeScriptComponentUpdate>(m_Impl.get());
        m_Registry.on_construct<TransformComponent>().connect<&Scene::Impl::OnTransformComponentConstruct>(m_Impl.get());
        m_Registry.on_destroy<TransformComponent>().connect<&Scene::Impl::OnTransformComponentDestroy>(m_Impl.get());
        m_Registry.on_update<TransformComponent>().connect<&Scene::Impl::OnTransformComponentUpdate>(m_Impl.get());
        m_Registry.on_construct<MeshRendererComponent>().connect<&Scene::Impl::OnMeshComponentConstruct>(m_Impl.get());
        m_Registry.on_destroy<MeshRendererComponent>().connect<&Scene::Impl::OnMeshComponentDestroy>(m_Impl.get());
        m_Registry.on_update<MeshRendererComponent>().connect<&Scene::Impl::OnMeshComponentUpdate>(m_Impl.get());
        m_Registry.on_destroy<RigidbodyComponent>().connect<&Scene::Impl::OnRigidbodyComponentDestroy>(m_Impl.get());
        m_Registry.on_destroy<Rigidbody2DComponent>().connect<&Scene::Impl::OnRigidbody2DComponentDestroy>(m_Impl.get());

        // Emplace scene-specific TimerManager
        m_Registry.ctx().emplace<TimerManager>();

        // Register global resource pointers in EnTT context registry
        if (Service<InputManager>::IsRegistered()) {
            InputManager& inputManager = Service<InputManager>::Get();
            m_Registry.ctx().insert_or_assign<InputManager*>(&inputManager);
            m_Registry.ctx().insert_or_assign<InputState*>(&inputManager.GetState());
        }
    }

    Scene::~Scene() {
        AudioMixer::Get().ClearSceneFades(this);
        m_Registry.on_construct<NativeScriptComponent>().disconnect<&Scene::Impl::OnNativeScriptComponentConstruct>(m_Impl.get());
        m_Registry.on_destroy<NativeScriptComponent>().disconnect<&Scene::Impl::OnNativeScriptComponentDestroy>(m_Impl.get());
        m_Registry.on_update<NativeScriptComponent>().disconnect<&Scene::Impl::OnNativeScriptComponentUpdate>(m_Impl.get());
        m_Registry.on_construct<TransformComponent>().disconnect<&Scene::Impl::OnTransformComponentConstruct>(m_Impl.get());
        m_Registry.on_destroy<TransformComponent>().disconnect<&Scene::Impl::OnTransformComponentDestroy>(m_Impl.get());
        m_Registry.on_update<TransformComponent>().disconnect<&Scene::Impl::OnTransformComponentUpdate>(m_Impl.get());
        m_Registry.on_construct<MeshRendererComponent>().disconnect<&Scene::Impl::OnMeshComponentConstruct>(m_Impl.get());
        m_Registry.on_destroy<MeshRendererComponent>().disconnect<&Scene::Impl::OnMeshComponentDestroy>(m_Impl.get());
        m_Registry.on_update<MeshRendererComponent>().disconnect<&Scene::Impl::OnMeshComponentUpdate>(m_Impl.get());
        m_Registry.on_destroy<RigidbodyComponent>().disconnect<&Scene::Impl::OnRigidbodyComponentDestroy>(m_Impl.get());
        m_Registry.on_destroy<Rigidbody2DComponent>().disconnect<&Scene::Impl::OnRigidbody2DComponentDestroy>(m_Impl.get());
        {
            std::lock_guard lock(s_ActiveScenesMutex);
            s_ActiveScenes.erase(this);
        }
    }

    bool Scene::IsSceneActive(const Scene* scene) {
        if (!scene) return false;
        std::lock_guard lock(s_ActiveScenesMutex);
        return s_ActiveScenes.find(scene) != s_ActiveScenes.end();
    }

    PhysicsWorld* Scene::GetPhysicsWorld() {
        return m_Registry.ctx().contains<PhysicsWorld>() ? &m_Registry.ctx().get<PhysicsWorld>() : nullptr;
    }

    TimerManager& Scene::GetTimerManager() {
        return m_Registry.ctx().get<TimerManager>();
    }

    void Scene::RegisterEntityUUID(UUID uuid, entt::entity handle) { m_Impl->m_UUIDIndex[uuid] = handle; }
    void Scene::UnregisterEntityUUID(UUID uuid) { m_Impl->m_UUIDIndex.erase(uuid); }
    bool Scene::IsSkyEnabled() const { return m_Impl->m_SkyEnabled; }
    void Scene::SetSkyEnabled(bool enabled) { m_Impl->m_SkyEnabled = enabled; }
    void Scene::SetOnEntityCreatedCallback(const std::function<void(Entity)>& callback) { m_Impl->m_OnEntityCreated = callback; }
    void Scene::SetOnEntityDestroyedCallback(const std::function<void(Entity)>& callback) { m_Impl->m_OnEntityDestroyed = callback; }
    SystemConfig Scene::RegisterSystemInternal(SystemEntry&& entry) {
        m_Impl->m_Systems.push_back(std::move(entry));
        m_Impl->m_SystemsDirty = true;
        return SystemConfig{ &m_Impl->m_Systems.back() };
    }
    size_t Scene::GetSystemCount() const { return m_Impl->m_Systems.size(); }
    bool Scene::IsSceneTransformDirty() const { return m_Impl->m_SceneTransformDirty; }
    void Scene::ClearSceneTransformDirty() { m_Impl->m_SceneTransformDirty = false; }
    uint64_t Scene::GetTransformRevision() const { return m_Impl->m_TransformRevision; }
    uint32_t Scene::GetViewportWidth() const { return m_Impl->m_ViewportWidth; }
    uint32_t Scene::GetViewportHeight() const { return m_Impl->m_ViewportHeight; }
    glm::mat4 Scene::GetViewProjection() const { return m_Impl->m_ViewProjection; }
    glm::mat4 Scene::GetViewMatrix() const { return m_Impl->m_ViewMatrix; }
    glm::mat4 Scene::GetProjectionMatrix() const { return m_Impl->m_ProjectionMatrix; }
    bool Scene::HasPrimaryCamera() const { return m_Impl->m_HasPrimaryCamera; }
    const std::vector<Scene::ScreenMessage>& Scene::GetScreenMessages() const { return m_Impl->m_ScreenMessages; }
    void Scene::SetAllowSpiralOfDeathClamp(bool allow) { m_Impl->m_AllowSpiralOfDeathClamp = allow; }
    bool Scene::IsSpiralOfDeathClampAllowed() const { return m_Impl->m_AllowSpiralOfDeathClamp; }

    void Scene::TriggerCameraShake(float intensity, float duration) {
        if (!m_Impl) return;
        float clampedIntensity = glm::clamp(intensity, 0.0f, 5.0f);
        float clampedDuration = glm::clamp(duration, 0.01f, 10.0f);
        if (clampedIntensity <= 0.0f) return;

        if (m_Impl->m_ShakeTimeRemaining > 0.0f) {
            m_Impl->m_ShakeIntensity = std::max(m_Impl->m_ShakeIntensity, clampedIntensity);
            m_Impl->m_ShakeDuration = std::max(m_Impl->m_ShakeDuration, clampedDuration);
            m_Impl->m_ShakeTimeRemaining = std::max(m_Impl->m_ShakeTimeRemaining, clampedDuration);
        } else {
            m_Impl->m_ShakeIntensity = clampedIntensity;
            m_Impl->m_ShakeDuration = clampedDuration;
            m_Impl->m_ShakeTimeRemaining = clampedDuration;
            m_Impl->m_ShakeElapsed = 0.0f;
        }
    }

    bool Scene::IsCameraShaking() const {
        return m_Impl && m_Impl->m_ShakeTimeRemaining > 0.0f && m_Impl->m_ShakeIntensity > 0.0f;
    }

    glm::vec3 Scene::GetCameraShakeOffset() const {
        if (!IsCameraShaking()) return glm::vec3(0.0f);
        float norm = glm::clamp(m_Impl->m_ShakeTimeRemaining / std::max(m_Impl->m_ShakeDuration, 0.001f), 0.0f, 1.0f);
        float falloff = norm * norm;
        float t = m_Impl->m_ShakeElapsed;
        float amp = m_Impl->m_ShakeIntensity * falloff;
        float ox = std::sin(t * 47.0f) * 0.65f + std::cos(t * 73.0f) * 0.35f;
        float oy = std::cos(t * 53.0f) * 0.65f + std::sin(t * 89.0f) * 0.35f;
        float oz = std::sin(t * 37.0f) * 0.25f;
        return glm::vec3(ox * amp, oy * amp, oz * amp);
    }


    SystemConfig& SystemConfig::OnlyInState(SceneState state) {
        return RunIf([state](entt::registry&) {
            if (Service<SceneManager>::IsRegistered()) {
                return Service<SceneManager>::Get().GetState() == state;
            }
            return true;
        });
    }

    void Scene::Impl::SortSystemsTopologically() {
        if (m_Systems.empty()) return;

        // 1. Assign names to unnamed systems and map names to system entries
        std::unordered_map<std::string, size_t> nameToIndex;
        for (size_t i = 0; i < m_Systems.size(); ++i) {
            if (m_Systems[i].Name.empty()) {
                m_Systems[i].Name = "__auto_sys_" + std::to_string(i);
            }
            nameToIndex[m_Systems[i].Name] = i;
        }

        // 2. Build the adjacency list of dependencies (A -> B means A must run before B)
        std::vector<std::vector<size_t>> adj(m_Systems.size());
        for (size_t i = 0; i < m_Systems.size(); ++i) {
            const auto& sys = m_Systems[i];
            
            // RunAfter dependencies: other -> Owner
            for (const auto& otherName : sys.RunAfter) {
                auto it = nameToIndex.find(otherName);
                if (it != nameToIndex.end()) {
                    adj[it->second].push_back(i);
                }
            }

            // RunBefore dependencies: Owner -> other
            for (const auto& otherName : sys.RunBefore) {
                auto it = nameToIndex.find(otherName);
                if (it != nameToIndex.end()) {
                    adj[i].push_back(it->second);
                }
            }
        }

        // 3. Stable Topological Sort via Kahn's algorithm + min-heap:
        //    preserves registration order whenever no explicit RunAfter/RunBefore edge constrains it.
        const size_t n = m_Systems.size();
        std::vector<size_t> indegree(n, 0);
        for (size_t u = 0; u < n; ++u) {
            for (size_t v : adj[u]) {
                ++indegree[v];
            }
        }

        std::priority_queue<size_t, std::vector<size_t>, std::greater<size_t>> ready;
        for (size_t i = 0; i < n; ++i) {
            if (indegree[i] == 0) {
                ready.push(i);
            }
        }

        std::vector<size_t> order;
        order.reserve(n);
        while (!ready.empty()) {
            const size_t u = ready.top();
            ready.pop();
            order.push_back(u);
            for (size_t v : adj[u]) {
                if (--indegree[v] == 0) {
                    ready.push(v);
                }
            }
        }

        if (order.size() != n) {
            ENG_CORE_ERROR("ECS: Cyclic dependency detected in systems scheduling! Falling back to original registration order.");
            return;
        }

        std::vector<SystemEntry> sortedSystems;
        sortedSystems.reserve(n);
        for (size_t idx : order) {
            sortedSystems.push_back(std::move(m_Systems[idx]));
        }
        m_Systems = std::move(sortedSystems);
    }

    void Scene::Impl::ScheduleParallelSystems() {
        m_ParallelBatches.clear();
        if (m_Systems.empty()) return;

        for (size_t i = 0; i < m_Systems.size(); ++i) {
            // Respect registration/topological order: system i must be placed strictly AFTER
            // the latest batch containing any conflicting system (prevents RAW/WAR/WAW reordering).
            int64_t earliestAllowedBatch = 0;
            for (size_t b = 0; b < m_ParallelBatches.size(); ++b) {
                for (size_t batchSysIdx : m_ParallelBatches[b].SystemIndices) {
                    if (!SystemsCompatible(m_Systems[i].Access, m_Systems[batchSysIdx].Access)) {
                        earliestAllowedBatch = static_cast<int64_t>(b) + 1;
                        break;
                    }
                }
            }

            if (static_cast<size_t>(earliestAllowedBatch) < m_ParallelBatches.size()) {
                m_ParallelBatches[static_cast<size_t>(earliestAllowedBatch)].SystemIndices.push_back(i);
            } else {
                SystemBatch newBatch;
                newBatch.SystemIndices.push_back(i);
                m_ParallelBatches.push_back(std::move(newBatch));
            }
        }
    }

    void Scene::Impl::CompileTaskGraphDependencies() {
        for (size_t i = 0; i < m_Systems.size(); ++i) {
            auto& sys = m_Systems[i];
            sys.PredecessorIndices.clear();
            for (size_t j = 0; j < i; ++j) {
                if (!SystemsCompatible(sys.Access, m_Systems[j].Access)) {
                    sys.PredecessorIndices.push_back(j);
                }
            }
        }
    }

    std::shared_ptr<Scene> Scene::Copy(std::shared_ptr<Scene> other) {
        std::shared_ptr<Scene> newScene = std::make_shared<Scene>();
        auto& srcReg = other->m_Registry;
        auto& dstReg = newScene->m_Registry;

        // 1. Create all entities with identical handles
        for (auto entity : srcReg.storage<entt::entity>()) {
            (void)dstReg.create(entity);
        }

        // 2. Copy all components by type using the AllComponents list
        ForEachComponent(AllComponents{}, [&]<typename T>() {
            auto view = srcReg.view<T>();
            for (auto entity : view) {
                if (srcReg.valid(entity)) {
                    dstReg.emplace_or_replace<T>(entity, view.template get<T>(entity));
                }
            }
        });

        // 3. Copy other scene properties
        newScene->m_Impl->m_TagIndex = other->m_Impl->m_TagIndex;
        newScene->m_Impl->m_UUIDIndex = other->m_Impl->m_UUIDIndex;
        newScene->m_Impl->m_ViewportWidth = other->m_Impl->m_ViewportWidth;
        newScene->m_Impl->m_ViewportHeight = other->m_Impl->m_ViewportHeight;
        newScene->m_Impl->m_HasPrimaryCamera = other->m_Impl->m_HasPrimaryCamera;
        newScene->m_Impl->m_ViewMatrix = other->m_Impl->m_ViewMatrix;
        newScene->m_Impl->m_ProjectionMatrix = other->m_Impl->m_ProjectionMatrix;
        newScene->m_Impl->m_ViewProjection = other->m_Impl->m_ViewProjection;
        newScene->m_Impl->m_HUDViewProjection = other->m_Impl->m_HUDViewProjection;
        newScene->m_Impl->m_HasHUDCamera = other->m_Impl->m_HasHUDCamera;
        newScene->m_Impl->m_SkyEnabled = other->m_Impl->m_SkyEnabled;

        return newScene;
    }

    Entity Scene::CreateEntity() {
        return CreateEntityWithUUID(UUID(), "Entity");
    }

    Entity Scene::CreateEntity(const std::string& name) {
        return CreateEntityWithUUID(UUID(), name);
    }

    Entity Scene::CreateEntityWithUUID(UUID uuid, const std::string& name) {
        std::lock_guard<std::recursive_mutex> lock(m_RegistryMutex);
        Entity entity = { m_Registry.create(), this };
        entity.AddComponent<IDComponent>(uuid);
        entity.AddComponent<TransformComponent>();
        std::string tag = name.empty() ? "Entity" : name;
        entity.AddComponent<TagComponent>(tag);
        m_Impl->m_TagIndex.emplace(tag, entity.m_EntityHandle);
        m_Impl->m_UUIDIndex[uuid] = entity.m_EntityHandle;
        MarkSceneTransformDirty();
        if (m_Impl->m_OnEntityCreated) {
            m_Impl->m_OnEntityCreated(entity);
        }
        return entity;
    }

    Entity Scene::CreateEntityFromPrefab(const std::string& prefabPath) { 
        return PrefabManager::InstantiatePrefab(this, prefabPath); 
    }

    void Scene::RebuildPrefabInstances() {
        PrefabManager::SyncAllInScene(this);
    }

    void Scene::DestroyEntity(Entity entity) {
        std::lock_guard<std::recursive_mutex> lock(m_RegistryMutex);
        if (entity.m_EntityHandle == entt::null || !m_Registry.valid(entity.m_EntityHandle)) {
            return;
        }
        if (m_Impl->m_IsUpdating) {
            if (std::find(m_Impl->m_EntitiesToDestroy.begin(), m_Impl->m_EntitiesToDestroy.end(), entity.m_EntityHandle) == m_Impl->m_EntitiesToDestroy.end()) {
                m_Impl->m_EntitiesToDestroy.push_back(entity.m_EntityHandle);
            }
            return;
        }

        if (m_Impl->m_OnEntityDestroyed) {
            m_Impl->m_OnEntityDestroyed(entity);
        }

        if (auto* pw = GetPhysicsWorld()) {
            pw->DestroyBody(static_cast<uint32_t>(entity.m_EntityHandle));
        }

        if (entity.HasComponent<IDComponent>()) {
            m_Impl->m_UUIDIndex.erase(entity.GetComponent<IDComponent>().ID);
        }

        if (entity.HasComponent<TagComponent>()) {
            const auto& tag = entity.GetComponent<TagComponent>().Tag;
            auto [begin, end] = m_Impl->m_TagIndex.equal_range(tag);
            for (auto it = begin; it != end; ++it) {
                if (it->second == entity.m_EntityHandle) {
                    m_Impl->m_TagIndex.erase(it);
                    break;
                }
            }
        }

        if (entity.HasComponent<RelationshipComponent>()) {
            auto& rc = entity.GetComponent<RelationshipComponent>(); entt::entity child = rc.FirstChild;
            while (child != entt::null) { entt::entity next = m_Registry.get<RelationshipComponent>(child).NextSibling; DestroyEntity({ child, this }); child = next; }
            UnparentEntity(entity);
        }

        if (entity.HasComponent<BlueprintComponent>()) {
            auto& bc = entity.GetComponent<BlueprintComponent>();
            auto childrenCopy = bc.SpawnedChildren;
            bc.SpawnedChildren.clear();
            for (auto childHandle : childrenCopy) {
                if (m_Registry.valid(childHandle) && childHandle != entity.m_EntityHandle) {
                    DestroyEntity({ childHandle, this });
                }
            }
        }
        m_Registry.destroy(entity.m_EntityHandle);
        MarkSceneTransformDirty();
    }

    void Scene::ClearEntities() {
        if (auto* pw = GetPhysicsWorld()) {
            for (auto e : m_Registry.view<RigidbodyComponent>()) {
                pw->DestroyBody((uint32_t)e);
            }
            for (auto e : m_Registry.view<Rigidbody2DComponent>()) {
                pw->DestroyBody((uint32_t)e);
            }
        }
        m_Registry.clear();
        m_Impl->m_UUIDIndex.clear();
        m_Impl->m_TagIndex.clear();
        m_Impl->m_ActiveUIWidgets.clear();
        m_Impl->m_EntitiesToDestroy.clear();
        MarkSceneTransformDirty();
    }

    Entity Scene::FindEntityByTag(const std::string& tag) {
        auto [begin, end] = m_Impl->m_TagIndex.equal_range(tag);
        for (auto it = begin; it != end; ++it) {
            if (m_Registry.valid(it->second)) {
                return { it->second, this };
            }
        }
        auto view = m_Registry.view<TagComponent>();
        for (auto ent : view) {
            if (view.get<TagComponent>(ent).Tag == tag) {
                m_Impl->m_TagIndex.emplace(tag, ent);
                return { ent, this };
            }
        }
        return {};
    }

    std::vector<Entity> Scene::FindEntitiesByTag(const std::string& tag) {
        std::vector<Entity> results;
        auto [begin, end] = m_Impl->m_TagIndex.equal_range(tag);
        for (auto it = begin; it != end; ++it) {
            if (m_Registry.valid(it->second)) {
                results.push_back({ it->second, this });
            }
        }
        if (results.empty()) {
            auto view = m_Registry.view<TagComponent>();
            for (auto ent : view) {
                if (view.get<TagComponent>(ent).Tag == tag) {
                    m_Impl->m_TagIndex.emplace(tag, ent);
                    results.push_back({ ent, this });
                }
            }
        }
        return results;
    }

    Entity Scene::FindEntityByUUID(UUID uuid) {
        auto it = m_Impl->m_UUIDIndex.find(uuid);
        if (it != m_Impl->m_UUIDIndex.end() && m_Registry.valid(it->second)) {
            return { it->second, this };
        }
        auto view = m_Registry.view<IDComponent>();
        for (auto ent : view) {
            if (view.get<IDComponent>(ent).ID == uuid) {
                m_Impl->m_UUIDIndex[uuid] = ent;
                return { ent, this };
            }
        }
        return {};
    }

    void Scene::SetEntityTag(Entity entity, const std::string& newTag) {
        if (!entity.HasComponent<TagComponent>()) return;
        auto& tc = entity.GetComponent<TagComponent>();
        auto [begin, end] = m_Impl->m_TagIndex.equal_range(tc.Tag);
        for (auto it = begin; it != end; ++it) {
            if (it->second == entity.m_EntityHandle) {
                m_Impl->m_TagIndex.erase(it);
                break;
            }
        }
        tc.Tag = newTag;
        m_Impl->m_TagIndex.emplace(newTag, entity.m_EntityHandle);
    }

    Entity Scene::DuplicateEntity(Entity entity) {
        if (!entity.IsValid()) return Entity();
        Entity newEntity = CreateEntity(); CopyEntityTo(entity, newEntity);
        if (entity.HasComponent<RelationshipComponent>()) {
            auto& rc = entity.GetComponent<RelationshipComponent>(); entt::entity current = rc.FirstChild;
            int siblingGuard = 0;
            while (current != entt::null && m_Registry.valid(current) && siblingGuard++ < 4096) {
                // Spawned blueprint child entities are reconstructed dynamically; do not duplicate them manually
                if (!m_Registry.all_of<BlueprintChildComponent>(current)) {
                    Entity childDuplicate = DuplicateEntity({ current, this });
                    ParentEntity(childDuplicate, newEntity);
                }
                if (!m_Registry.all_of<RelationshipComponent>(current)) break;
                current = m_Registry.get<RelationshipComponent>(current).NextSibling;
            }
        }
        return newEntity;
    }

    void Scene::CopyEntityTo(Entity src, Entity dst) {
        UUID dstUUID = dst.HasComponent<IDComponent>() ? dst.GetComponent<IDComponent>().ID : UUID();

        for (auto [id, storage] : m_Registry.storage()) {
            if (storage.contains(src.m_EntityHandle)) {
                if (storage.contains(dst.m_EntityHandle)) {
                    storage.erase(dst.m_EntityHandle);
                }
                storage.push(dst.m_EntityHandle, storage.value(src.m_EntityHandle));
            }
        }

        // Restore dst's unique UUID so it doesn't collide with src's UUID
        if (dst.HasComponent<IDComponent>()) {
            dst.GetComponent<IDComponent>().ID = dstUUID;
            m_Impl->m_UUIDIndex[dstUUID] = dst.m_EntityHandle;
        } else {
            dst.AddComponent<IDComponent>(dstUUID);
            m_Impl->m_UUIDIndex[dstUUID] = dst.m_EntityHandle;
        }
        
        // Special case for TagComponent to append "(Copy)"
        if (dst.HasComponent<TagComponent>()) {
            auto& tc = dst.GetComponent<TagComponent>();
            std::string oldTag = tc.Tag;
            tc.Tag += " (Copy)";
            auto [begin, end] = m_Impl->m_TagIndex.equal_range(oldTag);
            for (auto it = begin; it != end; ++it) {
                if (it->second == dst.m_EntityHandle) {
                    m_Impl->m_TagIndex.erase(it);
                    break;
                }
            }
            m_Impl->m_TagIndex.emplace(tc.Tag, dst.m_EntityHandle);
        }

        // Special case for NativeScriptComponent: deep-copy instance to avoid use-after-free / double-free
        if (dst.HasComponent<NativeScriptComponent>()) {
            auto& nsc = dst.GetComponent<NativeScriptComponent>();
            nsc.Instance = nullptr;
            if (nsc.InstantiateScript) {
                nsc.Instance = nsc.InstantiateScript();
                if (nsc.Instance) {
                    nsc.Instance->m_Entity = dst;
                    nsc.Instance->OnCreate();
                }
            }
        }

        // Special case for RelationshipComponent: reset links on duplicate (DuplicateEntity handles hierarchy)
        if (dst.HasComponent<RelationshipComponent>()) {
            auto& rc = dst.GetComponent<RelationshipComponent>();
            rc.Parent = entt::null;
            rc.FirstChild = entt::null;
            rc.PrevSibling = entt::null;
            rc.NextSibling = entt::null;
        }

        // Special case for BlueprintComponent: reset instancing state on duplicate so duplicate spawns its own components
        if (dst.HasComponent<BlueprintComponent>()) {
            auto& bc = dst.GetComponent<BlueprintComponent>();
            bc.IsInstanced = false;
            bc.SpawnedChildren.clear();
            bc.RuntimeInstance = nullptr;
        }
        if (dst.HasComponent<TransformComponent>()) {
            auto& tc = dst.GetComponent<TransformComponent>();
            tc.IsWorldDirty = true;
            tc.Initialized = false;
        }
        if (dst.HasComponent<RigidbodyComponent>()) {
            auto& rb = dst.GetComponent<RigidbodyComponent>();
            rb.RuntimeBodyID = 0xffffffff;
        }
        if (dst.HasComponent<Rigidbody2DComponent>()) {
            auto& rb2d = dst.GetComponent<Rigidbody2DComponent>();
            rb2d.RuntimeBody = nullptr;
        }
        if (dst.HasComponent<CharacterControllerComponent>()) {
            auto& cc = dst.GetComponent<CharacterControllerComponent>();
            cc.RuntimeCharacter = nullptr;
        }
    }

    void Scene::ParentEntity(Entity child, Entity parent) {
        if (child.m_EntityHandle == parent.m_EntityHandle) {
            ENG_CORE_WARN("Scene: Cannot parent an entity to itself!");
            return;
        }

        // Cycle check: check if child is an ancestor of parent
        auto currentParent = parent.m_EntityHandle;
        int cycleHop = 0;
        while (currentParent != entt::null && cycleHop < 128) {
            if (currentParent == child.m_EntityHandle) {
                ENG_CORE_WARN("Scene: Circular parenting detected! Cannot parent ancestor to descendant.");
                return;
            }
            if (m_Registry.any_of<RelationshipComponent>(currentParent)) {
                currentParent = m_Registry.get<RelationshipComponent>(currentParent).Parent;
            } else {
                break;
            }
            cycleHop++;
        }
        if (cycleHop >= 128) {
            ENG_CORE_WARN("Scene: Existing cycle or excessive depth detected in parent hierarchy! Cannot parent.");
            return;
        }

        if (!child.HasComponent<RelationshipComponent>()) child.AddComponent<RelationshipComponent>();
        if (!parent.HasComponent<RelationshipComponent>()) parent.AddComponent<RelationshipComponent>();
        UnparentEntity(child); auto& childRc = child.GetComponent<RelationshipComponent>(); auto& parentRc = parent.GetComponent<RelationshipComponent>();
        childRc.Parent = parent.m_EntityHandle; childRc.NextSibling = parentRc.FirstChild;
        if (parentRc.FirstChild != entt::null &&
            m_Registry.valid(parentRc.FirstChild) &&
            m_Registry.all_of<RelationshipComponent>(parentRc.FirstChild)) {
            m_Registry.get<RelationshipComponent>(parentRc.FirstChild).PrevSibling = child.m_EntityHandle;
        }
        parentRc.FirstChild = child.m_EntityHandle; 
        MarkTransformDirty(child.m_EntityHandle);
    }

    void Scene::UnparentEntity(Entity entity) {
        if (!entity.HasComponent<RelationshipComponent>()) return;
        auto& rc = entity.GetComponent<RelationshipComponent>();
        if (rc.Parent != entt::null && m_Registry.valid(rc.Parent) && m_Registry.any_of<RelationshipComponent>(rc.Parent)) {
            auto& parentRc = m_Registry.get<RelationshipComponent>(rc.Parent);
            if (parentRc.FirstChild == entity.m_EntityHandle) parentRc.FirstChild = rc.NextSibling;
        }
        if (rc.PrevSibling != entt::null && m_Registry.valid(rc.PrevSibling) && m_Registry.any_of<RelationshipComponent>(rc.PrevSibling)) {
            m_Registry.get<RelationshipComponent>(rc.PrevSibling).NextSibling = rc.NextSibling;
        }
        if (rc.NextSibling != entt::null && m_Registry.valid(rc.NextSibling) && m_Registry.any_of<RelationshipComponent>(rc.NextSibling)) {
            m_Registry.get<RelationshipComponent>(rc.NextSibling).PrevSibling = rc.PrevSibling;
        }
        rc.Parent = entt::null;
        rc.PrevSibling = entt::null;
        rc.NextSibling = entt::null; 
        MarkTransformDirty(entity.m_EntityHandle);
    }

    std::vector<Scene::SceneAssetReference> Scene::FindAssetReferences(AssetHandle handle) const {
        std::vector<SceneAssetReference> refs;
        if (handle == 0) return refs;

        auto getEntityName = [&](entt::entity e) -> std::string {
            if (m_Registry.all_of<TagComponent>(e)) {
                return m_Registry.get<TagComponent>(e).Tag;
            }
            return "Entity_" + std::to_string(static_cast<uint32_t>(e));
        };

        // 1. MeshRendererComponent
        auto meshView = m_Registry.view<MeshRendererComponent>();
        for (auto e : meshView) {
            const auto& mr = meshView.get<MeshRendererComponent>(e);
            std::string name = getEntityName(e);
            if (mr.MeshData == handle) {
                refs.push_back({ e, name, "MeshRendererComponent (Mesh)" });
            }
            if (mr.Material == handle) {
                refs.push_back({ e, name, "MeshRendererComponent (Material)" });
            }
            for (size_t i = 0; i < mr.LODMeshes.size(); ++i) {
                if (mr.LODMeshes[i] == handle) {
                    refs.push_back({ e, name, "MeshRendererComponent (LOD " + std::to_string(i) + ")" });
                }
            }
        }

        // 2. SkeletalMeshComponent
        auto skelView = m_Registry.view<SkeletalMeshComponent>();
        for (auto e : skelView) {
            const auto& sm = skelView.get<SkeletalMeshComponent>(e);
            std::string name = getEntityName(e);
            if (sm.MeshData == handle) {
                refs.push_back({ e, name, "SkeletalMeshComponent (Mesh)" });
            }
            if (sm.Material == handle) {
                refs.push_back({ e, name, "SkeletalMeshComponent (Material)" });
            }
        }

        // 3. SpriteRendererComponent
        auto spriteView = m_Registry.view<SpriteRendererComponent>();
        for (auto e : spriteView) {
            const auto& sr = spriteView.get<SpriteRendererComponent>(e);
            if (sr.Texture == handle) {
                refs.push_back({ e, getEntityName(e), "SpriteRendererComponent (Texture)" });
            }
        }

        // 4. BlueprintComponent
        auto bpView = m_Registry.view<BlueprintComponent>();
        for (auto e : bpView) {
            const auto& bp = bpView.get<BlueprintComponent>(e);
            if (bp.BlueprintAsset == handle) {
                refs.push_back({ e, getEntityName(e), "BlueprintComponent" });
            }
        }

        // 5. AudioSourceComponent (check by file path)
        AssetMetadata meta;
        if (AssetRegistry::GetAssetData(handle, meta) && !meta.FilePath.empty()) {
            std::string canonPath = AssetRegistry::CanonicalizePath(meta.FilePath);
            auto audioView = m_Registry.view<AudioSourceComponent>();
            for (auto e : audioView) {
                const auto& asc = audioView.get<AudioSourceComponent>(e);
                if (!asc.SoundPath.empty() && AssetRegistry::CanonicalizePath(asc.SoundPath) == canonPath) {
                    refs.push_back({ e, getEntityName(e), "AudioSourceComponent (Sound)" });
                }
            }
        }

        return refs;
    }

    void Scene::ReplaceAssetReferences(AssetHandle oldHandle, AssetHandle newHandle) {
        if (oldHandle == 0 || oldHandle == newHandle) return;

        // 1. MeshRendererComponent
        auto meshView = m_Registry.view<MeshRendererComponent>();
        for (auto e : meshView) {
            auto& mr = meshView.get<MeshRendererComponent>(e);
            bool changed = false;
            if (mr.MeshData == oldHandle) {
                mr.MeshData = newHandle;
                mr.MeshCached = nullptr;
                mr.CachedMeshHandle = 0;
                mr.MeshCachedLoaded = false;
                changed = true;
            }
            if (mr.Material == oldHandle) {
                mr.Material = newHandle;
                mr.MaterialCached = nullptr;
                mr.CachedMaterialHandle = 0;
                mr.CachedMaterialRevision = 0;
                mr.MaterialCachedLoaded = false;
                mr.RuntimeMaterialCached = {};
                changed = true;
            }
            for (auto& lod : mr.LODMeshes) {
                if (lod == oldHandle) {
                    lod = newHandle;
                    changed = true;
                }
            }
            if (changed) {
                MarkTransformDirty(e);
            }
        }

        // 2. SkeletalMeshComponent
        auto skelView = m_Registry.view<SkeletalMeshComponent>();
        for (auto e : skelView) {
            auto& sm = skelView.get<SkeletalMeshComponent>(e);
            bool changed = false;
            if (sm.MeshData == oldHandle) {
                sm.MeshData = newHandle;
                sm.MeshCached = nullptr;
                sm.CachedMeshHandle = 0;
                sm.MeshCachedLoaded = false;
                changed = true;
            }
            if (sm.Material == oldHandle) {
                sm.Material = newHandle;
                sm.MaterialCached = nullptr;
                sm.CachedMaterialHandle = 0;
                sm.CachedMaterialRevision = 0;
                sm.MaterialCachedLoaded = false;
                sm.RuntimeMaterialCached = {};
                changed = true;
            }
            if (changed) {
                MarkTransformDirty(e);
            }
        }

        // 3. SpriteRendererComponent
        auto spriteView = m_Registry.view<SpriteRendererComponent>();
        for (auto e : spriteView) {
            auto& sr = spriteView.get<SpriteRendererComponent>(e);
            if (sr.Texture == oldHandle) {
                sr.Texture = newHandle;
            }
        }

        // 4. BlueprintComponent
        auto bpView = m_Registry.view<BlueprintComponent>();
        for (auto e : bpView) {
            auto& bp = bpView.get<BlueprintComponent>(e);
            if (bp.BlueprintAsset == oldHandle) {
                bp.BlueprintAsset = newHandle;
            }
        }

        // 5. AudioSourceComponent
        AssetMetadata oldMeta, newMeta;
        if (AssetRegistry::GetAssetData(oldHandle, oldMeta) && AssetRegistry::GetAssetData(newHandle, newMeta)) {
            std::string oldCanon = AssetRegistry::CanonicalizePath(oldMeta.FilePath);
            auto audioView = m_Registry.view<AudioSourceComponent>();
            for (auto e : audioView) {
                auto& asc = audioView.get<AudioSourceComponent>(e);
                if (!asc.SoundPath.empty() && AssetRegistry::CanonicalizePath(asc.SoundPath) == oldCanon) {
                    asc.SoundPath = newMeta.FilePath;
                }
            }
        }

        ENG_CORE_INFO("Scene: Replaced asset references {} -> {}", (uint64_t)oldHandle, (uint64_t)newHandle);
    }

    void Scene::FixupAssetReferences(const std::string& oldPathStr, const std::string& newPathStr) {
        std::string oldCanonical = AssetRegistry::CanonicalizePath(oldPathStr);
        std::string newCanonical = AssetRegistry::CanonicalizePath(newPathStr);

        if (oldCanonical.empty() || newCanonical.empty()) return;

        // Invalidate per-frame render caches on MeshRendererComponent so they re-resolve updated AssetManager paths
        auto meshView = m_Registry.view<MeshRendererComponent>();
        for (auto e : meshView) {
            auto& mr = meshView.get<MeshRendererComponent>(e);
            mr.MeshCached = nullptr;
            mr.MaterialCached = nullptr;
            mr.CachedMeshHandle = 0;
            mr.CachedMaterialHandle = 0;
        }
        ENG_CORE_INFO("Scene: Fixed asset references for '{}' -> '{}'", oldCanonical, newCanonical);
    }

    void Scene::RebuildBlueprintInstances(Entity entity) {
        if (!entity.HasComponent<BlueprintComponent>()) return;
        auto& bc = entity.GetComponent<BlueprintComponent>();

        ENG_CORE_INFO("RebuildBlueprintInstances: Called for entity '{}' (ID={}) with BlueprintAsset handle = {}", 
            entity.GetComponent<TagComponent>().Tag, (uint32_t)entity.GetHandle(), bc.BlueprintAsset);

        // Destroy existing spawned children
        for (auto childHandle : bc.SpawnedChildren) {
            if (m_Registry.valid(childHandle)) {
                DestroyEntity({childHandle, this});
            }
        }
        bc.SpawnedChildren.clear();

        if (bc.BlueprintAsset == 0) {
            ENG_CORE_WARN("RebuildBlueprintInstances: BlueprintAsset handle is 0");
            return;
        }

        // Don't attempt to instance while the asset is still being loaded asynchronously.
        // GetBlueprint() returns a shared placeholder with an empty Components vector while
        // the real .exbp file is loading in the background.  If we proceed now we'd spawn
        // zero children and permanently set IsInstanced=true, preventing a retry once the
        // real asset arrives.
        if (AssetManager::IsLoading(bc.BlueprintAsset)) {
            ENG_CORE_INFO("RebuildBlueprintInstances: Blueprint asset {} still loading, deferring instancing", bc.BlueprintAsset);
            return;  // Leave IsInstanced false so we retry next frame
        }

        auto bpAsset = AssetManager::GetBlueprint(bc.BlueprintAsset);
        if (!bpAsset) {
            ENG_CORE_WARN("RebuildBlueprintInstances: Failed to retrieve BlueprintAsset from AssetManager (handle = {})", bc.BlueprintAsset);
            return;
        }

        // Double-check: if the asset loaded but has no components AND its BlueprintName is
        // empty, this is still the static placeholder — defer until the real asset arrives.
        if (bpAsset->Components.empty() && bpAsset->BlueprintName.empty() && !bc.BlueprintName.empty()) {
            ENG_CORE_INFO("RebuildBlueprintInstances: Blueprint asset appears to be placeholder, deferring instancing");
            return;
        }

        // Clean up any existing children attached to this entity in the hierarchy:
        // Either they have BlueprintChildComponent pointing to this entity,
        // OR they are legacy duplicates loaded from an older scene file whose tag matches a component in the BlueprintAsset.
        if (entity.HasComponent<RelationshipComponent>()) {
            std::vector<entt::entity> childrenToDestroy;
            entt::entity child = entity.GetComponent<RelationshipComponent>().FirstChild;
            while (child != entt::null && m_Registry.valid(child)) {
                entt::entity next = entt::null;
                if (m_Registry.all_of<RelationshipComponent>(child)) {
                    next = m_Registry.get<RelationshipComponent>(child).NextSibling;
                }

                bool isBlueprintChild = m_Registry.all_of<BlueprintChildComponent>(child);
                if (!isBlueprintChild && bpAsset) {
                    const auto& tag = m_Registry.all_of<TagComponent>(child) ? m_Registry.get<TagComponent>(child).Tag : "";
                    for (const auto& compNode : bpAsset->Components) {
                        if (compNode.Name == tag) {
                            isBlueprintChild = true;
                            break;
                        }
                    }
                }

                if (isBlueprintChild) {
                    childrenToDestroy.push_back(child);
                }
                child = next;
            }

            for (auto c : childrenToDestroy) {
                if (m_Registry.valid(c) && c != entity.m_EntityHandle) {
                    DestroyEntity({c, this});
                }
            }
        }

        ENG_CORE_INFO("RebuildBlueprintInstances: Spawning {} components for Blueprint '{}'", bpAsset->Components.size(), bc.BlueprintName);

        std::unordered_map<UUID, Entity> compIdToEntity;

        for (auto& compNode : bpAsset->Components) {
            Entity child = CreateEntity();
            child.GetComponent<TagComponent>().Tag = compNode.Name;
            child.AddComponent<BlueprintChildComponent>(entity.m_EntityHandle, compNode.Id);
            
            auto& tc = child.GetComponent<TransformComponent>();
            tc.Translation = compNode.Position;
            tc.Rotation = glm::vec3(compNode.Rotation.x, compNode.Rotation.y, compNode.Rotation.z);
            tc.Scale = compNode.Scale;

            std::string renderPath = compNode.AssetPath;
            if (renderPath.empty()) {
                if (compNode.Type == ComponentType::Camera || compNode.Type == ComponentType::Audio) {
                    renderPath = "";
                } else if (compNode.Type == ComponentType::CollisionBox) {
                    renderPath = "EngineContent/models/Cube.glb";
                } else if (compNode.Type == ComponentType::CollisionSphere) {
                    renderPath = "EngineContent/models/Sphere.glb";
                } else if (compNode.Type == ComponentType::CollisionCapsule) {
                    renderPath = "EngineContent/models/Capsule.glb";
                } else if (compNode.Type == ComponentType::LightPoint || compNode.Type == ComponentType::LightDirectional) {
                    renderPath = "EngineContent/models/Sphere.glb";
                } else if (compNode.Type == ComponentType::LightSpot) {
                    renderPath = "EngineContent/models/Cone.glb";
                } else {
                    std::string nameLower = compNode.Name;
                    std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
                    if (nameLower.find("cube") != std::string::npos || nameLower.find("box") != std::string::npos) {
                        renderPath = "EngineContent/models/Cube.glb";
                    } else if (nameLower.find("sphere") != std::string::npos) {
                        renderPath = "EngineContent/models/Sphere.glb";
                    } else if (nameLower.find("plane") != std::string::npos) {
                        renderPath = "EngineContent/models/Plane.glb";
                    } else if (nameLower.find("cylinder") != std::string::npos) {
                        renderPath = "EngineContent/models/Cylinder.glb";
                    } else if (nameLower.find("cone") != std::string::npos) {
                        renderPath = "EngineContent/models/Cone.glb";
                    } else if (nameLower.find("capsule") != std::string::npos) {
                        renderPath = "EngineContent/models/Capsule.glb";
                    } else if (nameLower.find("torus") != std::string::npos) {
                        renderPath = "EngineContent/models/Torus.glb";
                    }
                }
            }

            ENG_CORE_INFO("  Spawning child '{}' with AssetPath='{}' (resolved='{}')", compNode.Name, compNode.AssetPath, renderPath);

            // Cameras and Audio emitters do not have physical mesh renderers in world/reflections
            if (compNode.Type != ComponentType::Camera && compNode.Type != ComponentType::Audio && !renderPath.empty()) {
                auto& mrc = child.AddComponent<MeshRendererComponent>();
                mrc.MeshData = AssetManager::ImportAsset(renderPath);
                
                if (!compNode.MaterialPath.empty()) {
                    mrc.Material = AssetManager::ImportAsset(compNode.MaterialPath);
                } else {
                    mrc.Material = AssetManager::ImportAsset("EngineContent/materials/Default.exmat");
                }

                // Immediate cache assignment for standard primitives so viewport renders them instantly
                if (renderPath.find("Cylinder") != std::string::npos) {
                    mrc.MeshCached = Renderer3D::GetCylinderMesh();
                    mrc.MeshCachedLoaded = true;
                } else if (renderPath.find("Sphere") != std::string::npos) {
                    mrc.MeshCached = Renderer3D::GetSphereMesh();
                    mrc.MeshCachedLoaded = true;
                } else if (renderPath.find("Cube") != std::string::npos) {
                    mrc.MeshCached = Renderer3D::GetCubeMesh();
                    mrc.MeshCachedLoaded = true;
                }
            }

            // Component type-specific runtime initialization
            if (compNode.Type == ComponentType::Camera) {
                if (!child.HasComponent<CameraComponent>()) {
                    auto& camComp = child.AddComponent<CameraComponent>();
                    camComp.Primary = true;
                    camComp.ProjectionType = CameraProjectionType::Perspective;
                    camComp.PerspFOV = glm::radians(65.0f);
                    camComp.PerspNear = 0.1f;
                    camComp.PerspFar = 1000.0f;
                }
            } else if (compNode.Type == ComponentType::Audio) {
                if (!child.HasComponent<AudioSourceComponent>()) {
                    auto& asc = child.AddComponent<AudioSourceComponent>();
                    asc.SoundPath = compNode.AssetPath.empty() ? "EngineContent/Sounds/Footstep.wav" : compNode.AssetPath;
                    asc.Is3D = true;
                    asc.Volume = 0.75f;
                }
            } else if (compNode.Type == ComponentType::LightDirectional) {
                if (!child.HasComponent<DirectionalLightComponent>()) {
                    child.AddComponent<DirectionalLightComponent>();
                }
            } else if (compNode.Type == ComponentType::LightPoint) {
                if (!child.HasComponent<PointLightComponent>()) {
                    child.AddComponent<PointLightComponent>();
                }
            } else if (compNode.Type == ComponentType::LightSpot) {
                if (!child.HasComponent<SpotLightComponent>()) {
                    child.AddComponent<SpotLightComponent>();
                }
            }
            
            compIdToEntity[compNode.Id] = child;
            bc.SpawnedChildren.push_back(child.m_EntityHandle);
        }

        // Parent entities: attach to parent component if specified, otherwise attach to Blueprint root entity
        for (auto& compNode : bpAsset->Components) {
            Entity child = compIdToEntity[compNode.Id];
            if (compNode.ParentId != 0 && compIdToEntity.count(compNode.ParentId)) {
                ParentEntity(child, compIdToEntity[compNode.ParentId]);
            } else {
                ParentEntity(child, entity);
            }
        }

        // If this is a Character Blueprint, ensure character controller, spring arm, GAS and movement script are attached to root entity
        if (bc.BlueprintName == "BP_ThirdPersonCharacter" || (bpAsset && bpAsset->BlueprintName == "BP_ThirdPersonCharacter")) {
            if (!entity.HasComponent<CharacterControllerComponent>()) {
                auto& cc = entity.AddComponent<CharacterControllerComponent>();
                cc.Mass = 75.0f;
                cc.MaxSlopeAngle = glm::radians(45.0f);
            }
            if (!entity.HasComponent<CapsuleColliderComponent>()) {
                auto& cap = entity.AddComponent<CapsuleColliderComponent>();
                cap.Radius = 0.4f;
                cap.Height = 1.8f;
                cap.Offset = { 0.0f, 0.9f, 0.0f };
                cap.Friction = 0.5f;
            }
            if (!entity.HasComponent<CameraSpringArmComponent>()) {
                auto& arm = entity.AddComponent<CameraSpringArmComponent>();
                arm.TargetArmLength = 3.5f;
                arm.SocketOffset = { 0.0f, 1.6f, 0.0f };
                arm.TargetOffset = { 0.0f, 0.0f, 0.0f };
                arm.EnableCameraLag = true;
                arm.CameraLagSpeed = 12.0f;
                arm.DoCollisionTest = true;
                arm.ProbeSize = 0.25f;
            }
            if (!entity.HasComponent<PlayerControllerComponent>()) {
                auto& pctrl = entity.AddComponent<PlayerControllerComponent>();
                pctrl.MoveSpeed = 5.5f;
            }
            if (!entity.HasComponent<AudioSourceComponent>()) {
                auto& asc = entity.AddComponent<AudioSourceComponent>();
                asc.SoundPath = "EngineContent/Sounds/Footstep.wav";
                asc.Is3D = true;
                asc.Volume = 0.75f;
            }
            if (!entity.HasComponent<GameplayTagComponent>()) {
                auto& tags = entity.AddComponent<GameplayTagComponent>();
                tags.AddTag("State.Grounded");
                tags.AddTag("Character.ThirdPerson");
            }
            if (!entity.HasComponent<AttributeSetComponent>()) {
                auto& attrs = entity.AddComponent<AttributeSetComponent>();
                attrs.SetBaseValue("Health", 100.0f);
                attrs.SetBaseValue("Stamina", 100.0f);
                attrs.SetBaseValue("MaxStamina", 100.0f);
                attrs.SetBaseValue("WalkSpeed", 5.5f);
                attrs.SetBaseValue("SprintSpeed", 9.5f);
                attrs.SetBaseValue("JumpForce", 7.5f);
            }
            if (!entity.HasComponent<AbilitySystemComponent>()) {
                entity.AddComponent<AbilitySystemComponent>();
            }
            if (!entity.HasComponent<NativeScriptComponent>()) {
                auto& nsc = entity.AddComponent<NativeScriptComponent>();
                nsc.Bind<ThirdPersonCharacterScript>();
                nsc.ScriptName = "ThirdPersonCharacterScript";
            }
        }

        bc.IsInstanced = true;
    }

    Entity Scene::FindPlayerStart(int playerIndex, const std::string& startTag) {
        entt::entity bestFallback = entt::null;
        int bestFallbackIndex = std::numeric_limits<int>::max();

        auto psView = m_Registry.view<TransformComponent, PlayerStartComponent>();
        for (auto e : psView) {
            const auto& ps = psView.get<PlayerStartComponent>(e);
            if (!ps.Enabled) continue;

            if (!startTag.empty()) {
                if (ps.StartTag == startTag && ps.PlayerIndex == playerIndex) {
                    return Entity{ e, this };
                }
                if (ps.StartTag == startTag && bestFallback == entt::null) {
                    bestFallback = e;
                }
            } else {
                if (ps.PlayerIndex == playerIndex) {
                    return Entity{ e, this };
                }
                if (ps.PlayerIndex < bestFallbackIndex) {
                    bestFallbackIndex = ps.PlayerIndex;
                    bestFallback = e;
                }
            }
        }
        return (bestFallback != entt::null) ? Entity{ bestFallback, this } : Entity{};
    }

    Entity Scene::FindPrimaryPlayerEntity(const std::string& explicitTag) {
        if (!explicitTag.empty()) {
            auto tagView = m_Registry.view<TagComponent, TransformComponent>();
            for (auto e : tagView) {
                if (tagView.get<TagComponent>(e).Tag == explicitTag) {
                    return Entity{ e, this };
                }
            }
            return Entity{};
        }

        // 1. Prefer drivable VehicleComponent
        for (auto e : m_Registry.view<VehicleComponent, TransformComponent>()) {
            return Entity{ e, this };
        }
        // 2. Prefer CharacterControllerComponent (ThirdPerson / FirstPerson)
        for (auto e : m_Registry.view<CharacterControllerComponent, TransformComponent>()) {
            return Entity{ e, this };
        }
        // 3. Fallback to well-known player tags
        auto tagView = m_Registry.view<TagComponent, TransformComponent>();
        for (auto e : tagView) {
            const std::string& t = tagView.get<TagComponent>(e).Tag;
            if (t == "Player" || t == "PlayerCar" || t == "ThirdPersonCharacter" || t == "FirstPersonRig") {
                return Entity{ e, this };
            }
        }
        return Entity{};
    }

    bool Scene::RespawnAtPlayerStart(Entity playerEntity, const std::string& startTag, int playerIndex) {
        if (!playerEntity || !playerEntity.HasComponent<TransformComponent>()) return false;
        Entity psEnt = FindPlayerStart(playerIndex, startTag);
        if (!psEnt || !psEnt.HasComponent<TransformComponent>() || !psEnt.HasComponent<PlayerStartComponent>()) {
            return false;
        }

        const auto& ps = psEnt.GetComponent<PlayerStartComponent>();
        const auto& psTc = psEnt.GetComponent<TransformComponent>();
        auto& pTc = playerEntity.GetComponent<TransformComponent>();

        glm::vec3 targetPos = psTc.Translation + ps.SpawnOffset;
        glm::vec3 targetRot = ps.InheritRotation ? psTc.Rotation : pTc.Rotation;

        auto* physicsWorld = m_Registry.ctx().find<PhysicsWorld>();
        if (physicsWorld && ps.AutoSnapToGround) {
            glm::vec3 rayOrigin = psTc.Translation + glm::vec3(0.0f, 2.5f, 0.0f);
            HitResult hit = physicsWorld->RaycastIgnoring(rayOrigin, glm::vec3(0.0f, -1.0f, 0.0f), 30.0f, static_cast<uint32_t>(playerEntity.GetHandle()));
            if (hit.Hit) {
                targetPos = hit.Position + ps.SpawnOffset;
            }
        }

        if (physicsWorld) {
            physicsWorld->TeleportTransform(static_cast<uint32_t>(playerEntity.GetHandle()), targetPos, targetRot, true);
        } else {
            pTc.Translation = targetPos;
            pTc.Rotation = targetRot;
            pTc.LastCheckedTranslation = targetPos;
            pTc.LastCheckedRotation = targetRot;
            MarkSceneTransformDirty();
        }
        ENG_CORE_INFO("[PlayerStart] Respawned '{}' at ({:.2f}, {:.2f}, {:.2f}).",
            playerEntity.HasComponent<TagComponent>() ? playerEntity.GetComponent<TagComponent>().Tag : "Player",
            targetPos.x, targetPos.y, targetPos.z);
        return true;
    }

    void Scene::OnRuntimeStart() {
        VehicleAISystem::ClearCache();
        if (!VFS::GetActiveProjectRoot().empty()) {
            AudioMixer::Get().LoadUserSettings();
        }
        m_Impl->m_IsUpdating = true;
        m_Impl->m_Accumulator = 0.0f;
        m_Impl->m_HasRuntimeStepped = false;
        m_Impl->m_ScreenMessages.clear();
        RebuildPrefabInstances();
        auto uiView = m_Registry.view<UIComponent>();
        for (auto e : uiView) {
            auto& ui = uiView.get<UIComponent>(e);
            Ref<IGUIWidget> widget = nullptr;

            if (!ui.AssetPath.empty()) {
                widget = UIEngine::CreateWidgetFromFile(ui.AssetPath);
            }
            if (!widget && !ui.SerializedUI.empty()) { 
                widget = UIEngine::CreateWidgetFromJSON(ui.SerializedUI); 
            }

            if (widget) { 
                m_Impl->m_ActiveUIWidgets[e] = widget; 
                 ui.RootWidget = (void*)widget->GetUIWidget().get(); 
                 ui.IGUIRoot = widget;
            } 
        }

        // Apply UE5-style PlayerStart placement BEFORE PhysicsWorld creates rigidbodies
        struct PendingPlayerSnap {
            entt::entity Player = entt::null;
            entt::entity Start = entt::null;
            glm::vec3 TargetRotation = glm::vec3(0.0f);
        };
        std::vector<PendingPlayerSnap> pendingGroundSnaps;
        {
            std::vector<std::pair<int, entt::entity>> activeStarts;
            auto psView = m_Registry.view<TransformComponent, PlayerStartComponent>();
            for (auto psEnt : psView) {
                const auto& ps = psView.get<PlayerStartComponent>(psEnt);
                if (ps.Enabled && ps.SpawnOnPlay) {
                    activeStarts.emplace_back(ps.PlayerIndex, psEnt);
                }
            }
            std::sort(activeStarts.begin(), activeStarts.end(), [](const auto& a, const auto& b) {
                return a.first < b.first;
            });

            std::unordered_set<uint32_t> placedPlayers;
            for (const auto& [idx, psEnt] : activeStarts) {
                const auto& ps = m_Registry.get<PlayerStartComponent>(psEnt);
                const auto& psTc = m_Registry.get<TransformComponent>(psEnt);
                Entity player = FindPrimaryPlayerEntity(ps.TargetEntityTag);
                if (!player) continue;
                uint32_t pid = static_cast<uint32_t>(player.GetHandle());
                if (placedPlayers.count(pid)) continue;
                placedPlayers.insert(pid);

                auto& pTc = player.GetComponent<TransformComponent>();
                pTc.Translation = psTc.Translation + ps.SpawnOffset;
                if (ps.InheritRotation) {
                    pTc.Rotation = psTc.Rotation;
                }
                pTc.LastCheckedTranslation = pTc.Translation;
                pTc.LastCheckedRotation = pTc.Rotation;
                MarkSceneTransformDirty();

                if (ps.AutoSnapToGround) {
                    pendingGroundSnaps.push_back({ player.GetHandle(), psEnt, pTc.Rotation });
                }
                ENG_CORE_INFO("[PlayerStart] Placed '{}' at ({:.2f}, {:.2f}, {:.2f}) from PlayerStart (index={}, tag='{}').",
                    player.HasComponent<TagComponent>() ? player.GetComponent<TagComponent>().Tag : "Player",
                    pTc.Translation.x, pTc.Translation.y, pTc.Translation.z, ps.PlayerIndex, ps.StartTag);
            }
        }

        auto& physicsWorld = m_Registry.ctx().emplace<PhysicsWorld>(this);
        physicsWorld.OnRuntimeStart();

        // Post-physics AutoSnapToGround raycast so players land flush on track/terrain with zero drop or clip
        for (const auto& snap : pendingGroundSnaps) {
            if (!m_Registry.valid(snap.Player) || !m_Registry.valid(snap.Start)) continue;
            const auto& ps = m_Registry.get<PlayerStartComponent>(snap.Start);
            const auto& psTc = m_Registry.get<TransformComponent>(snap.Start);
            glm::vec3 rayOrigin = psTc.Translation + glm::vec3(0.0f, 2.5f, 0.0f);
            HitResult hit = physicsWorld.RaycastIgnoring(rayOrigin, glm::vec3(0.0f, -1.0f, 0.0f), 30.0f, static_cast<uint32_t>(snap.Player));
            if (hit.Hit) {
                glm::vec3 groundedPos = hit.Position + ps.SpawnOffset;
                physicsWorld.TeleportTransform(static_cast<uint32_t>(snap.Player), groundedPos, snap.TargetRotation, true);
                ENG_CORE_INFO("[PlayerStart] AutoSnapToGround snapped player to ({:.2f}, {:.2f}, {:.2f}).",
                    groundedPos.x, groundedPos.y, groundedPos.z);
            }
        }

        // Register native 3D Sound Attenuation & Occlusion system in the parallel scheduler batch
        bool hasAudioSystem = false;
        for (const auto& sys : m_Impl->m_Systems) {
            if (sys.Name == "Engine::AudioOcclusionSystem") {
                hasAudioSystem = true;
                break;
            }
        }
        if (!hasAudioSystem) {
            AddTypedSystem<Read<TransformComponent, AudioListenerComponent, PhysicsWorld>, Write<AudioSourceComponent>>(
                [this](entt::registry& reg) {
                    auto emitters = reg.view<TransformComponent, AudioSourceComponent>();
                    auto listeners = reg.view<TransformComponent, AudioListenerComponent>();
                    auto* physics = reg.ctx().find<PhysicsWorld>();

                    glm::vec3 listenerPos = { 0.0f, 0.0f, 0.0f };
                    bool hasListener = false;
                    entt::entity listenerEnt = entt::null;

                    for (auto [ent, transform, listener] : listeners.each()) {
                        if (listener.IsActive) {
                            listenerPos = transform.Translation;
                            listenerEnt = ent;
                            hasListener = true;
                            break;
                        }
                    }

                    for (auto [ent, transform, source] : emitters.each()) {
                        if (!source.IsPlaying || source.IsPaused || source.Mute) {
                            source.CurrentVolume = 0.0f;
                            continue;
                        }

                        if (!source.Is3D || !hasListener) {
                            source.CurrentVolume = AudioMixer::Get().ComputeSourceGain(this, static_cast<uint32_t>(ent), source);
                            source.OcclusionFactor = 0.0f;
                            continue;
                        }

                        float dist = glm::distance(transform.Translation, listenerPos);
                        float attenuation = 1.0f;
                        if (dist > source.MinDistance) {
                            if (dist >= source.MaxDistance) {
                                attenuation = 0.0f;
                            } else {
                                attenuation = std::max(0.0f, 1.0f - (dist - source.MinDistance) / (source.MaxDistance - source.MinDistance));
                            }
                        }

                        float occlusion = 0.0f;
                        glm::vec3 dir = listenerPos - transform.Translation;
                        if (physics && dist > 0.001f) {
                            glm::vec3 normDir = dir / dist;
                            HitResult hit = physics->Raycast(transform.Translation, normDir, dist);
                            if (hit.Hit) {
                                if (hit.EntityID != (uint32_t)ent && hit.EntityID != (uint32_t)listenerEnt) {
                                    occlusion = 0.6f;
                                }
                            }
                        }

                        source.CurrentVolume = AudioMixer::Get().ComputeSourceGain(this, static_cast<uint32_t>(ent), source, attenuation, occlusion);
                        source.OcclusionFactor = occlusion;
                    }
                }
            ).Named("Engine::AudioOcclusionSystem");
        }

        // Pre-warm EnTT component storage pools before parallel DAG dispatch
        (void)m_Registry.storage<TransformComponent>();
        (void)m_Registry.storage<VelocityComponent>();
        (void)m_Registry.storage<CrowdAgentComponent>();
        (void)m_Registry.storage<AudioSourceComponent>();
        (void)m_Registry.storage<AudioListenerComponent>();

        // Register ORCA Crowd Simulation system in the parallel ECS DAG
        bool hasCrowdSystem = false;
        for (const auto& sys : m_Impl->m_Systems) {
            if (sys.Name == "Engine::CrowdSimulationSystem") {
                hasCrowdSystem = true;
                break;
            }
        }
        if (!hasCrowdSystem) {
            AddTypedSystem<Read<TimeResource>, Write<TransformComponent, VelocityComponent, CrowdAgentComponent>>(
                [this](entt::registry& reg) {
                    const auto* time = reg.ctx().find<TimeResource>();
                    float dt = time ? time->DeltaTime : 0.0f;
                    CrowdSimulationSystem::Get().Update(this, dt);
                }
            ).Named("Engine::CrowdSimulationSystem");
        }

        // Blueprint components (do not overwrite an existing C++/Lua NativeScriptComponent binding)
        m_Registry.view<BlueprintComponent>().each([this](auto entity, auto& bc) {
            if (bc.BlueprintAsset) {
                auto& nsc = m_Registry.get_or_emplace<NativeScriptComponent>(entity);
                if (!nsc.InstantiateScript && nsc.ScriptName.empty()) {
                    nsc.ScriptName = "Blueprint:" + std::to_string(bc.BlueprintAsset);
                }
            }
        });

        // Native scripts
        m_Registry.view<NativeScriptComponent>().each([this](auto entity, auto& nsc) {
            if (!nsc.Instance && nsc.InstantiateScript) {
                nsc.Instance = nsc.InstantiateScript();
            } else if (!nsc.Instance && !nsc.ScriptName.empty()) {
                nsc.Instance = ScriptEngine::CreateScript(nsc.ScriptName);
            }
            if (nsc.Instance) {
                nsc.Instance->m_Entity = { entity, this };
                const bool resolvedTickWhenPaused = nsc.TickWhenPaused || nsc.Instance->IsTickWhenPaused();
                nsc.TickWhenPaused = resolvedTickWhenPaused;
                nsc.Instance->m_TickWhenPaused = resolvedTickWhenPaused;
                for (auto& [name, val] : nsc.StoredVariables) {
                    for (auto& var : nsc.Instance->GetReflectedVariables()) {
                        if (var.Name == name) {
                            if (var.Type == ReflectableType::Float && val.type() == typeid(float)) *(float*)var.Data = std::any_cast<float>(val);
                            else if (var.Type == ReflectableType::Int && val.type() == typeid(int)) *(int*)var.Data = std::any_cast<int>(val);
                            else if (var.Type == ReflectableType::Bool && val.type() == typeid(bool)) *(bool*)var.Data = std::any_cast<bool>(val);
                            else if (var.Type == ReflectableType::Vec3 && val.type() == typeid(glm::vec3)) *(glm::vec3*)var.Data = std::any_cast<glm::vec3>(val);
                            else if (var.Type == ReflectableType::Vec4 && val.type() == typeid(glm::vec4)) *(glm::vec4*)var.Data = std::any_cast<glm::vec4>(val);
                        }
                    }
                }
                nsc.Instance->OnCreate();
                if (nsc.Enabled) {
                    nsc.Instance->m_Enabled = true;
                    nsc.Instance->OnEnable();
                } else {
                    nsc.Instance->m_Enabled = false;
                }
            }
        });

        // Wire up Godot-style visual signal connections!
        m_Registry.view<SignalConnectionComponent>().each([this](auto entity, auto& scc) {
            for (auto& conn : scc.Connections) {
                if (m_Registry.all_of<NativeScriptComponent>(entity)) {
                    auto& srcNsc = m_Registry.get<NativeScriptComponent>(entity);
                    if (srcNsc.Instance) {
                        for (const auto& del : srcNsc.Instance->GetReflectedDelegates()) {
                            if (del.Name == conn.SignalName) {
                                if (m_Registry.all_of<NativeScriptComponent>(conn.TargetEntity)) {
                                    auto& dstNsc = m_Registry.get<NativeScriptComponent>(conn.TargetEntity);
                                    if (dstNsc.Instance) {
                                        for (const auto& method : dstNsc.Instance->GetReflectedMethods()) {
                                            if (method.Name == conn.TargetMethodName) {
                                                conn.Handle = del.ConnectStub(method.Callback);
                                                break;
                                            }
                                        }
                                    }
                                }
                                break;
                            }
                        }
                    }
                }
            }
        });

        m_Impl->m_IsUpdating = false;
        for (auto entityHandle : m_Impl->m_EntitiesToDestroy) {
            if (m_Registry.valid(entityHandle)) {
                DestroyEntity({ entityHandle, this });
            }
        }
        m_Impl->m_EntitiesToDestroy.clear();
    }

    void Scene::OnRuntimeStop() {
        AudioMixer::Get().ClearSceneFades(this);
        m_Impl->m_IsUpdating = false;
        m_Impl->m_Paused = false;
        m_Impl->m_Accumulator = 0.0f;
        m_Impl->m_HasRuntimeStepped = false;
        m_Impl->m_EntitiesToDestroy.clear();
        m_Impl->m_ScreenMessages.clear();
        auto uiView = m_Registry.view<UIComponent>(); 
        for (auto e : uiView) { 
            auto& ui = uiView.get<UIComponent>(e); 
            ui.RootWidget = nullptr; 
            ui.IGUIRoot = nullptr;
        }
        m_Impl->m_ActiveUIWidgets.clear(); 
        
        if (m_Registry.ctx().contains<PhysicsWorld>()) {
            m_Registry.ctx().get<PhysicsWorld>().OnRuntimeStop();
            m_Registry.ctx().erase<PhysicsWorld>();
        }

        m_Impl->m_Systems.clear();
        m_Impl->m_ParallelBatches.clear();
        m_Impl->m_SystemsDirty = true;

        m_Registry.view<NativeScriptComponent>().each([this](auto entity, auto& nsc) {
            if (nsc.Instance) {
                if (nsc.Instance->IsEnabled()) {
                    nsc.Instance->OnDisable();
                }
                nsc.Instance->OnDestroy();
                if (nsc.DestroyScript) {
                    nsc.DestroyScript(&nsc);
                } else {
                    delete nsc.Instance;
                    nsc.Instance = nullptr;
                }
            }
        });
    }

    void Scene::AddScreenMessage(const std::string& key, float timeToDisplay, const glm::vec4& color, const std::string& message) {
        if (key != "None" && !key.empty()) {
            for (auto& msg : m_Impl->m_ScreenMessages) {
                if (msg.Key == key) {
                    msg.Text = message;
                    msg.TimeRemaining = timeToDisplay;
                    msg.Color = color;
                    return;
                }
            }
        }
        m_Impl->m_ScreenMessages.push_back({ key, message, color, timeToDisplay });
    }

    float Scene::GetInterpolationAlpha() const {
        if (!m_Impl->m_HasRuntimeStepped) {
            return 1.0f;
        }
        if (Service<SceneManager>::IsRegistered()) {
            if (Service<SceneManager>::Get().GetState() != SceneState::Play) {
                return 1.0f;
            }
        }
        constexpr float fixedTimeStep = 1.0f / 60.0f;
        return glm::clamp(m_Impl->m_Accumulator / fixedTimeStep, 0.0f, 1.0f);
    }

    void Scene::SetPaused(bool paused) {
        if (m_Impl->m_Paused == paused) return;
        m_Impl->m_Paused = paused;
        if (paused) {
            m_Impl->m_Accumulator = 0.0f;
        }
        AudioMixer::Get().SetScenePaused(this, paused);
    }

    bool Scene::IsPaused() const {
        return m_Impl->m_Paused;
    }

    void Scene::UpdateRuntime(float deltaTime) {
        ENG_PROFILE_FUNCTION();
        if (!std::isfinite(deltaTime) || deltaTime < 0.0f) {
            deltaTime = 0.0f;
        }
        m_Impl->m_HasRuntimeStepped = true;
        m_Impl->m_LastDeltaTime = deltaTime;

        if (m_Impl->m_Paused) {
            // While paused, freeze physics, timers, and gameplay systems while keeping
            // TickWhenPaused scripts (e.g. Pause/UI controllers), cameras, and UI modals responsive.
            m_Impl->UpdateScripts(deltaTime);
            AudioMixer::Get().Tick(this, deltaTime);
            PrecomputeWorldTransforms();
            PrecomputeRenderTransforms(0.0f);
            m_Impl->m_HasPrimaryCamera = UpdateCameras();
            UIEngine::Update(this, deltaTime);
            if (auto* tracker = m_Registry.ctx().find<ChangeTracker>()) {
                tracker->Clear();
            }
            if (auto* eventReg = m_Registry.ctx().find<EventRegistry>()) {
                eventReg->UpdateAll();
            }
            return;
        }

        m_Impl->m_Accumulator += deltaTime;
        constexpr float fixedTimeStep = 1.0f / 60.0f;
        
        if (m_Impl->m_AllowSpiralOfDeathClamp && m_Impl->m_Accumulator > fixedTimeStep * 5.0f) {
            ENG_CORE_WARN("Time accumulator overflow ({:.4f}s). Capping to prevent spiral of death.", m_Impl->m_Accumulator);
            m_Impl->m_Accumulator = fixedTimeStep; // Force clamp to 1 step
        }

        int steps = 0;
        while (m_Impl->m_Accumulator >= fixedTimeStep && steps < 20) {
            m_Registry.view<TransformComponent>().each([](auto entity, auto& tc) {
                if (!tc.HasMovedSincePrevFrame() && tc.Initialized && !tc.IsLocalDirty() && !tc.FirstFrame) {
                    return;
                }
                tc.PrevTranslation = tc.Translation;
                tc.PrevRotation = tc.Rotation;
                tc.PrevScale = tc.Scale;
                tc.PrevOrientation = tc.GetOrientation();
                tc.PrevTransform = tc.IsLocalDirty() ? tc.GetTransform() : tc.CachedLocalTransform;
                tc.FirstFrame = false;
            });

            m_Impl->ExecuteFixedUpdateStep(fixedTimeStep);

            m_Impl->m_Accumulator -= fixedTimeStep;
            steps++;
        }

        UpdateSkyTransitions(deltaTime);
        // Sort systems if dirty (topological dependency ordering!)
        if (m_Impl->m_SystemsDirty) {
            m_Impl->SortSystemsTopologically();
            m_Impl->ScheduleParallelSystems();
            m_Impl->CompileTaskGraphDependencies();
            m_Impl->m_SystemsDirty = false;
        }

        // Update the global TimeResource inside EnTT context registry
        m_Registry.ctx().insert_or_assign<TimeResource>(TimeResource{ deltaTime });

        // Tick the scene's TimerManager
        m_Registry.ctx().get<TimerManager>().Tick(deltaTime);

        // Execute parallel system batches (Bevy-Style concurrent execution!)
        if (TaskScheduler::Get().GetActiveWorkerCount() == 0) {
            for (const auto& batch : m_Impl->m_ParallelBatches) {
                for (size_t sysIdx : batch.SystemIndices) {
                    auto& sys = m_Impl->m_Systems[sysIdx];
                    bool shouldRun = true;
                    for (auto& cond : sys.RunConditions) {
                        if (cond && !cond(m_Registry)) {
                            shouldRun = false;
                            break;
                        }
                    }
                    if (shouldRun && sys.SystemFunc) {
                        sys.SystemFunc(m_Registry);
                    }
                }
            }
        } else {
            size_t sysCount = m_Impl->m_Systems.size();
            m_Impl->m_SystemTaskIds.assign(sysCount, 0);
            m_Impl->m_HasDependents.assign(sysCount, 0);
            m_Impl->m_LeafTaskIds.clear();

            for (size_t i = 0; i < sysCount; ++i) {
                auto& sys = m_Impl->m_Systems[i];
                bool shouldRun = true;
                for (auto& cond : sys.RunConditions) {
                    if (cond && !cond(m_Registry)) {
                        shouldRun = false;
                        break;
                    }
                }

                if (!shouldRun) continue;

                // Populate direct dependencies using pre-compiled predecessor indices
                m_Impl->m_DirectDependencies.clear();
                for (size_t predIdx : sys.PredecessorIndices) {
                    uint64_t predTaskId = m_Impl->m_SystemTaskIds[predIdx];
                    if (predTaskId != 0) {
                        m_Impl->m_DirectDependencies.push_back(predTaskId);
                        m_Impl->m_HasDependents[predIdx] = 1;
                    }
                }

                TaskId id = TaskScheduler::Get().Enqueue([this, i]() {
                    m_Impl->m_Systems[i].SystemFunc(m_Registry);
                }, TaskPriority::Normal, nullptr, m_Impl->m_DirectDependencies);
                
                m_Impl->m_SystemTaskIds[i] = id;
            }

            // Collect all leaf tasks (tasks that have no dependents) to block on
            for (size_t i = 0; i < sysCount; ++i) {
                if (m_Impl->m_SystemTaskIds[i] != 0 && !m_Impl->m_HasDependents[i]) {
                    m_Impl->m_LeafTaskIds.push_back(m_Impl->m_SystemTaskIds[i]);
                }
            }

            if (!m_Impl->m_LeafTaskIds.empty()) {
                auto finalBarrier = TaskScheduler::Get().EnqueueWithResult<bool>([]() {
                    return true;
                }, TaskPriority::Normal, m_Impl->m_LeafTaskIds);
                finalBarrier.get(); // Block ONLY ONCE for the entire fine-grained DAG!
            }
        }

        for (auto it = m_Impl->m_ScreenMessages.begin(); it != m_Impl->m_ScreenMessages.end(); ) {
            it->TimeRemaining -= deltaTime;
            if (it->TimeRemaining <= 0.0f) it = m_Impl->m_ScreenMessages.erase(it);
            else ++it;
        }

        if (m_Impl->m_ShakeTimeRemaining > 0.0f) {
            m_Impl->m_ShakeElapsed += deltaTime;
            m_Impl->m_ShakeTimeRemaining = std::max(0.0f, m_Impl->m_ShakeTimeRemaining - deltaTime);
            if (m_Impl->m_ShakeTimeRemaining <= 0.0f) {
                m_Impl->m_ShakeIntensity = 0.0f;
            }
        }

        {
            std::vector<entt::entity> expiredVfx;
            m_Registry.view<TransientVFXComponent>().each([&](entt::entity e, TransientVFXComponent& vfx) {
                vfx.TimeRemaining -= deltaTime;
                if (vfx.TimeRemaining <= 0.0f) {
                    expiredVfx.push_back(e);
                }
            });
            for (entt::entity e : expiredVfx) {
                if (m_Registry.valid(e)) {
                    DestroyEntity({ e, this });
                }
            }
        }

        std::vector<entt::entity> blueprintsToRebuild;
        m_Registry.view<BlueprintComponent>().each([&](auto entity, auto& bc) {
            if (bc.BlueprintAsset && !bc.IsInstanced) {
                blueprintsToRebuild.push_back(entity);
            }
        });
        for (entt::entity entity : blueprintsToRebuild) {
            if (m_Registry.valid(entity)) {
                RebuildBlueprintInstances(Entity(entity, this));
            }
        }

        m_Registry.view<PrefabComponent>().each([this](auto entity, auto& pfc) {
            if (!pfc.IsSynchronized && !pfc.PrefabPath.empty()) {
                PrefabManager::SyncPrefabInstance(Entity(entity, this));
            }
        });

        // Tick timed runtime hit-flash parameters before scripts trigger new flashes
        if (deltaTime > 0.0f) {
            m_Registry.view<MeshRendererComponent>().each([deltaTime](auto entity, auto& mrc) {
                if (mrc.HitFlashTimer <= 0.0f) return;
                mrc.HitFlashTimer = std::max(0.0f, mrc.HitFlashTimer - deltaTime);
                float nextAmount = 0.0f;
                if (mrc.HitFlashTimer > 0.0f && mrc.HitFlashDuration > 1e-5f) {
                    float t = mrc.HitFlashTimer / mrc.HitFlashDuration;
                    nextAmount = mrc.HitFlashPeakAmount * t;
                }
                if (mrc.MaterialCached) {
                    mrc.MaterialCached->SetScalar("HitFlashAmount", nextAmount);
                }
            });
            m_Registry.view<SkeletalMeshComponent>().each([deltaTime](auto /*entity*/, auto& sm) {
                if (sm.HitFlashTimer <= 0.0f) return;
                sm.HitFlashTimer = std::max(0.0f, sm.HitFlashTimer - deltaTime);
            });
        }

        m_Impl->UpdateScripts(deltaTime);

        // Update Skeletal Animations & Socket Transforms in parallel via TaskScheduler,
        // then flush AnimNotifies deterministically on the main thread
        m_Impl->UpdateAnimationsAndSockets(deltaTime, true);

        // Refresh world transform cache on main thread before parallel FootIK / Rendering passes
        PrecomputeWorldTransforms();

        // Foot IK (Stairs, Slopes, and Terrain Adaptation - parallelized across characters)
        FootIKSystem::Update(this, deltaTime);

        // Bone / Socket attachments (weapons, shields, props) follow final IK-adjusted pose
        UpdateSocketAttachments();

        // Frame-Accurate Combat & Hitbox/Hurtbox Swept Traces
        CombatSystem::Update(this, deltaTime);

        PrecomputeRenderTransforms(GetInterpolationAlpha());

        UpdateCameraSpringArms(deltaTime);

        m_Impl->m_HasPrimaryCamera = UpdateCameras();

        // Update audio fades & UI (data bindings, layout, animations)
        AudioMixer::Get().Tick(this, deltaTime);
        UIEngine::Update(this, deltaTime);

        // Clear change tracker sets at the end of the frame
        if (auto* tracker = m_Registry.ctx().find<ChangeTracker>()) {
            tracker->Clear();
        }

        // Update all event buffers at the end of the frame
        if (auto* eventReg = m_Registry.ctx().find<EventRegistry>()) {
            eventReg->UpdateAll();
        }
    }

    void Scene::Impl::ExecuteFixedUpdateStep(float fixedTimeStep) {
        bool wasUpdating = m_IsUpdating;
        m_IsUpdating = true;

        // Dispatch OnFixedUpdate to Native Scripts
        Owner->m_Registry.view<NativeScriptComponent>().each([fixedTimeStep](auto entity, auto& nsc) {
            if (nsc.Instance && nsc.Instance->IsEnabled()) {
                nsc.Instance->OnFixedUpdate(fixedTimeStep);
            }
        });

        // Tick AI Behavior Trees during fixed update
        Owner->m_Registry.view<BehaviorTreeComponent>().each([this, fixedTimeStep](auto entity, auto& btc) {
            btc.ActiveNodesThisFrame.clear();
            if (btc.Root) {
                Entity ent(entity, Owner);
                btc.Root->Tick(ent, fixedTimeStep);
            }
        });

        // Step Physics World directly with fixed timestep (no secondary accumulator!)
        if (Owner->m_Registry.ctx().contains<PhysicsWorld>()) {
            Owner->m_Registry.ctx().get<PhysicsWorld>().Step(fixedTimeStep);
        }

        m_IsUpdating = wasUpdating;
        if (!m_IsUpdating) {
            for (auto entityHandle : m_EntitiesToDestroy) {
                if (Owner->m_Registry.valid(entityHandle)) {
                    Owner->DestroyEntity({ entityHandle, Owner });
                }
            }
            m_EntitiesToDestroy.clear();
        }
    }

    void Scene::RenderRuntime() {
        if (!Service<RenderPipeline>::IsRegistered()) return;
        if (m_Impl->m_HasPrimaryCamera) {
            RenderScene(m_Impl->m_ViewMatrix, m_Impl->m_ProjectionMatrix, m_Impl->m_ProjectionMatrix);
        }
    }

    void Scene::OnUpdateRuntime(float deltaTime) {
        UpdateRuntime(deltaTime);
        // Open-World Cell Streaming & HLOD transition around primary camera (zero cost if no WorldStreamingVolumeComponent)
        if (!m_Registry.view<WorldStreamingVolumeComponent>().empty()) {
            glm::vec3 camPos(0.0f);
            auto camView = m_Registry.view<TransformComponent, CameraComponent>();
            for (auto cEnt : camView) {
                if (camView.get<CameraComponent>(cEnt).Primary) {
                    camPos = glm::vec3(GetWorldTransform(cEnt)[3]);
                    break;
                }
            }
            WorldStreamingSystem::Update(this, camPos);
        }
        RenderRuntime();
    }

    void Scene::OnUpdateEditor(float deltaTime, const glm::mat4& viewMatrix, const glm::mat4& projectionMatrix) {
        if (!std::isfinite(deltaTime) || deltaTime < 0.0f) {
            deltaTime = 0.0f;
        }
        UpdateSkyTransitions(deltaTime);
        m_Impl->UpdateAnimationsAndSockets(deltaTime, false);
        m_Registry.view<TransformComponent>().each([](auto entity, auto& tc) {
            if (!tc.HasMovedSincePrevFrame() && tc.Initialized && !tc.IsLocalDirty()) {
                return;
            }
            tc.PrevTransform = tc.IsLocalDirty() ? tc.GetTransform() : tc.CachedLocalTransform;
            tc.PrevTranslation = tc.Translation;
            tc.PrevRotation = tc.Rotation;
            tc.PrevScale = tc.Scale;
            tc.PrevOrientation = tc.GetOrientation();
        });
        std::vector<entt::entity> blueprintsToRebuild;
        m_Registry.view<BlueprintComponent>().each([&](auto entity, auto& bc) {
            if (bc.BlueprintAsset && !bc.IsInstanced) {
                blueprintsToRebuild.push_back(entity);
            }
        });
        for (entt::entity entity : blueprintsToRebuild) {
            if (m_Registry.valid(entity)) {
                RebuildBlueprintInstances(Entity(entity, this));
            }
        }

        m_Registry.view<PrefabComponent>().each([this](auto entity, auto& pfc) {
            if (!pfc.IsSynchronized && !pfc.PrefabPath.empty()) {
                PrefabManager::SyncPrefabInstance(Entity(entity, this));
            }
        });
        m_Impl->UpdateAnimationsAndSockets(deltaTime, false);
        PrecomputeWorldTransforms();
        FootIKSystem::Update(this, deltaTime);
        UpdateSocketAttachments();
        RenderScene(viewMatrix, projectionMatrix, projectionMatrix); 
    }

    void Scene::UpdateSocketAttachments() {
        auto view = m_Registry.view<SocketAttachmentComponent, TransformComponent>();
        if (view.begin() == view.end()) return;

        auto stripPrefix = [](const std::string& s) -> std::string {
            size_t cut = 0;
            size_t c = s.rfind(':');
            if (c != std::string::npos && c + 1 < s.size()) cut = std::max(cut, c + 1);
            size_t p = s.rfind('|');
            if (p != std::string::npos && p + 1 < s.size()) cut = std::max(cut, p + 1);
            return (cut > 0) ? s.substr(cut) : s;
        };

        auto resolveSocketMat = [&](AnimatorComponent& anim, const std::string& boneName, glm::mat4& outMat) -> bool {
            if (!anim.RuntimeAnimator) return false;
            if (anim.RuntimeAnimator->GetSocketTransform(boneName, outMat)) return true;
            // Friendly fallback: match "RightHand" <-> "mixamorig:RightHand"
            const std::string targetNorm = stripPrefix(boneName);
            std::vector<std::string> allBones;
            anim.RuntimeAnimator->GetAllBoneNames(allBones);
            for (const auto& b : allBones) {
                if (stripPrefix(b) == targetNorm) {
                    return anim.RuntimeAnimator->GetSocketTransform(b, outMat);
                }
            }
            return false;
        };

        for (auto e : view) {
            auto& sa = view.get<SocketAttachmentComponent>(e);
            if (!sa.Enabled || sa.BoneName.empty()) continue;

            entt::entity target = entt::null;
            if (sa.TargetEntityUUID != 0) {
                Entity found = FindEntityByUUID(UUID(sa.TargetEntityUUID));
                if (found) target = static_cast<entt::entity>(found);
            } else if (m_Registry.all_of<RelationshipComponent>(e)) {
                auto& rel = m_Registry.get<RelationshipComponent>(e);
                if (rel.Parent != entt::null && m_Registry.valid(rel.Parent)) {
                    target = rel.Parent;
                }
            }
            if (target == entt::null || target == e || !m_Registry.valid(target)) continue;
            if (!m_Registry.all_of<AnimatorComponent, TransformComponent>(target)) continue;

            auto& targetAnim = m_Registry.get<AnimatorComponent>(target);
            glm::mat4 boneLocalMat(1.0f);
            if (!resolveSocketMat(targetAnim, sa.BoneName, boneLocalMat)) continue;

            glm::mat4 targetWorld = GetWorldTransform(target);
            glm::mat4 socketWorld = targetWorld * boneLocalMat;

            if (!sa.InheritScale) {
                glm::vec3 x = glm::vec3(socketWorld[0]);
                glm::vec3 y = glm::vec3(socketWorld[1]);
                glm::vec3 z = glm::vec3(socketWorld[2]);
                float lx = glm::length(x), ly = glm::length(y), lz = glm::length(z);
                if (lx > 1e-5f) socketWorld[0] = glm::vec4(x / lx, 0.0f);
                if (ly > 1e-5f) socketWorld[1] = glm::vec4(y / ly, 0.0f);
                if (lz > 1e-5f) socketWorld[2] = glm::vec4(z / lz, 0.0f);
            }

            glm::mat4 offsetMat = glm::translate(glm::mat4(1.0f), sa.LocationOffset) *
                                  glm::mat4_cast(glm::quat(glm::radians(sa.RotationOffset))) *
                                  glm::scale(glm::mat4(1.0f), sa.ScaleOffset);
            glm::mat4 finalWorld = socketWorld * offsetMat;

            auto& tc = view.get<TransformComponent>(e);
            glm::vec3 c0 = glm::vec3(finalWorld[0]);
            glm::vec3 c1 = glm::vec3(finalWorld[1]);
            glm::vec3 c2 = glm::vec3(finalWorld[2]);
            glm::vec3 scale(glm::length(c0), glm::length(c1), glm::length(c2));
            glm::mat3 rotMat(1.0f);
            if (scale.x > 1e-5f) rotMat[0] = c0 / scale.x;
            if (scale.y > 1e-5f) rotMat[1] = c1 / scale.y;
            if (scale.z > 1e-5f) rotMat[2] = c2 / scale.z;
            tc.Translation = glm::vec3(finalWorld[3]);
            tc.Rotation = glm::eulerAngles(glm::quat_cast(rotMat));
            tc.Scale = scale;
            tc.CachedWorldTransform = finalWorld;
            tc.IsWorldDirty = false;
            tc.DirtyTick++;
        }
    }

    void Scene::PrecomputeWorldTransforms() {
        auto view = m_Registry.view<TransformComponent>();
        // Pass 1: propagate any direct local edits down the parent-child dirty tree
        for (auto entity : view) {
            if (view.get<TransformComponent>(entity).IsLocalDirty()) {
                MarkTransformDirty(entity);
            }
        }
        // Pass 2: recompute CachedWorldTransform only for dirty entities
        for (auto entity : view) {
            if (view.get<TransformComponent>(entity).IsWorldDirty) {
                (void)GetWorldTransform(entity);
            }
        }
    }

    glm::mat4 Scene::Impl::ResolveRenderTransformMemoized(entt::entity entity, float alpha, uint64_t frameId, bool& outInterpolated) {
        if (!Owner->m_Registry.valid(entity)) {
            outInterpolated = false;
            return glm::mat4(1.0f);
        }
        auto* pTc = Owner->m_Registry.try_get<TransformComponent>(entity);
        if (!pTc) {
            outInterpolated = false;
            return glm::mat4(1.0f);
        }
        auto& tc = *pTc;
        if (tc.CachedRenderFrame == frameId) {
            outInterpolated = tc.CachedRenderInterpolated;
            return tc.CachedRenderTransform;
        }

        static thread_local uint32_t s_RenderResolveDepth = 0;
        if (s_RenderResolveDepth >= 128) {
            outInterpolated = false;
            tc.CachedRenderTransform = tc.CachedWorldTransform;
            tc.CachedRenderInterpolated = false;
            tc.CachedRenderFrame = frameId;
            return tc.CachedRenderTransform;
        }
        struct DepthGuard {
            uint32_t& Depth;
            DepthGuard(uint32_t& d) : Depth(d) { ++Depth; }
            ~DepthGuard() { --Depth; }
        } guard(s_RenderResolveDepth);

        bool parentInterpolated = false;
        glm::mat4 parentRender(1.0f);
        bool hasParent = false;
        if (Owner->m_Registry.all_of<RelationshipComponent>(entity)) {
            entt::entity parent = Owner->m_Registry.get<RelationshipComponent>(entity).Parent;
            if (parent != entt::null && parent != entity && Owner->m_Registry.valid(parent)) {
                hasParent = true;
                parentRender = ResolveRenderTransformMemoized(parent, alpha, frameId, parentInterpolated);
            }
        }

        if (!parentInterpolated && !tc.HasMovedSincePrevFrame()) {
            tc.CachedRenderTransform = tc.CachedWorldTransform;
            tc.CachedRenderInterpolated = false;
        } else {
            glm::mat4 local = tc.HasMovedSincePrevFrame() ? tc.GetInterpolatedTransform(alpha) : tc.CachedLocalTransform;
            tc.CachedRenderTransform = hasParent ? (parentRender * local) : local;
            tc.CachedRenderInterpolated = true;
        }
        tc.CachedRenderFrame = frameId;
        outInterpolated = tc.CachedRenderInterpolated;
        return tc.CachedRenderTransform;
    }

    void Scene::PrecomputeRenderTransforms(float alpha) {
        PrecomputeWorldTransforms();
        ++m_Impl->m_RenderTransformFrameCounter;
        const uint64_t frameId = m_Impl->m_RenderTransformFrameCounter;
        auto view = m_Registry.view<TransformComponent>();

        if (alpha >= 0.9999f) {
            for (auto entity : view) {
                auto& tc = view.get<TransformComponent>(entity);
                tc.CachedRenderTransform = tc.CachedWorldTransform;
                tc.CachedRenderInterpolated = false;
                tc.CachedRenderFrame = frameId;
                if (tc.FirstFrame) {
                    tc.PrevTransform = tc.CachedRenderTransform;
                    tc.FirstFrame = false;
                }
            }
            return;
        }

        for (auto entity : view) {
            bool dummyInterpolated = false;
            (void)m_Impl->ResolveRenderTransformMemoized(entity, alpha, frameId, dummyInterpolated);
            auto& tc = view.get<TransformComponent>(entity);
            if (tc.FirstFrame) {
                tc.PrevTransform = tc.CachedRenderTransform;
                tc.FirstFrame = false;
            }
        }
    }

    void Scene::Impl::UpdateAnimationsAndSockets(float deltaTime, bool dispatchNotifies) {
        struct AnimatorWorkItem {
            entt::entity Entity = entt::null;
            AnimatorComponent* Anim = nullptr;
        };

        auto animView = Owner->m_Registry.view<AnimatorComponent>();
        std::vector<AnimatorWorkItem> workItems;
        workItems.reserve(animView.size());
        for (auto entity : animView) {
            auto& anim = animView.get<AnimatorComponent>(entity);
            // Auto-initialize (or switch) RuntimeAnimator from CurrentAnimationPath + SkeletalMeshComponent skeleton.
            // Note: AnimatorComponent's default constructor creates an empty RuntimeAnimator without skeleton/clip.
            // If a runtime CrossFade completed (e.g. from Lua/C++ gameplay), sync CurrentAnimationPath
            // so Scene never fights gameplay scripts by snapping back to the old serialized idle clip!
            if (anim.RuntimeAnimator && anim.RuntimeAnimator->GetCurrentAnimation() &&
                !anim.TargetAnimationPath.empty() &&
                anim.RuntimeAnimator->GetCurrentAnimation()->FilePath == anim.TargetAnimationPath) {
                anim.CurrentAnimationPath = anim.TargetAnimationPath;
                anim.TargetAnimationPath.clear();
            }

            const bool isCrossFading = anim.RuntimeAnimator && anim.RuntimeAnimator->IsCrossFading();
            const bool animMissingOrChanged =
                !anim.RuntimeAnimator ||
                !anim.RuntimeAnimator->GetSkeleton() ||
                !anim.RuntimeAnimator->GetCurrentAnimation() ||
                (!isCrossFading && anim.TargetAnimationPath.empty() && !anim.CurrentAnimationPath.empty() &&
                 anim.RuntimeAnimator->GetCurrentAnimation()->FilePath != anim.CurrentAnimationPath);
            if (animMissingOrChanged && !anim.CurrentAnimationPath.empty() &&
                Owner->m_Registry.all_of<SkeletalMeshComponent>(entity)) {
                auto& sm = Owner->m_Registry.get<SkeletalMeshComponent>(entity);
                if (sm.MeshData == 0 && !sm.MeshPath.empty()) {
                    sm.MeshData = AssetManager::ImportAsset(sm.MeshPath);
                }
                // Wait until the real skeletal mesh finishes async loading so we never
                // attach or read a skeleton from the shared placeholder cube mesh!
                if (sm.MeshData != 0 && AssetManager::IsAssetLoaded(sm.MeshData)) {
                    Ref<Mesh> smMesh = AssetManager::GetMesh(sm.MeshData);
                    Ref<Skeleton> skel = smMesh ? smMesh->GetSkeleton() : nullptr;
                    if (!skel && !sm.MeshPath.empty()) {
                        skel = Skeleton::ExtractFromFile(sm.MeshPath);
                        if (skel && smMesh) smMesh->SetSkeleton(skel);
                    }
                    if (skel) {
                        Ref<AnimationClip> clip = AnimationClip::LoadFromFile(anim.CurrentAnimationPath, skel);
                        if (clip) {
                            if (!anim.RuntimeAnimator) {
                                anim.RuntimeAnimator = CreateRef<Animator>(skel);
                            } else {
                                anim.RuntimeAnimator->SetSkeleton(skel);
                            }
                            anim.RuntimeAnimator->PlayAnimation(clip, anim.IsLooping);
                            ENG_CORE_INFO("[SkeletalAnim] Scene auto-started '{}' on '{}' (bones={}, channels={}, dur={:.2f}s)",
                                anim.CurrentAnimationPath, sm.MeshPath, skel->BoneCounter, clip->Channels.size(), clip->GetDurationInSeconds());
                        }
                    }
                }
            }
            if (anim.IsPlaying && anim.RuntimeAnimator) {
                workItems.push_back({ entity, &anim });
            }
        }
        if (workItems.empty()) return;

        std::vector<std::vector<AnimNotifyEvent>> notifiesPerItem;
        if (dispatchNotifies) {
            notifiesPerItem.resize(workItems.size());
        }

        DispatchParallelSceneRange(workItems.size(), 2, [&](size_t startIdx, size_t endIdx) {
            for (size_t i = startIdx; i < endIdx; ++i) {
                auto& anim = *workItems[i].Anim;
                anim.RuntimeAnimator->UpdateAnimation(deltaTime * anim.PlaybackSpeed);
                // Keep serialized/preview CurrentAnimationPath synced when CrossFade finishes so renderers never snap back to the old clip.
                if (!anim.RuntimeAnimator->IsCrossFading()) {
                    if (auto cur = anim.RuntimeAnimator->GetCurrentAnimation()) {
                        if (!cur->FilePath.empty() && anim.CurrentAnimationPath != cur->FilePath) {
                            anim.CurrentAnimationPath = cur->FilePath;
                        }
                    }
                }
                if (!anim.SocketBoneName.empty()) {
                    anim.HasCachedSocketTransform = anim.RuntimeAnimator->GetSocketTransform(anim.SocketBoneName, anim.CachedSocketTransform);
                } else {
                    anim.HasCachedSocketTransform = false;
                }
                if (dispatchNotifies) {
                    const auto& notifies = anim.RuntimeAnimator->GetTriggeredNotifiesThisFrame();
                    if (!notifies.empty()) {
                        notifiesPerItem[i] = notifies;
                    }
                }
            }
        });

        if (dispatchNotifies) {
            for (size_t i = 0; i < workItems.size(); ++i) {
                if (!notifiesPerItem[i].empty()) {
                    DispatchAnimNotifies(Entity(workItems[i].Entity, Owner), notifiesPerItem[i]);
                }
            }
        }
    }

    void Scene::UpdateSkyTransitions(float deltaTime) {
        auto skyView = m_Registry.view<SkySphereComponent>();
        for (auto entity : skyView) {
            auto& sky = skyView.get<SkySphereComponent>(entity);
            if (sky.IsTransitioning) {
                sky.TransitionTimer += deltaTime;
                float t = glm::clamp(sky.TransitionTimer / sky.TransitionDuration, 0.0f, 1.0f);
                
                sky.RayleighScattering = glm::mix(sky.StartRayleighScattering, sky.TargetRayleighScattering, t);
                sky.RayleighScaleHeight = glm::mix(sky.StartRayleighScaleHeight, sky.TargetRayleighScaleHeight, t);
                sky.MieScattering = glm::mix(sky.StartMieScattering, sky.TargetMieScattering, t);
                sky.MieScaleHeight = glm::mix(sky.StartMieScaleHeight, sky.TargetMieScaleHeight, t);
                sky.MieDirectionalG = glm::mix(sky.StartMieDirectionalG, sky.TargetMieDirectionalG, t);
                sky.SunIntensity = glm::mix(sky.StartSunIntensity, sky.TargetSunIntensity, t);
                sky.SkyTint = glm::mix(sky.StartSkyTint, sky.TargetSkyTint, t);
                sky.HorizonTint = glm::mix(sky.StartHorizonTint, sky.TargetHorizonTint, t);
                sky.CloudsDensity = glm::mix(sky.StartCloudsDensity, sky.TargetCloudsDensity, t);
                sky.CloudsHeight = glm::mix(sky.StartCloudsHeight, sky.TargetCloudsHeight, t);
                sky.CloudsSpeed = glm::mix(sky.StartCloudsSpeed, sky.TargetCloudsSpeed, t);
                sky.CloudsColor = glm::mix(sky.StartCloudsColor, sky.TargetCloudsColor, t);
                
                if (t >= 1.0f) {
                    sky.IsTransitioning = false;
                }
                
                Renderer3D::SetEnvironment(sky);
            }
        }
    }
    void Scene::OnViewportResize(uint32_t width, uint32_t height) { 
        m_Impl->m_ViewportWidth = width; 
        m_Impl->m_ViewportHeight = height; 

        // Update AspectRatio for all cameras
        auto view = m_Registry.view<CameraComponent>();
        for (auto entity : view) {
            auto& camera = view.get<CameraComponent>(entity);
            if (height > 0) {
                camera.AspectRatio = (float)width / (float)height;
            }
        }
    }    
    
    void Scene::Impl::UpdateScripts(float deltaTime) {
        struct TickingSceneGuard {
            TickingSceneGuard(Scene* scene) {
                if (Service<SceneManager>::IsRegistered()) {
                    Service<SceneManager>::Get().SetCurrentlyTickingScene(scene);
                }
            }
            ~TickingSceneGuard() {
                if (Service<SceneManager>::IsRegistered()) {
                    Service<SceneManager>::Get().SetCurrentlyTickingScene(nullptr);
                }
            }
        };
        TickingSceneGuard guard(Owner);

        m_IsUpdating = true;

        if (m_ScriptsDirty) {
            auto view = Owner->m_Registry.view<NativeScriptComponent>();
            for (auto entity : view) {
                auto& nsc = view.get<NativeScriptComponent>(entity);
                if (nsc.ScriptTypeId == 0 && !nsc.ScriptName.empty()) {
                    uint32_t hash = 2166136261u;
                    for (char c : nsc.ScriptName) {
                        hash ^= static_cast<uint8_t>(c);
                        hash *= 16777619u;
                    }
                    nsc.ScriptTypeId = hash;
                }
            }

            Owner->m_Registry.sort<NativeScriptComponent>([](const auto& lhs, const auto& rhs) {
                return lhs.ScriptTypeId < rhs.ScriptTypeId;
            });
            m_ScriptsDirty = false;
        }

        const bool isScenePaused = Owner->m_Impl->m_Paused;
        Owner->m_Registry.view<NativeScriptComponent>().each([deltaTime, isScenePaused](auto entity, auto& nsc) {
            (void)entity;
            if (!nsc.Instance || !nsc.Instance->IsEnabled()) {
                return;
            }
            if (isScenePaused && !nsc.TickWhenPaused && !nsc.Instance->IsTickWhenPaused()) {
                return;
            }
            nsc.Instance->OnUpdate(deltaTime);
        });
        
        // Blueprint scripts are now handled by NativeScriptComponent and BlueprintScriptInstance
        m_IsUpdating = false;

        for (auto entityHandle : m_EntitiesToDestroy) {
            if (Owner->m_Registry.valid(entityHandle)) {
                Owner->DestroyEntity({ entityHandle, Owner });
            }
        }
        m_EntitiesToDestroy.clear();
    }

    void Scene::Impl::DispatchAnimNotifies(Entity entity, const std::vector<AnimNotifyEvent>& notifies) {
        if (!entity || !entity.IsValid() || notifies.empty()) return;

        bool handledByThirdPersonScript = false;
        bool hasBlueprintScriptInstance = false;

        if (entity.HasComponent<NativeScriptComponent>()) {
            auto& nsc = entity.GetComponent<NativeScriptComponent>();
            if (nsc.Instance) {
                if (dynamic_cast<ThirdPersonCharacterScript*>(nsc.Instance) != nullptr) {
                    handledByThirdPersonScript = true;
                }
                if (dynamic_cast<BlueprintScriptInstance*>(nsc.Instance) != nullptr) {
                    hasBlueprintScriptInstance = true;
                }
                for (const auto& notify : notifies) {
                    nsc.Instance->OnAnimNotify(notify);
                }
            }
        }

        // Dispatch to attached BlueprintComponent via Fiber IR if not already invoked through BlueprintScriptInstance
        if (!hasBlueprintScriptInstance && entity.HasComponent<BlueprintComponent>()) {
            ExecutionContext* fiberCtx = nullptr;
            const CompiledBlueprintIR* fiberIr = nullptr;
            if (BlueprintFiberVM::GetContextForEntity(entity, fiberCtx, fiberIr) && fiberCtx && fiberIr) {
                for (const auto& notify : notifies) {
                    BlueprintFiberVM::ExecuteEvent(*fiberCtx, *fiberIr, "event_anim_notify",
                        std::vector<BPVariant>{ BPVariant(notify.Name), BPVariant(notify.Payload) });
                    if (!notify.Name.empty()) {
                        BlueprintFiberVM::ExecuteEvent(*fiberCtx, *fiberIr, "AnimNotify_" + notify.Name,
                            std::vector<BPVariant>{ BPVariant(notify.Payload) });
                    }
                }
            }
        }

        // Built-in automatic Engine responses for generic animated entities (enemies/props without ThirdPersonCharacterScript)
        if (!handledByThirdPersonScript) {
            for (const auto& notify : notifies) {
                if (notify.Name == "Attack_Swing_Start" || notify.Name == "Hitbox_Start") {
                    if (entity.HasComponent<MeleeWeaponTracerComponent>()) {
                        float dur = 0.40f;
                        if (!notify.Payload.empty()) {
                            try { dur = std::max(0.05f, std::stof(notify.Payload)); } catch (...) {}
                        }
                        entity.GetComponent<MeleeWeaponTracerComponent>().StartAttack(dur);
                    }
                } else if (notify.Name == "Attack_Swing_End" || notify.Name == "Hitbox_End") {
                    if (entity.HasComponent<MeleeWeaponTracerComponent>()) {
                        entity.GetComponent<MeleeWeaponTracerComponent>().StopAttack();
                    }
                } else if (notify.Name == "Footstep" || notify.Name == "Footstep_Left" || notify.Name == "Footstep_Right" ||
                           notify.Name == "Footstep_L" || notify.Name == "Footstep_R") {
                    if (entity.HasComponent<TransformComponent>() && entity.HasComponent<AudioSourceComponent>()) {
                        const auto& tc = entity.GetComponent<TransformComponent>();
                        glm::vec3 footPos = tc.Translation;
                        if (notify.Name == "Footstep_Left" || notify.Name == "Footstep_L") {
                            footPos += tc.GetRight() * -0.18f;
                        } else if (notify.Name == "Footstep_Right" || notify.Name == "Footstep_R") {
                            footPos += tc.GetRight() * 0.18f;
                        }
                        EPhysicalSurface surface = DetectSurfaceAtPosition(Owner, footPos, 1.0f, (uint32_t)entity.GetHandle());
                        PhysicalImpactResult res = PhysicalImpactMatrix::Get().EvaluateFootstep(surface, false, 1.0f);
                        if (res.ShouldPlay) {
                            auto& asc = entity.GetComponent<AudioSourceComponent>();
                            asc.SoundPath = res.SoundPath;
                            asc.Volume = res.Volume;
                            asc.Pitch = res.Pitch;
                            asc.IsPlaying = true;
                        }
                    }
                }
            }
        }
    }

    void Scene::UpdateCameraSpringArms(float deltaTime) {
        if (deltaTime <= 0.0f) return;
        PhysicsWorld* pw = m_Registry.ctx().find<PhysicsWorld>();

        auto view = m_Registry.view<TransformComponent, CameraSpringArmComponent>();
        for (auto entityHandle : view) {
            Entity ent(entityHandle, this);
            auto& arm = view.get<CameraSpringArmComponent>(entityHandle);

            // Find associated camera entity (cached O(1) fast-path before tag lookup)
            Entity camEnt;
            if (arm.CachedCameraEntity != entt::null &&
                m_Registry.valid(arm.CachedCameraEntity) &&
                m_Registry.all_of<TransformComponent, CameraComponent>(arm.CachedCameraEntity))
            {
                camEnt = Entity(arm.CachedCameraEntity, this);
            } else {
                // 1. Check direct children
                if (ent.HasComponent<RelationshipComponent>()) {
                    auto& rel = ent.GetComponent<RelationshipComponent>();
                    entt::entity cur = rel.FirstChild;
                    while (cur != entt::null && m_Registry.valid(cur)) {
                        Entity child(cur, this);
                        if (child.HasComponent<CameraComponent>()) {
                            camEnt = child;
                            break;
                        }
                        if (child.HasComponent<RelationshipComponent>()) {
                            cur = child.GetComponent<RelationshipComponent>().NextSibling;
                        } else {
                            break;
                        }
                    }
                }
                // 2. Search scene by tag
                if (!camEnt) {
                    std::string tag = ent.HasComponent<TagComponent>() ? ent.GetComponent<TagComponent>().Tag : "";
                    if (!tag.empty()) {
                        camEnt = FindEntityByTag(tag + "_Camera");
                    }
                    if (!camEnt) camEnt = FindEntityByTag("ThirdPerson_Camera");
                    if (!camEnt) camEnt = FindEntityByTag("ThirdPersonCharacter_Camera");
                }
                if (camEnt && camEnt.HasComponent<TransformComponent>() && camEnt.HasComponent<CameraComponent>()) {
                    arm.CachedCameraEntity = camEnt.GetHandle();
                } else {
                    arm.CachedCameraEntity = entt::null;
                }
            }

            if (!camEnt || !camEnt.IsValid() || !camEnt.HasComponent<TransformComponent>()) continue;

            // Ensure the character's camera is Primary during Play mode and demote non-character cameras on transition
            if (camEnt.HasComponent<CameraComponent>()) {
                auto& targetCam = camEnt.GetComponent<CameraComponent>();
                if (!targetCam.Primary) {
                    targetCam.Primary = true;
                    for (auto [e, otherCam] : m_Registry.view<CameraComponent>().each()) {
                        if (e != camEnt.GetHandle()) {
                            otherCam.Primary = false;
                        }
                    }
                }
            }

            // Sync with ThirdPersonCharacterScript if attached; skip scripts that own their chase camera directly.
            if (ent.HasComponent<NativeScriptComponent>()) {
                auto& nsc = ent.GetComponent<NativeScriptComponent>();
                if (dynamic_cast<VehicleRigScript*>(nsc.Instance)) {
                    continue;
                }
                if (auto* tpScript = dynamic_cast<ThirdPersonCharacterScript*>(nsc.Instance)) {
                    arm.Yaw = tpScript->CameraYaw;
                    arm.Pitch = tpScript->CameraPitch;
                }
            }

            glm::vec3 charPos = glm::vec3(GetRenderTransform(ent.GetHandle())[3]);
            glm::vec3 socketOrigin = charPos + arm.SocketOffset;

            if (arm.EnableCameraLag) {
                if (!arm.ArmInitialized) {
                    arm.CurrentArmPos = socketOrigin;
                    arm.ArmInitialized = true;
                }
                float lagSpeed = std::max(1.0f, arm.CameraLagSpeed);
                float lagFactor = 1.0f - exp(-lagSpeed * deltaTime);
                arm.CurrentArmPos = glm::mix(arm.CurrentArmPos, socketOrigin, glm::clamp(lagFactor, 0.0f, 1.0f));
            } else {
                arm.CurrentArmPos = socketOrigin;
            }

            glm::quat yawQuat = glm::angleAxis(glm::radians(arm.Yaw), glm::vec3(0.0f, 1.0f, 0.0f));
            glm::quat pitchQuat = glm::angleAxis(glm::radians(arm.Pitch), glm::vec3(1.0f, 0.0f, 0.0f));
            glm::quat armRot = yawQuat * pitchQuat;

            glm::vec3 armDir = armRot * glm::vec3(0.0f, 0.0f, 1.0f);
            float targetDistance = arm.TargetArmLength;

            // Collision Probe (Sphere/Raycast check to avoid wall penetration)
            if (arm.DoCollisionTest && pw) {
                HitResult hit = pw->Raycast(arm.CurrentArmPos, armDir, arm.TargetArmLength);
                bool isSelfOrChild = false;
                if (hit.Hit) {
                    uint32_t hitID = hit.EntityID;
                    if (hitID == (uint32_t)ent.GetHandle()) {
                        isSelfOrChild = true;
                    } else if (ent.HasComponent<RelationshipComponent>()) {
                        entt::entity cur = ent.GetComponent<RelationshipComponent>().FirstChild;
                        while (cur != entt::null && m_Registry.valid(cur)) {
                            if (hitID == (uint32_t)cur) {
                                isSelfOrChild = true;
                                break;
                            }
                            if (m_Registry.all_of<RelationshipComponent>(cur))
                                cur = m_Registry.get<RelationshipComponent>(cur).NextSibling;
                            else
                                break;
                        }
                    }
                }
                if (hit.Hit && !isSelfOrChild) {
                    targetDistance = glm::clamp(hit.Distance - arm.ProbeSize, 0.4f, arm.TargetArmLength);
                }
            }

            glm::vec3 camPos = arm.CurrentArmPos + armDir * targetDistance + armRot * arm.TargetOffset;
            camEnt.SetWorldTransform(camPos, armRot);
        }
    }

    bool Scene::UpdateCameras() {
        m_Impl->m_HasHUDCamera = false;
        auto view = m_Registry.view<TransformComponent, CameraComponent>();
        bool foundPrimary = false;

        for (auto entity : view) {
            auto& camera = view.get<CameraComponent>(entity);
            if (camera.IsHUDCamera) {
                m_Impl->m_HUDViewProjection = glm::ortho(
                    0.0f, (float)m_Impl->m_ViewportWidth,
                    0.0f, (float)m_Impl->m_ViewportHeight,
                    -1.0f, 1.0f
                );
                m_Impl->m_HasHUDCamera = true;
            }
        }

        if (m_Impl->m_IsBlendingCamera) {
            m_Impl->m_BlendTime += m_Impl->m_LastDeltaTime;
            float t = glm::clamp(m_Impl->m_BlendTime / m_Impl->m_BlendDuration, 0.0f, 1.0f);
            
            float blendT = t;
            if (m_Impl->m_BlendType == EBlendFunction::Cubic) blendT = t * t * (3.0f - 2.0f * t);
            else if (m_Impl->m_BlendType == EBlendFunction::EaseIn) blendT = t * t;
            else if (m_Impl->m_BlendType == EBlendFunction::EaseOut) blendT = 1.0f - (1.0f - t) * (1.0f - t);

            if (t >= 1.0f) {
                m_Impl->m_IsBlendingCamera = false;
            }

            glm::mat4 targetViewMatrix = m_Impl->m_BlendStartViewMatrix;
            float targetFOV = m_Impl->m_BlendStartFOV;
            float targetOrthoSize = m_Impl->m_BlendStartOrthoSize;
            float nearClip = 0.1f, farClip = 1000.0f;
            CameraProjectionType projType = CameraProjectionType::Perspective;
            float aspectRatio = (m_Impl->m_ViewportHeight > 0) ? (float)m_Impl->m_ViewportWidth / (float)m_Impl->m_ViewportHeight : 1.778f;

            if (m_Registry.valid(m_Impl->m_BlendTargetCamera) && m_Registry.all_of<TransformComponent, CameraComponent>(m_Impl->m_BlendTargetCamera)) {
                auto& transform = m_Registry.get<TransformComponent>(m_Impl->m_BlendTargetCamera);
                auto& camera = m_Registry.get<CameraComponent>(m_Impl->m_BlendTargetCamera);
                
                targetViewMatrix = glm::inverse(GetWorldTransform(m_Impl->m_BlendTargetCamera));
                targetFOV = camera.PerspFOV;
                targetOrthoSize = camera.OrthoSize;
                nearClip = (camera.ProjectionType == CameraProjectionType::Perspective) ? camera.PerspNear : camera.OrthoNear;
                farClip = (camera.ProjectionType == CameraProjectionType::Perspective) ? camera.PerspFar : camera.OrthoFar;
                projType = camera.ProjectionType;
                
                if (camera.AutoAspectRatio) {
                    camera.AspectRatio = aspectRatio;
                } else {
                    aspectRatio = camera.AspectRatio;
                }
            }

            glm::vec3 posA = glm::vec3(glm::inverse(m_Impl->m_BlendStartViewMatrix)[3]);
            glm::vec3 posB = glm::vec3(glm::inverse(targetViewMatrix)[3]);
            glm::vec3 blendedPos = glm::mix(posA, posB, blendT);

            glm::quat rotA = glm::quat_cast(m_Impl->m_BlendStartViewMatrix);
            glm::quat rotB = glm::quat_cast(targetViewMatrix);
            glm::quat blendedRot = glm::slerp(rotA, rotB, blendT);

            m_Impl->m_ViewMatrix = glm::mat4_cast(blendedRot) * glm::translate(glm::mat4(1.0f), -blendedPos);

            if (projType == CameraProjectionType::Perspective) {
                float blendedFOV = glm::mix(m_Impl->m_BlendStartFOV, targetFOV, blendT);
                m_Impl->m_ProjectionMatrix = glm::perspective(blendedFOV, aspectRatio, nearClip, farClip);
            } else {
                float blendedOrtho = glm::mix(m_Impl->m_BlendStartOrthoSize, targetOrthoSize, blendT);
                float o = blendedOrtho * aspectRatio * 0.5f;
                m_Impl->m_ProjectionMatrix = glm::ortho(-o, o, -blendedOrtho * 0.5f, blendedOrtho * 0.5f, nearClip, farClip);
            }

            m_Impl->m_ViewProjection = m_Impl->m_ProjectionMatrix * m_Impl->m_ViewMatrix;
            foundPrimary = true;
        } else {
            auto computeCameraMatrices = [&](entt::entity ent, CameraComponent& cam) {
                glm::mat4 worldMat = GetWorldTransform(ent);
                glm::vec3 camPos = glm::vec3(worldMat[3]);
                glm::mat3 rotMat(worldMat);
                float l0 = glm::length(rotMat[0]); if (l0 > 1e-6f) rotMat[0] /= l0;
                float l1 = glm::length(rotMat[1]); if (l1 > 1e-6f) rotMat[1] /= l1;
                float l2 = glm::length(rotMat[2]); if (l2 > 1e-6f) rotMat[2] /= l2;
                glm::quat camRot = glm::quat_cast(rotMat);
                camPos += camRot * GetCameraShakeOffset();
                m_Impl->m_ViewMatrix = glm::inverse(glm::translate(glm::mat4(1.0f), camPos) * glm::mat4_cast(camRot));

                float aspectRatio = cam.AspectRatio;
                if (cam.AutoAspectRatio) {
                    aspectRatio = (m_Impl->m_ViewportHeight > 0) ? (float)m_Impl->m_ViewportWidth / (float)m_Impl->m_ViewportHeight : 1.778f;
                    cam.AspectRatio = aspectRatio;
                } else {
                    aspectRatio = cam.GetFilmbackAspectRatio();
                    cam.AspectRatio = aspectRatio;
                }

                if (cam.ProjectionType == CameraProjectionType::Perspective) {
                    m_Impl->m_ProjectionMatrix = glm::perspective(cam.PerspFOV, aspectRatio, cam.PerspNear, cam.PerspFar);
                } else {
                    float o = cam.OrthoSize * aspectRatio * 0.5f;
                    m_Impl->m_ProjectionMatrix = glm::ortho(-o, o, -cam.OrthoSize * 0.5f, cam.OrthoSize * 0.5f, cam.OrthoNear, cam.OrthoFar);
                }
                m_Impl->m_ViewProjection = m_Impl->m_ProjectionMatrix * m_Impl->m_ViewMatrix;
            };

            for (auto entity : view) {
                auto& camera = view.get<CameraComponent>(entity);
                if (camera.IsHUDCamera) continue;

                if (camera.Primary && !foundPrimary) {
                    computeCameraMatrices(entity, camera);
                    foundPrimary = true;
                    break;
                }
            }

            // Fallback 1: If no camera has Primary==true, pick the first non-HUD camera
            if (!foundPrimary) {
                for (auto entity : view) {
                    auto& camera = view.get<CameraComponent>(entity);
                    if (camera.IsHUDCamera) continue;

                    computeCameraMatrices(entity, camera);
                    foundPrimary = true;
                    break;
                }
            }

            // Fallback 2: If no camera exists in scene at all, synthesize a default perspective camera
            if (!foundPrimary) {
                float aspectRatio = (m_Impl->m_ViewportHeight > 0) ? (float)m_Impl->m_ViewportWidth / (float)m_Impl->m_ViewportHeight : 1.778f;
                m_Impl->m_ViewMatrix = glm::lookAt(glm::vec3(0.0f, 5.0f, 10.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
                m_Impl->m_ProjectionMatrix = glm::perspective(glm::radians(60.0f), aspectRatio, 0.1f, 1000.0f);
                m_Impl->m_ViewProjection = m_Impl->m_ProjectionMatrix * m_Impl->m_ViewMatrix;
            }
        }
        m_Impl->m_HasPrimaryCamera = foundPrimary;
        return foundPrimary;
    }

    void Scene::SetViewTargetWithBlend(Entity targetCamera, float blendTime, EBlendFunction blendType) {
        if (!targetCamera || !targetCamera.HasComponent<CameraComponent>()) return;

        m_Impl->m_BlendStartViewMatrix = m_Impl->m_ViewMatrix;
        m_Impl->m_BlendStartFOV = glm::radians(60.0f);
        m_Impl->m_BlendStartOrthoSize = 5.0f;

        auto view = m_Registry.view<TransformComponent, CameraComponent>();
        for (auto entity : view) {
            auto& camera = view.get<CameraComponent>(entity);
            if (camera.Primary && !camera.IsHUDCamera) {
                auto& transform = view.get<TransformComponent>(entity);
                m_Impl->m_BlendStartViewMatrix = glm::inverse(transform.GetTransformWithoutScale());
                m_Impl->m_BlendStartFOV = camera.PerspFOV;
                m_Impl->m_BlendStartOrthoSize = camera.OrthoSize;
                break;
            }
        }

        m_Impl->m_BlendTargetCamera = targetCamera.GetHandle();
        m_Impl->m_BlendDuration = std::max(blendTime, 0.001f);
        m_Impl->m_BlendTime = 0.0f;
        m_Impl->m_BlendType = blendType;
        m_Impl->m_IsBlendingCamera = true;

        for (auto entity : view) {
            auto& camera = view.get<CameraComponent>(entity);
            if (entity == m_Impl->m_BlendTargetCamera) {
                camera.Primary = true;
            } else {
                camera.Primary = false;
            }
        }
    }


    void Scene::RenderScene(const glm::mat4& view, const glm::mat4& projection, const glm::mat4& unjitteredProjection, bool drawGrid) {
        ENG_PROFILE_FUNCTION();
        if (!Service<RenderPipeline>::IsRegistered()) return;
        auto& rp = Application::Get().GetRenderPipeline();
        auto* occlusionCuller = rp.GetOcclusionCuller();
        if (occlusionCuller && occlusionCuller->IsEnabled()) {
            occlusionCuller->BeginFrame();
        }

        auto skyView = m_Registry.view<SkySphereComponent>();
        if (m_Impl->m_SkyEnabled) {
            for (auto entity : skyView) {
                auto& skySphere = skyView.get<SkySphereComponent>(entity);
                Renderer3D::SetEnvironment(skySphere);
                break;
            }
        }

        Renderer3D::SetReflectionProbe(nullptr);
        auto probeView = m_Registry.view<ReflectionProbeComponent>();
        for (auto entity : probeView) {
            auto& probe = probeView.get<ReflectionProbeComponent>(entity);
            if (probe.CapturedProbe) {
                Renderer3D::SetReflectionProbe(probe.CapturedProbe);
            }
            break;
        }
        
        float lightAlpha = GetInterpolationAlpha();
        PrecomputeRenderTransforms(lightAlpha);

        std::vector<DirectionalLight> dirLights;
        auto dirLightView = m_Registry.view<TransformComponent, DirectionalLightComponent, TagComponent>();
        for (auto entity : dirLightView) {
            if (!dirLightView.get<TagComponent>(entity).IsVisible) continue;
            auto& transform = dirLightView.get<TransformComponent>(entity);
            auto& light = dirLightView.get<DirectionalLightComponent>(entity);
            glm::mat4 rotation = (lightAlpha >= 0.9999f || !transform.HasMovedSincePrevFrame())
                ? transform.GetTransformWithoutScale()
                : transform.GetInterpolatedTransformWithoutScale(lightAlpha);
            glm::vec3 direction = glm::normalize(glm::vec3(rotation * glm::vec4(0, 0, -1, 0)));
            dirLights.push_back({ direction, light.Color, light.Intensity, light.SpecularScale, light.CastLightShafts, light.LightShaftDensity, light.LightShaftWeight, light.LightShaftDecay, light.LightShaftExposure, light.VolumetricFogScattering });
        }

        std::vector<PointLight> pointLights;
        auto pointLightView = m_Registry.view<TransformComponent, PointLightComponent, TagComponent>();
        for (auto entity : pointLightView) {
            if (!pointLightView.get<TagComponent>(entity).IsVisible) continue;
            auto& transform = pointLightView.get<TransformComponent>(entity);
            auto& light = pointLightView.get<PointLightComponent>(entity);
            glm::vec3 interpTranslation = glm::vec3(transform.CachedRenderTransform[3]);
            pointLights.push_back({ interpTranslation, light.Color, light.Intensity, light.Radius, light.Falloff, (int)light.CastShadows, light.ShadowMapIndex });
        }

        // Ensure any uninstanced blueprints have their child mesh components spawned before collecting meshes
        std::vector<entt::entity> blueprintsToRebuild;
        m_Registry.view<BlueprintComponent>().each([&](auto entity, auto& bc) {
            if (bc.BlueprintAsset && !bc.IsInstanced) {
                blueprintsToRebuild.push_back(entity);
            }
        });
        for (entt::entity entity : blueprintsToRebuild) {
            if (m_Registry.valid(entity)) {
                RebuildBlueprintInstances(Entity(entity, this));
            }
        }

        m_Registry.view<PrefabComponent>().each([this](auto entity, auto& pfc) {
            if (!pfc.IsSynchronized && !pfc.PrefabPath.empty()) {
                PrefabManager::SyncPrefabInstance(Entity(entity, this));
            }
        });

        // Pre-load assets on main thread before worker dispatch.
        // Results are cached inside MeshRendererComponent so worker threads
        // read pre-resolved shared_ptrs without touching the AssetManager mutex.
        auto meshView = m_Registry.view<TransformComponent, MeshRendererComponent, TagComponent>();
        for (auto entity : meshView) {
            if (!meshView.get<TagComponent>(entity).IsVisible) continue;
            auto& meshRenderer = meshView.get<MeshRendererComponent>(entity);

            // Mesh cache: re-resolve when handle changes or until the underlying asset finishes loading
            if (meshRenderer.MeshData && (!meshRenderer.MeshCached || meshRenderer.CachedMeshHandle != meshRenderer.MeshData || !meshRenderer.MeshCachedLoaded)) {
                meshRenderer.MeshCached       = AssetManager::GetMesh(meshRenderer.MeshData);
                meshRenderer.CachedMeshHandle = meshRenderer.MeshData;
                meshRenderer.MeshCachedLoaded = AssetManager::IsAssetLoaded(meshRenderer.MeshData);
                if (!meshRenderer.MeshCached) {
                    meshRenderer.MeshCached = Renderer3D::GetCubeMesh();
                }
            } else if (!meshRenderer.MeshData && !meshRenderer.MeshCached) {
                meshRenderer.MeshCached       = Renderer3D::GetCubeMesh();
                meshRenderer.CachedMeshHandle = 0;
                meshRenderer.MeshCachedLoaded = true;
            }
            // Material cache: re-resolve when handle changes, revision changes, or until the underlying asset finishes loading
            bool mrNeedsUpdate = !meshRenderer.MaterialCached ||
                                 meshRenderer.CachedMaterialHandle != meshRenderer.Material ||
                                 !meshRenderer.MaterialCachedLoaded ||
                                 (meshRenderer.MaterialCached && meshRenderer.CachedMaterialRevision != meshRenderer.MaterialCached->GetEffectiveRevision());

            if (meshRenderer.Material && mrNeedsUpdate) {
                meshRenderer.MaterialCached       = AssetManager::GetMaterial(meshRenderer.Material);
                meshRenderer.CachedMaterialHandle = meshRenderer.Material;
                if (meshRenderer.MaterialCached) {
                    meshRenderer.RuntimeMaterialCached   = ToRuntimeMaterial(*meshRenderer.MaterialCached);
                    meshRenderer.MaterialCachedLoaded    = AssetManager::IsAssetLoaded(meshRenderer.Material);
                    meshRenderer.CachedMaterialRevision = meshRenderer.MaterialCached->GetEffectiveRevision();
                } else {
                    meshRenderer.RuntimeMaterialCached.SetDefaults();
                    meshRenderer.MaterialCachedLoaded    = false;
                    meshRenderer.CachedMaterialRevision = 0;
                }
            } else if (!meshRenderer.Material && meshRenderer.CachedMaterialHandle != 0) {
                meshRenderer.MaterialCached = nullptr;
                meshRenderer.CachedMaterialHandle = 0;
                meshRenderer.MaterialCachedLoaded = false;
                meshRenderer.CachedMaterialRevision = 0;
                meshRenderer.RuntimeMaterialCached.SetDefaults();
            }

            // Pre-cache multi-material slots if present
            if (!meshRenderer.Materials.empty()) {
                if (meshRenderer.SubmeshMaterialsCached.size() != meshRenderer.Materials.size()) {
                    meshRenderer.SubmeshMaterialsCached.resize(meshRenderer.Materials.size());
                }
                for (size_t s = 0; s < meshRenderer.Materials.size(); ++s) {
                    AssetHandle matHandle = meshRenderer.Materials[s];
                    auto& slotCache = meshRenderer.SubmeshMaterialsCached[s];
                    bool slotNeedsUpdate = !slotCache.Asset ||
                                           slotCache.Handle != matHandle ||
                                           !slotCache.Loaded ||
                                           (slotCache.Asset && slotCache.Revision != slotCache.Asset->GetEffectiveRevision());
                    if (matHandle != 0 && slotNeedsUpdate) {
                        slotCache.Asset = AssetManager::GetMaterial(matHandle);
                        slotCache.Handle = matHandle;
                        if (slotCache.Asset) {
                            slotCache.RuntimeData = ToRuntimeMaterial(*slotCache.Asset);
                            slotCache.Loaded = AssetManager::IsAssetLoaded(matHandle);
                            slotCache.Revision = slotCache.Asset->GetEffectiveRevision();
                        } else {
                            slotCache.RuntimeData.SetDefaults();
                            slotCache.Loaded = false;
                            slotCache.Revision = 0;
                        }
                    } else if (matHandle == 0 && slotCache.Handle != 0) {
                        slotCache.Asset = nullptr;
                        slotCache.Handle = 0;
                        slotCache.Loaded = false;
                        slotCache.Revision = 0;
                        slotCache.RuntimeData.SetDefaults();
                    }
                }
            }
        }

        // Pre-load blueprint meshes on main thread
        // Removed manual Blueprint Preload: handled via instantiated child entities now

        // Godot-style Parallel Command Buffer Compilation & Draw List Recording
        meshView = m_Registry.view<TransformComponent, MeshRendererComponent, TagComponent>();
        std::vector<entt::entity> activeEntities;
        activeEntities.reserve(std::distance(meshView.begin(), meshView.end()));
        for (auto entity : meshView) {
            if (meshView.get<TagComponent>(entity).IsVisible) {
                activeEntities.push_back(entity);
            }
        }

        auto& ts = TaskScheduler::Get();
        size_t threadCount = 4; // Partition among 4 parallel worker threads
        size_t chunkSize = (activeEntities.size() + threadCount - 1) / threadCount;
        
        std::vector<DrawList> threadDrawLists(threadCount);
        TaskCounter drawListCounter{0};

        for (size_t t = 0; t < threadCount; ++t) {
            size_t startIdx = t * chunkSize;
            size_t endIdx = std::min(startIdx + chunkSize, activeEntities.size());
            if (startIdx >= endIdx) continue;

            ts.Dispatch([&, t, startIdx, endIdx, view, projection, occlusionCuller]() {
                Frustum frustum;
                frustum.ExtractPlanes(projection * view);
                glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
                DrawList localList;
                localList.Commands.reserve(endIdx - startIdx);

                static const MaterialData s_DefaultMaterial;
                static const std::vector<Submesh> s_EmptySubmeshes;

                for (size_t i = startIdx; i < endIdx; ++i) {
                    auto entity = activeEntities[i];
                    const auto& transform = m_Registry.get<TransformComponent>(entity);
                    const auto& meshRenderer = m_Registry.get<MeshRendererComponent>(entity);

                    BoundingSphere bounds;
                    if (meshRenderer.MeshCached) {
                        bounds = meshRenderer.MeshCached->GetBounds();
                    }
                    if (bounds.Radius < 0.01f) bounds.Radius = 1.0f;

                    const glm::mat4& interpolatedTransform = transform.CachedRenderTransform;
                    if (!frustum.Intersects(bounds, interpolatedTransform)) continue;

                    bool visible = true;
                    if (occlusionCuller && occlusionCuller->IsEnabled()) {
                        visible = occlusionCuller->IsVisible((uint32_t)entity);
                    }

                    if (occlusionCuller && occlusionCuller->IsEnabled()) {
                        localList.AddQuery({ (uint32_t)entity, bounds, interpolatedTransform });
                    }

                    if (!visible) continue;

                    Ref<Mesh> mesh = meshRenderer.MeshCached;
                    const auto& submeshes = mesh ? mesh->GetSubmeshes() : s_EmptySubmeshes;

                    if (submeshes.size() > 1) {
                        for (size_t sIdx = 0; sIdx < submeshes.size(); ++sIdx) {
                            const auto& sub = submeshes[sIdx];
                            DrawCommand cmd;
                            cmd.Transform = interpolatedTransform;
                            cmd.PrevTransform = transform.PrevTransform;
                            cmd.EntityID = (int)entity;
                            cmd.MeshHandle = meshRenderer.GetLODMesh(cmd.SortDistance, Renderer3D::GetLODBias());
                            cmd.SubmeshIndex = (uint32_t)sIdx;
                            cmd.HasSubmesh = true;

                            cmd.MaterialPtr = &s_DefaultMaterial;
                            AssetHandle matHandle = meshRenderer.GetMaterial(sub.MaterialIndex);
                            cmd.MaterialHandle = matHandle;

                            if (sub.MaterialIndex < meshRenderer.SubmeshMaterialsCached.size() &&
                                meshRenderer.SubmeshMaterialsCached[sub.MaterialIndex].Asset)
                            {
                                auto& slotCache = meshRenderer.SubmeshMaterialsCached[sub.MaterialIndex];
                                cmd.MaterialPtr = &slotCache.RuntimeData;
                                cmd.ShaderHandle = slotCache.Asset->GetShaderHandle();
                                cmd.BlendMode = slotCache.Asset->Data.BlendMode;
                            } else if (meshRenderer.MaterialCached) {
                                auto& matAsset = *meshRenderer.MaterialCached;
                                cmd.MaterialPtr = &meshRenderer.RuntimeMaterialCached;
                                cmd.ShaderHandle = matAsset.GetShaderHandle();
                                cmd.BlendMode = matAsset.Data.BlendMode;
                            }

                            cmd.SortDistance = glm::distance(camPos, glm::vec3(cmd.Transform[3]));
                            localList.AddCommand(cmd);
                        }
                    } else {
                        DrawCommand cmd;
                        cmd.Transform = interpolatedTransform;
                        cmd.PrevTransform = transform.PrevTransform;
                        cmd.EntityID = (int)entity;
                        cmd.MaterialPtr = &s_DefaultMaterial;
                        if (meshRenderer.MaterialCached) {
                            auto& matAsset = *meshRenderer.MaterialCached;
                            cmd.MaterialPtr = &meshRenderer.RuntimeMaterialCached;
                            cmd.ShaderHandle = matAsset.GetShaderHandle();
                            cmd.BlendMode = matAsset.Data.BlendMode;
                            cmd.MaterialHandle = meshRenderer.Material;
                        }
                        cmd.SortDistance = glm::distance(camPos, glm::vec3(cmd.Transform[3]));
                        cmd.MeshHandle = meshRenderer.GetLODMesh(cmd.SortDistance, Renderer3D::GetLODBias());

                        localList.AddCommand(cmd);
                    }
                }

                threadDrawLists[t] = std::move(localList);
            }, &drawListCounter);
        }

        // Run BeginScene and DrawSkySphere concurrently on the main thread while workers record draw lists!
        Renderer3D::BeginScene(view, projection, unjitteredProjection, dirLights, pointLights);

        if (m_Impl->m_SkyEnabled) {
            for (auto entity : skyView) {
                Renderer3D::DrawSkySphere();
                break;
            }
        }

        // Wait for workers to complete compiling draw lists (cooperatively helps via work-stealing)
        ts.WaitForCounter(drawListCounter, 0);

        // Flatten the per-thread draw lists in deterministic sequence (chunk 0 -> 1 -> 2 -> 3)
        size_t totalCommands = 0;
        size_t totalQueries = 0;
        for (const auto& list : threadDrawLists) {
            totalCommands += list.Commands.size();
            totalQueries += list.Queries.size();
        }

        std::vector<DrawCommand> commands;
        commands.reserve(totalCommands);
        std::vector<OcclusionQueryInput> queries;
        queries.reserve(totalQueries);

        for (auto& list : threadDrawLists) {
            commands.insert(commands.end(), std::make_move_iterator(list.Commands.begin()), std::make_move_iterator(list.Commands.end()));
            queries.insert(queries.end(), std::make_move_iterator(list.Queries.begin()), std::make_move_iterator(list.Queries.end()));
        }

        glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);

        // Collect Skeletal Meshes
        auto skelView = m_Registry.view<TransformComponent, SkeletalMeshComponent, TagComponent>();
        for (auto entity : skelView) {
            if (!skelView.get<TagComponent>(entity).IsVisible) continue;
            auto& sm = skelView.get<SkeletalMeshComponent>(entity);
            auto& tc = skelView.get<TransformComponent>(entity);

            if (!sm.MeshData && !sm.MeshPath.empty()) {
                sm.MeshData = AssetManager::ImportAsset(sm.MeshPath);
            }
            Ref<Mesh> mesh = sm.MeshCached;
            if ((!mesh || !mesh->GetSkeleton()) && sm.MeshData) {
                if (AssetManager::IsAssetLoaded(sm.MeshData)) {
                    sm.MeshCached = AssetManager::GetMesh(sm.MeshData);
                    mesh = sm.MeshCached;
                } else {
                    sm.MeshCached = nullptr;
                    mesh = nullptr;
                }
            }
            if (!mesh) mesh = Renderer3D::GetCubeMesh();
            if (!mesh) continue;

            static const MaterialData s_DefaultMaterial;
            DrawCommand cmd;
            cmd.Transform = tc.GetTransform();
            cmd.PrevTransform = cmd.Transform;
            cmd.EntityID = (int)entity;
            cmd.MaterialPtr = &s_DefaultMaterial;
            if (sm.Material) {
                bool smNeedsUpdate = !sm.MaterialCached ||
                                     sm.CachedMaterialHandle != sm.Material ||
                                     !sm.MaterialCachedLoaded ||
                                     (sm.MaterialCached && sm.CachedMaterialRevision != sm.MaterialCached->GetEffectiveRevision());

                if (smNeedsUpdate) {
                    sm.MaterialCached       = AssetManager::GetMaterial(sm.Material);
                    sm.CachedMaterialHandle = sm.Material;
                    if (sm.MaterialCached) {
                        sm.RuntimeMaterialCached   = ToRuntimeMaterial(*sm.MaterialCached);
                        sm.MaterialCachedLoaded    = AssetManager::IsAssetLoaded(sm.Material);
                        sm.CachedMaterialRevision = sm.MaterialCached->GetEffectiveRevision();
                    } else {
                        sm.RuntimeMaterialCached.SetDefaults();
                        sm.MaterialCachedLoaded    = false;
                        sm.CachedMaterialRevision = 0;
                    }
                }
                if (sm.MaterialCached) {
                    cmd.MaterialPtr = &sm.RuntimeMaterialCached;
                    cmd.ShaderHandle = sm.MaterialCached->GetShaderHandle();
                    cmd.BlendMode = sm.MaterialCached->Data.BlendMode;
                    cmd.MaterialHandle = sm.Material;
                }
            }
            cmd.MeshHandle = sm.MeshData ? sm.MeshData : (mesh ? mesh->Handle : AssetHandle(0));
            cmd.SortDistance = glm::distance(camPos, glm::vec3(cmd.Transform[3]));

            if (m_Registry.all_of<AnimatorComponent>(entity)) {
                auto& anim = m_Registry.get<AnimatorComponent>(entity);
                if (anim.RuntimeAnimator && !anim.RuntimeAnimator->GetFinalBoneMatrices().empty()) {
                    cmd.IsAnimated = true;
                    cmd.BoneMatrices = &anim.RuntimeAnimator->GetFinalBoneMatrices();
                }
            }

            commands.push_back(cmd);
        }
        DrawCommandSorter sorter{ camPos };
        std::sort(commands.begin(), commands.end(), sorter);

        bool deferred = rp.IsDeferredEnabled() && rp.IsRenderingDeferredFrame() && Renderer3D::IsDeferredAvailable() && !Renderer3D::IsWireframeMode() && !Renderer3D::IsUnlit() && !Renderer3D::IsShaderComplexityMode();

        if (deferred) {
            auto gbufferFBO = rp.GetGBufferFBO();
            auto target = rp.GetActiveTarget();
            uint32_t width = target ? target->GetSpecification().Width : m_Impl->m_ViewportWidth;
            uint32_t height = target ? target->GetSpecification().Height : m_Impl->m_ViewportHeight;

            if (gbufferFBO) {
                gbufferFBO->Resize(width, height);
                gbufferFBO->Bind();
                gbufferFBO->ClearAttachment(0, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
                gbufferFBO->ClearAttachment(1, glm::vec4(0.0f));
                gbufferFBO->ClearAttachment(2, -1);
                gbufferFBO->ClearAttachment(3, 0.0f);
                gbufferFBO->ClearAttachment(4, 0.0f);
                gbufferFBO->ClearAttachment(5, 0.0f);
                RenderCommand::ClearDepth();
                RenderCommand::SetViewport(0, 0, width, height);

                {
                    ENG_GPU_SCOPE("GeometryPass");
                    Renderer3D::GeometryPass(commands);
                }

                if (occlusionCuller && occlusionCuller->IsEnabled()) {
                    ENG_GPU_SCOPE("OcclusionQueries");
                    occlusionCuller->BeginQueryPass();
                    for (const auto& q : queries) {
                        occlusionCuller->QueryEntity(q.EntityID, q.Bounds, q.Transform, projection * view);
                    }
                    occlusionCuller->EndQueryPass();
                }
                gbufferFBO->Unbind();

                GraphicsAPI::BindFramebuffer(GraphicsAPI::ReadFramebuffer, gbufferFBO->GetRendererID());
                GraphicsAPI::BindFramebuffer(GraphicsAPI::DrawFramebuffer, target ? target->GetRendererID() : 0);
                GraphicsAPI::BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GraphicsAPI::DepthBufferBit, GraphicsAPI::NearestFilter);

                GraphicsAPI::ReadBuffer(GraphicsAPI::ColorAttachment3);
                GraphicsAPI::DrawBuffer(GraphicsAPI::ColorAttachment1);
                GraphicsAPI::BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GraphicsAPI::ColorBufferBit, GraphicsAPI::NearestFilter);

                if (target) {
                    target->Bind();
                    glDrawBuffer(GL_COLOR_ATTACHMENT0);
                } else {
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    GLenum drawBuffer = GL_BACK;
                    glDrawBuffers(1, &drawBuffer);
                }
                RenderCommand::SetViewport(0, 0, width, height);

                {
                    ENG_GPU_SCOPE("DeferredLightingPass");
                    Renderer3D::LightingPass(commands);
                }

                // Restore draw buffers for forward rendering passes
                if (target) {
                    int colorAttachmentCount = 0;
                    for (const auto& attachment : target->GetSpecification().Attachments.Attachments) {
                        if (attachment.TextureFormat != FramebufferTextureFormat::Depth &&
                            attachment.TextureFormat != FramebufferTextureFormat::None) {
                            colorAttachmentCount++;
                        }
                    }
                    if (colorAttachmentCount > 1) {
                        GLenum buffers[4] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3 };
                        glDrawBuffers(colorAttachmentCount, buffers);
                    } else {
                        GLenum buffers[1] = { GL_COLOR_ATTACHMENT0 };
                        glDrawBuffers(1, buffers);
                    }
                } else {
                    GLenum drawBuffer = GL_BACK;
                    glDrawBuffers(1, &drawBuffer);
                }

                // Render custom opaque/masked materials (e.g. from MaterialGraph) forward into HDR target
                {
                    ENG_GPU_SCOPE("CustomOpaquePass");
                    Renderer3D::CustomOpaquePass(commands);
                }

                // Render transparents, skybox and overlays forward
                if (drawGrid) {
                    Renderer3D::DrawGrid();
                }

                {
                    ENG_GPU_SCOPE("TransparentPass");
                    Renderer3D::TransparentPass(commands);
                }
            }
        } else {
            if (drawGrid) {
                Renderer3D::DrawGrid();
            }

            // Depth pre-pass: fill depth buffer with minimal shader for early-Z rejection
            {
                ENG_GPU_SCOPE("DepthPrePass");
                Renderer3D::DepthPrePass(commands);
            }

            if (occlusionCuller && occlusionCuller->IsEnabled()) {
                ENG_GPU_SCOPE("OcclusionQueries");
                occlusionCuller->BeginQueryPass();
                for (const auto& q : queries) {
                    occlusionCuller->QueryEntity(q.EntityID, q.Bounds, q.Transform, projection * view);
                }
                occlusionCuller->EndQueryPass();
            }

            // ── Opaque + Masked Pass ──
            {
                ENG_GPU_SCOPE("OpaquePass");
                Renderer3D::OpaquePass(commands);
            }

            // ── Transparent Pass ──
            {
                ENG_GPU_SCOPE("TransparentPass");
                Renderer3D::TransparentPass(commands);
            }
        }

        if (occlusionCuller && occlusionCuller->IsEnabled()) {
            occlusionCuller->EndFrame();
        }

        Renderer3D::EndScene();

        // ── 2D World Sprite Pass ──
        // Render sprites in scene world coordinates using the same view/projection as 3D content.
        {
            ENG_GPU_SCOPE("WorldSpritePass");
            auto spriteView = m_Registry.view<TransformComponent, SpriteRendererComponent, TagComponent>();
            bool hasWorldSprites = false;
            for (auto entity : spriteView) {
                if (!spriteView.get<TagComponent>(entity).IsVisible) continue;
                if (spriteView.get<SpriteRendererComponent>(entity).RenderLayer != SpriteRenderLayer::World) continue;
                hasWorldSprites = true;
                break;
            }
            if (hasWorldSprites) {
                Renderer2D::BeginScene(projection * view);
                for (auto entity : spriteView) {
                    if (!spriteView.get<TagComponent>(entity).IsVisible) continue;
                    auto& src = spriteView.get<SpriteRendererComponent>(entity);
                    if (src.RenderLayer != SpriteRenderLayer::World) continue;
                    auto& transform = spriteView.get<TransformComponent>(entity);
                    if (src.Texture) {
                        auto tex = AssetManager::GetTexture2D(src.Texture);
                        if (tex) {
                            Renderer2D::DrawQuad(transform.Translation, { transform.Scale.x, transform.Scale.y }, tex, src.Color);
                            continue;
                        }
                    }
                    Renderer2D::DrawQuad(transform.Translation, { transform.Scale.x, transform.Scale.y }, src.Color);
                }
                Renderer2D::EndScene();
            }
        }

        // ── 2D HUD Sprite Pass ──
        // Render sprites in fixed screen pixel-space (0,0 = bottom-left, viewport size = top-right).
        // Depth testing is disabled so HUD always renders on top of everything.
        {
            ENG_GPU_SCOPE("HUDSpritePass");
            auto spriteView = m_Registry.view<TransformComponent, SpriteRendererComponent, TagComponent>();
            bool hasHUDSprites = false;
            for (auto entity : spriteView) {
                if (!spriteView.get<TagComponent>(entity).IsVisible) continue;
                if (spriteView.get<SpriteRendererComponent>(entity).RenderLayer != SpriteRenderLayer::HUD) continue;
                hasHUDSprites = true;
                break;
            }
            if (hasHUDSprites) {
                // Build pixel-space HUD VP on the fly in case viewport was resized since last UpdateCameras
                glm::mat4 hudVP = (m_Impl->m_ViewportWidth > 0 && m_Impl->m_ViewportHeight > 0)
                    ? m_Impl->m_HUDViewProjection
                    : glm::ortho(0.0f, 1.0f, 0.0f, 1.0f, -1.0f, 1.0f);

                RenderCommand::SetDepthTest(false);
                Renderer2D::BeginScene(hudVP);
                for (auto entity : spriteView) {
                    if (!spriteView.get<TagComponent>(entity).IsVisible) continue;
                    auto& src = spriteView.get<SpriteRendererComponent>(entity);
                    if (src.RenderLayer != SpriteRenderLayer::HUD) continue;
                    auto& transform = spriteView.get<TransformComponent>(entity);
                    if (src.Texture) {
                        auto tex = AssetManager::GetTexture2D(src.Texture);
                        if (tex) {
                            Renderer2D::DrawQuad(transform.Translation, { transform.Scale.x, transform.Scale.y }, tex, src.Color);
                            continue;
                        }
                    }
                    Renderer2D::DrawQuad(transform.Translation, { transform.Scale.x, transform.Scale.y }, src.Color);
                }
                Renderer2D::EndScene();
                RenderCommand::SetDepthTest(true);
            }
        }
    }

    void Scene::Impl::OnNativeScriptComponentConstruct(entt::registry& registry, entt::entity entity) {
        m_ScriptsDirty = true;
    }

    void Scene::Impl::OnNativeScriptComponentDestroy(entt::registry& registry, entt::entity entity) {
        auto& nsc = registry.get<NativeScriptComponent>(entity);
        if (nsc.Instance) {
            if (nsc.Instance->IsEnabled()) {
                nsc.Instance->OnDisable();
            }
            nsc.Instance->OnDestroy();
            if (nsc.DestroyScript) {
                nsc.DestroyScript(&nsc);
            } else {
                delete nsc.Instance;
                nsc.Instance = nullptr;
            }
        }
        m_ScriptsDirty = true;
    }

    void Scene::Impl::OnNativeScriptComponentUpdate(entt::registry& registry, entt::entity entity) {
        auto& nsc = registry.get<NativeScriptComponent>(entity);
        if (nsc.Instance) {
            for (auto& [name, val] : nsc.StoredVariables) {
                for (auto& var : nsc.Instance->GetReflectedVariables()) {
                    if (var.Name == name) {
                        if (var.Type == ReflectableType::Float && val.type() == typeid(float)) *(float*)var.Data = std::any_cast<float>(val);
                        else if (var.Type == ReflectableType::Int && val.type() == typeid(int)) *(int*)var.Data = std::any_cast<int>(val);
                        else if (var.Type == ReflectableType::Bool && val.type() == typeid(bool)) *(bool*)var.Data = std::any_cast<bool>(val);
                        else if (var.Type == ReflectableType::Vec3 && val.type() == typeid(glm::vec3)) *(glm::vec3*)var.Data = std::any_cast<glm::vec3>(val);
                        else if (var.Type == ReflectableType::Vec4 && val.type() == typeid(glm::vec4)) *(glm::vec4*)var.Data = std::any_cast<glm::vec4>(val);
                        else if (var.Type == ReflectableType::String && val.type() == typeid(std::string)) *(std::string*)var.Data = std::any_cast<std::string>(val);
                    }
                }
            }
        }
    }

    void Scene::MarkSceneTransformDirty() {
        m_Impl->m_TransformRevision++;
        m_Impl->m_SceneTransformDirty = true;
    }

    void Scene::Impl::OnTransformComponentConstruct(entt::registry&, entt::entity entity) {
        Owner->MarkTransformDirty(entity);
    }

    void Scene::Impl::OnTransformComponentDestroy(entt::registry&, entt::entity entity) {
        Owner->MarkTransformDirty(entity);
    }

    void Scene::Impl::OnTransformComponentUpdate(entt::registry&, entt::entity entity) {
        Owner->MarkTransformDirty(entity);
    }

    void Scene::Impl::OnMeshComponentConstruct(entt::registry&, entt::entity) {
        Owner->MarkSceneTransformDirty();
    }

    void Scene::Impl::OnMeshComponentDestroy(entt::registry&, entt::entity) {
        Owner->MarkSceneTransformDirty();
    }

    void Scene::Impl::OnMeshComponentUpdate(entt::registry&, entt::entity) {
        Owner->MarkSceneTransformDirty();
    }

    void Scene::Impl::OnRigidbodyComponentDestroy(entt::registry&, entt::entity entity) {
        if (auto* pw = Owner->GetPhysicsWorld()) {
            pw->DestroyBody((uint32_t)entity);
        }
    }

    void Scene::Impl::OnRigidbody2DComponentDestroy(entt::registry&, entt::entity entity) {
        if (auto* pw = Owner->GetPhysicsWorld()) {
            pw->DestroyBody((uint32_t)entity);
        }
    }

    struct HierarchyDepthGuard {
        uint32_t& Depth;
        HierarchyDepthGuard(uint32_t& depth) : Depth(depth) { ++Depth; }
        ~HierarchyDepthGuard() { --Depth; }
    };

    void Scene::MarkTransformDirty(entt::entity entity) {
        if (!m_Registry.valid(entity)) return;

        static thread_local uint32_t s_DirtyDepth = 0;
        if (s_DirtyDepth >= 128) return;
        HierarchyDepthGuard depthGuard(s_DirtyDepth);

        if (auto* tc = m_Registry.try_get<TransformComponent>(entity)) {
            tc->IsWorldDirty = true;
            tc->DirtyTick++;
        }
        MarkSceneTransformDirty();
        if (auto* rc = m_Registry.try_get<RelationshipComponent>(entity)) {
            entt::entity child = rc->FirstChild;
            int safetyDepth = 0;
            while (child != entt::null && m_Registry.valid(child) && safetyDepth < 256) {
                if (child != entity) {
                    MarkTransformDirty(child);
                }
                if (auto* childRc = m_Registry.try_get<RelationshipComponent>(child)) {
                    child = childRc->NextSibling;
                } else {
                    break;
                }
                safetyDepth++;
            }
        }
    }

    glm::mat4 Scene::GetWorldTransform(entt::entity entity) {
        if (!m_Registry.valid(entity)) return glm::mat4(1.0f);
        auto* pTc = m_Registry.try_get<TransformComponent>(entity);
        if (!pTc) return glm::mat4(1.0f);
        auto& tc = *pTc;

        static thread_local uint32_t s_WorldTransformDepth = 0;
        if (s_WorldTransformDepth >= 128) {
            ENG_CORE_ERROR("Scene: Max hierarchy depth (128) exceeded or cyclic parenting detected at entity {} in GetWorldTransform!", (uint32_t)entity);
            return tc.IsLocalDirty() ? tc.GetTransform() : tc.CachedLocalTransform;
        }
        HierarchyDepthGuard depthGuard(s_WorldTransformDepth);

        if (tc.IsLocalDirty()) {
            MarkTransformDirty(entity);
        }

        entt::entity parent = entt::null;
        if (m_Registry.all_of<RelationshipComponent>(entity)) {
            parent = m_Registry.get<RelationshipComponent>(entity).Parent;
        }

        if (parent == entity) {
            ENG_CORE_ERROR("Scene: Entity {} is parented to itself! Breaking cycle.", (uint32_t)entity);
            parent = entt::null;
        }

        if (parent != entt::null && m_Registry.valid(parent)) {
            bool ancestorDirty = false;
            entt::entity curr = parent;
            int safety = 0;
            bool cycleDetected = false;
            while (curr != entt::null && m_Registry.valid(curr) && safety < 128) {
                if (curr == entity) {
                    cycleDetected = true;
                    break;
                }
                auto* currTc = m_Registry.try_get<TransformComponent>(curr);
                if (currTc && (currTc->IsWorldDirty || currTc->IsLocalDirty())) {
                    ancestorDirty = true;
                }
                if (auto* currRc = m_Registry.try_get<RelationshipComponent>(curr)) {
                    curr = currRc->Parent;
                } else {
                    break;
                }
                safety++;
            }

            if (safety >= 128 || cycleDetected) {
                ENG_CORE_ERROR("Scene: Circular parenting or excessive hierarchy depth detected at entity {}! Breaking hierarchy.", (uint32_t)entity);
                parent = entt::null;
            } else {
                if (ancestorDirty) {
                    tc.IsWorldDirty = true;
                }

                if (!tc.IsWorldDirty) {
                    return tc.CachedWorldTransform;
                }

                glm::mat4 parentWorld = GetWorldTransform(parent);

                if (tc.IsLocalDirty() || !tc.Initialized) {
                    tc.CachedLocalTransform = tc.GetTransform();
                    tc.LastCheckedTranslation = tc.Translation;
                    tc.LastCheckedRotation = tc.Rotation;
                    tc.LastCheckedScale = tc.Scale;
                    tc.Initialized = true;
                }

                tc.CachedWorldTransform = parentWorld * tc.CachedLocalTransform;
                tc.IsWorldDirty = false;
                return tc.CachedWorldTransform;
            }
        }

        if (!tc.IsWorldDirty) {
            return tc.CachedWorldTransform;
        }

        tc.CachedLocalTransform = tc.GetTransform();
        tc.LastCheckedTranslation = tc.Translation;
        tc.LastCheckedRotation = tc.Rotation;
        tc.LastCheckedScale = tc.Scale;
        tc.Initialized = true;

        tc.CachedWorldTransform = tc.CachedLocalTransform;
        tc.IsWorldDirty = false;
        return tc.CachedWorldTransform;
    }

    glm::mat4 Scene::GetRenderTransform(entt::entity entity) {
        if (!m_Registry.valid(entity)) return glm::mat4(1.0f);
        if (auto* tc = m_Registry.try_get<TransformComponent>(entity)) {
            if (tc->CachedRenderFrame != 0) {
                return tc->CachedRenderTransform;
            }
        }
        return GetWorldTransform(entity);
    }

    glm::mat4 Scene::GetInterpolatedWorldTransform(entt::entity entity, float alpha) {
        if (!m_Registry.valid(entity)) return glm::mat4(1.0f);
        if (alpha >= 0.9999f) {
            return GetWorldTransform(entity);
        }

        static thread_local uint32_t s_InterpTransformDepth = 0;
        if (s_InterpTransformDepth >= 128) {
            ENG_CORE_ERROR("Scene: Max hierarchy depth (128) exceeded or cyclic parenting in GetInterpolatedWorldTransform!");
            return m_Registry.get<TransformComponent>(entity).GetInterpolatedTransform(alpha);
        }
        HierarchyDepthGuard depthGuard(s_InterpTransformDepth);

        const auto& tc = m_Registry.get<TransformComponent>(entity);
        glm::mat4 local = tc.HasMovedSincePrevFrame()
            ? tc.GetInterpolatedTransform(alpha)
            : (tc.IsLocalDirty() ? tc.GetTransform() : tc.CachedLocalTransform);
        if (m_Registry.all_of<RelationshipComponent>(entity)) {
            auto parent = m_Registry.get<RelationshipComponent>(entity).Parent;
            if (parent != entt::null && m_Registry.valid(parent) && parent != entity) {
                return GetInterpolatedWorldTransform(parent, alpha) * local;
            }
        }
        return local;
    }
}
