#include "Engivix/Core/SceneManager.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/ComponentRegistry.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Input.h"
#include <filesystem>

namespace Engivix {

    SceneManager::SceneManager() {
        m_ActiveScene = std::make_shared<Scene>();
    }

    void SceneManager::SetDirty(bool dirty) {
        if (m_IsSceneDirty != dirty) {
            m_IsSceneDirty = dirty;
            if (m_OnSceneMetadataChanged) m_OnSceneMetadataChanged();
        }
    }

    void SceneManager::NewScene(const NewSceneOptions& options) {
        auto newScene = std::make_shared<Scene>();

        bool is2D = options.Is2D.has_value() ? options.Is2D.value() : false;

        // Determine save path
        std::filesystem::path saveDir;
        if (!options.SavePath.empty()) {
            saveDir = std::filesystem::path(options.SavePath);
        }

        std::string activeLevelPath;
        if (!saveDir.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(saveDir, ec);
            std::filesystem::path filePath = saveDir / (options.Name + ".exlvl");
            int counter = 1;
            while (std::filesystem::exists(filePath, ec) && !ec) {
                filePath = saveDir / (options.Name + "_" + std::to_string(counter++) + ".exlvl");
            }
            activeLevelPath = filePath.string();
        }

        if (options.Template == LevelTemplate::Blank) {
            newScene->SetSkyEnabled(false);
            // UE5-style Blank Level: completely empty scene, no default lights, no default cube, no sky
        } else {
            newScene->SetSkyEnabled(options.EnableSky);
            // Default entities
            auto camera = newScene->CreateEntity(is2D ? "Main Camera" : "3D Main Camera");
            auto& camTrans = camera.GetComponent<TransformComponent>();
            camTrans.Translation = glm::vec3{ 0.0f, 2.0f, is2D ? 0.0f : 10.0f };
            auto& camComp = camera.AddComponent<CameraComponent>();
            camComp.Primary = true;
            if (!is2D) {
                camComp.ProjectionType = CameraProjectionType::Perspective;
                camComp.PerspFOV = glm::radians(60.0f);
                camComp.PerspNear = 0.1f;
                camComp.PerspFar = 1000.0f;
                camTrans.Rotation.x = glm::radians(-10.0f);
            } else {
                camComp.ProjectionType = CameraProjectionType::Orthographic;
                camComp.OrthoSize = 5.0f;
            }

            if (!is2D) {
                if (options.EnableLighting) {
                    auto dirLight = newScene->CreateEntity("Directional Light");
                    auto& lightTrans = dirLight.GetComponent<TransformComponent>();
                    lightTrans.Translation = glm::vec3{ 0, 10, 0 };
                    lightTrans.Rotation = { glm::radians(-45.0f), glm::radians(45.0f), 0.0f };
                    dirLight.AddComponent<DirectionalLightComponent>();
                }

                auto box = newScene->CreateEntity("Default Cube");
                auto& boxTrans = box.GetComponent<TransformComponent>();
                boxTrans.Translation = glm::vec3{ 0, 0, 0 };
                auto& mrc = box.AddComponent<MeshRendererComponent>();
                mrc.MeshData = AssetManager::ImportAsset("EngineContent/models/Cube.glb");
                mrc.Material = AssetManager::ImportAsset("EngineContent/materials/Default.exmat");
            }
        }

        // Auto-save to disk so the scene file exists immediately
        if (!activeLevelPath.empty()) {
            SceneSerializer serializer(newScene);
            serializer.Serialize(activeLevelPath);
            ENG_CORE_INFO("New scene saved to: {}", activeLevelPath);
        }

        bool isPlaying = false;
        {
            std::lock_guard lock(m_Mutex);
            isPlaying = (m_SceneState == SceneState::Play);
        }

        if (isPlaying && Application::HasInstance()) {
            Application::Get().SubmitPostFrameTask([this, newScene, activeLevelPath]() {
                SetActiveScene(newScene);
                {
                    std::lock_guard lock(m_Mutex);
                    m_ActiveLevelPath = activeLevelPath;
                }
                SetDirty(false);
                if (m_OnSceneMetadataChanged) m_OnSceneMetadataChanged();
            });
        } else {
            SetActiveScene(newScene);
            {
                std::lock_guard lock(m_Mutex);
                m_ActiveLevelPath = activeLevelPath;
            }
            SetDirty(false);
            if (m_OnSceneMetadataChanged) m_OnSceneMetadataChanged();
        }
    }

