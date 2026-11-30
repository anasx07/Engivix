#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/SceneState.h"
#include <memory>
#include <string>
#include <functional>
#include <optional>
#include <mutex>
#include <unordered_set>

namespace Engivix {

    enum class LevelTemplate {
        Standard = 0,
        Blank = 1
    };

    struct NewSceneOptions {
        std::string Name = "New Level";
        std::string SavePath;
        std::optional<bool> Is2D;
        LevelTemplate Template = LevelTemplate::Standard;
        bool EnableLighting = true;
        bool EnableSky = true;
        bool EnableGrid = true;
    };

    struct SceneStackEntry {
        std::shared_ptr<Scene> SceneInstance;
        bool IsAdditive = false;
        bool BlockUpdate = false;
        bool BlockInput = false;
    };

    class ENGIVIX_API SceneManager {
    public:
        SceneManager();
        ~SceneManager() = default;

        std::shared_ptr<Scene> GetActiveScene() {
            std::lock_guard lock(m_Mutex);
            if (!m_SceneStack.empty()) {
                return m_SceneStack.back().SceneInstance;
            }
            return m_ActiveScene;
        }
        void SetActiveLevelPath(const std::string& path);
        std::string GetActiveLevelPath() const {
            std::lock_guard lock(m_Mutex);
            return m_ActiveLevelPath;
        }
        SceneState GetState() const {
            std::lock_guard lock(m_Mutex);
            return m_SceneState;
        }
        bool IsPlaying() const {
            std::lock_guard lock(m_Mutex);
            return m_SceneState == SceneState::Play;
        }
        
        bool IsDirty() const {
            std::lock_guard lock(m_Mutex);
            return m_IsSceneDirty;
        }
        void SetDirty(bool dirty);

        void NewScene(const NewSceneOptions& options = NewSceneOptions());
        bool LoadScene(const std::string& path);
        void SaveScene();
        void SaveSceneAs(const std::string& path);

        void OnScenePlay();
        void OnSceneStop();

        // ────── Simulation Changes API ──────
        std::shared_ptr<Scene> GetEditorScene() const {
            std::lock_guard lock(m_Mutex);
            return m_EditorScene;
        }

        void MarkSimulationEntityModified(UUID entityID) {
            std::lock_guard lock(m_Mutex);
            if (m_SceneState == SceneState::Play && entityID != 0) {
                m_SimulationModifiedEntities.insert(entityID);
            }
        }

        std::unordered_set<UUID> GetSimulationModifiedEntities() const {
            std::lock_guard lock(m_Mutex);
            return m_SimulationModifiedEntities;
        }

        bool HasSimulationChanges() const {
            std::lock_guard lock(m_Mutex);
            return !m_SimulationModifiedEntities.empty();
        }

        void ClearSimulationChanges() {
            std::lock_guard lock(m_Mutex);
            m_SimulationModifiedEntities.clear();
        }

        bool KeepSimulationChanges(Entity runtimeEntity);
        size_t KeepAllSimulationChanges();

        void SetOnEntityCreatedCallback(const std::function<void(Entity)>& callback);
        void SetOnEntityDestroyedCallback(const std::function<void(Entity)>& callback);
        void SetOnSceneMetadataChangedCallback(const std::function<void()>& callback) { m_OnSceneMetadataChanged = callback; }

        void SetActiveScene(std::shared_ptr<Scene> scene);

        // ────── Scene Stack API ──────
        void PushScene(std::shared_ptr<Scene> scene, bool isAdditive = true, bool blockUpdate = true, bool blockInput = true);
        std::shared_ptr<Scene> PopScene();
        void ClearSceneStack();
        const std::vector<SceneStackEntry>& GetSceneStack() const;

        // ────── Ticking Scene & Input Blocking tracking ──────
        static void SetCurrentlyTickingScene(Scene* scene);
        static Scene* GetCurrentlyTickingScene();
        bool IsInputBlockedForCurrentlyTickingScene() const;
        bool IsInputBlocked(const Scene* scene) const;

    private:
        mutable std::recursive_mutex m_Mutex;
        std::shared_ptr<Scene> m_ActiveScene;
        std::shared_ptr<Scene> m_EditorScene;
        std::string m_ActiveLevelPath;
        SceneState m_SceneState = SceneState::Edit;
        bool m_IsSceneDirty = false;
        std::unordered_set<UUID> m_SimulationModifiedEntities;

        std::vector<SceneStackEntry> m_SceneStack;

        std::function<void(Entity)> m_OnEntityCreated;
        std::function<void(Entity)> m_OnEntityDestroyed;
        std::function<void()> m_OnSceneMetadataChanged;
    };

}