    bool SceneManager::LoadScene(const std::string& path) {
        std::shared_ptr<Scene> newScene = std::make_shared<Scene>();
        SceneSerializer serializer(newScene);
        if (serializer.Deserialize(path)) {
            bool isPlaying = false;
            {
                std::lock_guard lock(m_Mutex);
                isPlaying = (m_SceneState == SceneState::Play);
            }

            if (isPlaying) {
                auto applyPlayLoad = [this, newScene, path]() {
                    std::shared_ptr<Scene> prevScene = m_ActiveScene;
                    Input::SetCursorMode(CursorMode::Normal);
                    if (prevScene) {
                        prevScene->OnRuntimeStop();
                    }
                    SetActiveScene(newScene);
                    {
                        std::lock_guard lock(m_Mutex);
                        m_ActiveLevelPath = path;
                    }
                    SetDirty(false);
                    if (newScene) {
                        newScene->OnRuntimeStart();
                    }
                    if (m_OnSceneMetadataChanged) m_OnSceneMetadataChanged();
                };
                if (Application::HasInstance()) {
                    Application::Get().SubmitPostFrameTask(std::move(applyPlayLoad));
                } else {
                    applyPlayLoad();
                }
            } else {
                SetActiveScene(newScene);
                {
                    std::lock_guard lock(m_Mutex);
                    m_ActiveLevelPath = path;
                }
                SetDirty(false);
                if (m_OnSceneMetadataChanged) m_OnSceneMetadataChanged();
            }
            return true;
        }
        return false;
    }

    void SceneManager::SetActiveLevelPath(const std::string& path) {
        {
            std::lock_guard lock(m_Mutex);
            m_ActiveLevelPath = path;
        }
        if (m_OnSceneMetadataChanged) m_OnSceneMetadataChanged();
    }

    void SceneManager::SaveScene() {
        std::string activePath;
        {
            std::lock_guard lock(m_Mutex);
            activePath = m_ActiveLevelPath;
        }
        if (!activePath.empty()) {
            SaveSceneAs(activePath);
        }
    }

    void SceneManager::SaveSceneAs(const std::string& path) {
        SceneSerializer serializer(m_ActiveScene);
        serializer.Serialize(path);
        {
            std::lock_guard lock(m_Mutex);
            m_ActiveLevelPath = path;
        }
        SetDirty(false);
        if (m_OnSceneMetadataChanged) m_OnSceneMetadataChanged();
    }

    void SceneManager::OnScenePlay() {
        std::shared_ptr<Scene> sourceScene;
        {
            std::lock_guard lock(m_Mutex);
            if (m_SceneState == SceneState::Play || !m_ActiveScene) {
                return;
            }
            m_SceneState = SceneState::Play;
            m_EditorScene = m_ActiveScene;
            sourceScene = m_ActiveScene;
            m_SimulationModifiedEntities.clear();
        }
        SetCurrentlyTickingScene(nullptr);
        // Keep cursor unlocked by default so UI controls (Stop/Keep Entity/RMB orbit) remain accessible;
        // FPS/3rd-person scripts that need mouse lock request CursorMode::Locked during OnCreate().
        Input::SetCursorMode(CursorMode::Normal);
        SetActiveScene(Scene::Copy(sourceScene));
        if (m_ActiveScene) {
            m_ActiveScene->OnRuntimeStart();
        }
    }

    static thread_local Scene* s_CurrentlyTickingScene = nullptr;

    void SceneManager::OnSceneStop() {
        std::shared_ptr<Scene> runtimeScene;
        std::shared_ptr<Scene> editorScene;
        {
            std::lock_guard lock(m_Mutex);
            if (m_SceneState != SceneState::Play) {
                Input::SetCursorMode(CursorMode::Normal);
                return;
            }
            m_SceneState = SceneState::Edit;
            m_SimulationModifiedEntities.clear();
            runtimeScene = m_ActiveScene;
            editorScene = m_EditorScene;
        }
        SetCurrentlyTickingScene(nullptr);
        Input::SetCursorMode(CursorMode::Normal);
        if (runtimeScene) {
            runtimeScene->OnRuntimeStop();
        }
        ClearSceneStack();
        if (editorScene) {
            SetActiveScene(editorScene);
        }
        {
            std::lock_guard lock(m_Mutex);
            m_EditorScene = nullptr;
        }
    }

    bool SceneManager::KeepSimulationChanges(Entity runtimeEntity) {
        std::lock_guard lock(m_Mutex);
        if (m_SceneState != SceneState::Play || !m_EditorScene || !runtimeEntity || !m_ActiveScene) {
            return false;
        }

        UUID uuid = runtimeEntity.GetUUID();
        if (uuid == 0) return false;

        Entity editorEntity = m_EditorScene->FindEntityByUUID(uuid);
        if (!editorEntity) {
            std::string tag = runtimeEntity.HasComponent<TagComponent>() ? runtimeEntity.GetComponent<TagComponent>().Tag : "Entity";
            editorEntity = m_EditorScene->CreateEntityWithUUID(uuid, tag);
        }

        ForEachComponent(AllComponents{}, [&]<typename T>() {
            if constexpr (std::is_same_v<T, IDComponent>) {
                // Keep existing UUID
                return;
            } else if constexpr (std::is_same_v<T, RelationshipComponent>) {
                if (runtimeEntity.HasComponent<RelationshipComponent>()) {
                    RelationshipComponent relationship = runtimeEntity.GetComponent<RelationshipComponent>();
                    const auto& runtimeRegistry = m_ActiveScene->GetRegistry();
                    auto remapRuntimeHandle = [&](entt::entity runtimeHandle) -> entt::entity {
                        if (runtimeHandle == entt::null || !runtimeRegistry.valid(runtimeHandle) ||
                            !runtimeRegistry.all_of<IDComponent>(runtimeHandle)) {
                            return entt::null;
                        }

                        const UUID relatedUUID = runtimeRegistry.get<IDComponent>(runtimeHandle).ID;
                        if (static_cast<uint64_t>(relatedUUID) == 0) return entt::null;

                        Entity editorRelatedEntity = m_EditorScene->FindEntityByUUID(relatedUUID);
                        return editorRelatedEntity ? editorRelatedEntity.GetHandle() : entt::null;
                    };

                    relationship.Parent = remapRuntimeHandle(relationship.Parent);
                    relationship.FirstChild = remapRuntimeHandle(relationship.FirstChild);
                    relationship.PrevSibling = remapRuntimeHandle(relationship.PrevSibling);
                    relationship.NextSibling = remapRuntimeHandle(relationship.NextSibling);
                    editorEntity.AddOrReplaceComponent<RelationshipComponent>(relationship);
                }
            } else if constexpr (std::is_same_v<T, NativeScriptComponent>) {
                if (runtimeEntity.HasComponent<NativeScriptComponent>()) {
                    auto& srcNsc = runtimeEntity.GetComponent<NativeScriptComponent>();
                    auto& dstNsc = editorEntity.AddOrReplaceComponent<NativeScriptComponent>();
                    dstNsc.ScriptName = srcNsc.ScriptName;
                    dstNsc.InstantiateScript = srcNsc.InstantiateScript;
                    dstNsc.DestroyScript = srcNsc.DestroyScript;
                    dstNsc.Instance = nullptr;
                } else if (editorEntity.HasComponent<NativeScriptComponent>()) {
                    editorEntity.RemoveComponent<NativeScriptComponent>();
                }
            } else if constexpr (std::is_same_v<T, RigidbodyComponent>) {
                if (runtimeEntity.HasComponent<RigidbodyComponent>()) {
                    auto srcRb = runtimeEntity.GetComponent<RigidbodyComponent>();
                    srcRb.RuntimeBodyID = 0xffffffff;
                    editorEntity.AddOrReplaceComponent<RigidbodyComponent>(srcRb);
                } else if (editorEntity.HasComponent<RigidbodyComponent>()) {
                    editorEntity.RemoveComponent<RigidbodyComponent>();
                }
            } else if constexpr (std::is_same_v<T, CharacterControllerComponent>) {
                if (runtimeEntity.HasComponent<CharacterControllerComponent>()) {
                    auto srcCc = runtimeEntity.GetComponent<CharacterControllerComponent>();
                    srcCc.RuntimeCharacter = nullptr;
                    editorEntity.AddOrReplaceComponent<CharacterControllerComponent>(srcCc);
                } else if (editorEntity.HasComponent<CharacterControllerComponent>()) {
                    editorEntity.RemoveComponent<CharacterControllerComponent>();
                }
            } else {
                if (runtimeEntity.HasComponent<T>()) {
                    editorEntity.AddOrReplaceComponent<T>(runtimeEntity.GetComponent<T>());
                } else if (editorEntity.HasComponent<T>()) {
                    editorEntity.RemoveComponent<T>();
                }
            }
        });

        m_IsSceneDirty = true;
        m_SimulationModifiedEntities.erase(uuid);
        if (m_OnSceneMetadataChanged) m_OnSceneMetadataChanged();
        return true;
    }

    size_t SceneManager::KeepAllSimulationChanges() {
        std::lock_guard lock(m_Mutex);
        if (m_SceneState != SceneState::Play || !m_EditorScene || !m_ActiveScene) {
            return 0;
        }

        std::vector<UUID> toKeep(m_SimulationModifiedEntities.begin(), m_SimulationModifiedEntities.end());
        size_t count = 0;
        for (UUID id : toKeep) {
            Entity runtimeEnt = m_ActiveScene->FindEntityByUUID(id);
            if (runtimeEnt) {
                if (KeepSimulationChanges(runtimeEnt)) {
                    count++;
                }
            }
        }
        m_SimulationModifiedEntities.clear();
        return count;
    }

    void SceneManager::SetOnEntityCreatedCallback(const std::function<void(Entity)>& callback) {
        m_OnEntityCreated = callback;
        if (m_ActiveScene) m_ActiveScene->SetOnEntityCreatedCallback(m_OnEntityCreated);
    }

    void SceneManager::SetOnEntityDestroyedCallback(const std::function<void(Entity)>& callback) {
        m_OnEntityDestroyed = callback;
        if (m_ActiveScene) m_ActiveScene->SetOnEntityDestroyedCallback(m_OnEntityDestroyed);
    }

    void SceneManager::SetActiveScene(std::shared_ptr<Scene> scene) {
        m_ActiveScene = scene;
        if (m_ActiveScene) {
            if (m_OnEntityCreated) m_ActiveScene->SetOnEntityCreatedCallback(m_OnEntityCreated);
            if (m_OnEntityDestroyed) m_ActiveScene->SetOnEntityDestroyedCallback(m_OnEntityDestroyed);
        }
    }

    // ────── Scene Stack API ──────

    void SceneManager::PushScene(std::shared_ptr<Scene> scene, bool isAdditive, bool blockUpdate, bool blockInput) {
        if (!scene) return;
        
        {
            std::lock_guard lock(m_Mutex);
            m_SceneStack.push_back({ scene, isAdditive, blockUpdate, blockInput });
        }

        if (GetState() == SceneState::Play) {
            scene->OnRuntimeStart();
        }
        ENG_CORE_INFO("SceneManager: Pushed scene to stack. Stack size: {}", GetSceneStack().size());
    }

    std::shared_ptr<Scene> SceneManager::PopScene() {
        std::shared_ptr<Scene> poppedScene;
        {
            std::lock_guard lock(m_Mutex);
            if (m_SceneStack.empty()) return nullptr;
            
            poppedScene = m_SceneStack.back().SceneInstance;
            m_SceneStack.pop_back();
        }

        if (GetState() == SceneState::Play && poppedScene) {
            poppedScene->OnRuntimeStop();
        }
        ENG_CORE_INFO("SceneManager: Popped scene from stack. Remaining size: {}", GetSceneStack().size());
        return poppedScene;
    }

    void SceneManager::ClearSceneStack() {
        std::vector<std::shared_ptr<Scene>> toStop;
        {
            std::lock_guard lock(m_Mutex);
            for (auto& entry : m_SceneStack) {
                toStop.push_back(entry.SceneInstance);
            }
            m_SceneStack.clear();
        }

        if (GetState() == SceneState::Play) {
            for (auto& scene : toStop) {
                if (scene) scene->OnRuntimeStop();
            }
        }
        ENG_CORE_INFO("SceneManager: Cleared scene stack.");
    }

    std::vector<SceneStackEntry> SceneManager::GetSceneStack() const {
        std::lock_guard lock(m_Mutex);
        return m_SceneStack;
    }

    // ────── Ticking Scene & Input Blocking ──────

    void SceneManager::SetCurrentlyTickingScene(Scene* scene) {
        s_CurrentlyTickingScene = scene;
    }

    Scene* SceneManager::GetCurrentlyTickingScene() {
        return s_CurrentlyTickingScene;
    }

    bool SceneManager::IsInputBlockedForCurrentlyTickingScene() const {
        return IsInputBlocked(GetCurrentlyTickingScene());
    }

    bool SceneManager::IsInputBlocked(const Scene* scene) const {
        if (!scene) return false;

        std::lock_guard lock(m_Mutex);
        if (m_SceneStack.empty()) return false;

        // If 'scene' is the base active scene:
        if (scene == m_ActiveScene.get()) {
            for (const auto& entry : m_SceneStack) {
                if (entry.BlockInput) return true;
            }
            return false;
        }

        // If 'scene' is in the stack:
        int targetIdx = -1;
        for (int i = 0; i < (int)m_SceneStack.size(); i++) {
            if (m_SceneStack[i].SceneInstance.get() == scene) {
                targetIdx = i;
                break;
            }
        }

        if (targetIdx == -1) return false;

        // Check if any scene above targetIdx blocks input:
        for (int i = targetIdx + 1; i < (int)m_SceneStack.size(); i++) {
            if (m_SceneStack[i].BlockInput) return true;
        }

        return false;
    }

}
