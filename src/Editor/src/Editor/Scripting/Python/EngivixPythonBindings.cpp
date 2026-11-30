#ifdef ENG_ENABLE_PYTHON
#include <pybind11/embed.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "EditorApp.h"
#include "Editor/ProjectManager.h"
#include "Editor/Scripting/Python/PythonEngine.h"
#include "Editor/Panels/KimodoPanel/KimodoMotionPanel.h"

namespace py = pybind11;

namespace Engivix {

    struct PyEntityWrapper {
        mutable Entity entity;

        PyEntityWrapper() = default;
        PyEntityWrapper(Entity e) : entity(e) {}

        bool IsValid() const { return entity.IsValid(); }

        std::string GetName() const {
            if (!entity.IsValid() || !entity.HasComponent<TagComponent>()) return "";
            return entity.GetComponent<TagComponent>().Tag;
        }

        void SetName(const std::string& name) {
            if (!entity.IsValid()) return;
            if (entity.HasComponent<TagComponent>()) {
                entity.GetComponent<TagComponent>().Tag = name;
            } else {
                entity.AddComponent<TagComponent>(name);
            }
        }

        uint64_t GetID() const {
            if (!entity.IsValid() || !entity.HasComponent<IDComponent>()) return 0;
            return static_cast<uint64_t>(entity.GetComponent<IDComponent>().ID);
        }

        std::tuple<float, float, float> GetPosition() const {
            if (!entity.IsValid() || !entity.HasComponent<TransformComponent>()) return { 0.f, 0.f, 0.f };
            const auto& t = entity.GetComponent<TransformComponent>().Translation;
            return { t.x, t.y, t.z };
        }

        void SetPosition(float x, float y, float z) {
            if (!entity.IsValid()) return;
            auto& tc = entity.HasComponent<TransformComponent>() ? entity.GetComponent<TransformComponent>() : entity.AddComponent<TransformComponent>();
            tc.Translation = { x, y, z };
        }

        std::tuple<float, float, float> GetRotation() const {
            if (!entity.IsValid() || !entity.HasComponent<TransformComponent>()) return { 0.f, 0.f, 0.f };
            const auto& r = entity.GetComponent<TransformComponent>().Rotation;
            return { r.x, r.y, r.z };
        }

        void SetRotation(float x, float y, float z) {
            if (!entity.IsValid()) return;
            auto& tc = entity.HasComponent<TransformComponent>() ? entity.GetComponent<TransformComponent>() : entity.AddComponent<TransformComponent>();
            tc.Rotation = { x, y, z };
        }

        std::tuple<float, float, float> GetScale() const {
            if (!entity.IsValid() || !entity.HasComponent<TransformComponent>()) return { 1.f, 1.f, 1.f };
            const auto& s = entity.GetComponent<TransformComponent>().Scale;
            return { s.x, s.y, s.z };
        }

        void SetScale(float x, float y, float z) {
            if (!entity.IsValid()) return;
            auto& tc = entity.HasComponent<TransformComponent>() ? entity.GetComponent<TransformComponent>() : entity.AddComponent<TransformComponent>();
            tc.Scale = { x, y, z };
        }

        bool AddStaticMesh(const std::string& meshPath) {
            if (!entity.IsValid()) return false;
            AssetHandle handle = AssetRegistry::GetHandleFromPath(meshPath);
            if (handle == 0) {
                handle = AssetManager::ImportAsset(meshPath);
            }
            auto& mr = entity.HasComponent<MeshRendererComponent>() ? entity.GetComponent<MeshRendererComponent>() : entity.AddComponent<MeshRendererComponent>();
            mr.MeshData = handle;
            return true;
        }

        bool AddPointLight(float r = 1.0f, float g = 1.0f, float b = 1.0f, float intensity = 1.0f, float radius = 10.0f) {
            if (!entity.IsValid()) return false;
            auto& pl = entity.HasComponent<PointLightComponent>() ? entity.GetComponent<PointLightComponent>() : entity.AddComponent<PointLightComponent>();
            pl.Color = { r, g, b };
            pl.Intensity = intensity;
            pl.Radius = radius;
            return true;
        }

        bool AddDirectionalLight(float r = 1.0f, float g = 1.0f, float b = 1.0f, float intensity = 1.0f) {
            if (!entity.IsValid()) return false;
            auto& dl = entity.HasComponent<DirectionalLightComponent>() ? entity.GetComponent<DirectionalLightComponent>() : entity.AddComponent<DirectionalLightComponent>();
            dl.Color = { r, g, b };
            dl.Intensity = intensity;
            return true;
        }

        void SetParent(const PyEntityWrapper& parent) {
            if (entity.IsValid() && parent.entity.IsValid()) {
                entity.SetParent(parent.entity);
            }
        }

        void Unparent() {
            if (entity.IsValid()) {
                entity.Unparent();
            }
        }

        bool PlayAnimation(const std::string& animPath, bool loop = true) {
            if (!entity.IsValid()) return false;
            auto& anim = entity.HasComponent<AnimatorComponent>() ? entity.GetComponent<AnimatorComponent>() : entity.AddComponent<AnimatorComponent>();

            std::string resolvedPath = animPath;
            if (resolvedPath.size() >= 7 && resolvedPath.substr(resolvedPath.size() - 7) == ".exanim") {
                std::string companionBvh = resolvedPath.substr(0, resolvedPath.size() - 7) + ".bvh";
                if (std::filesystem::exists(VFS::Resolve(companionBvh)) || std::filesystem::exists(companionBvh)) {
                    resolvedPath = companionBvh;
                }
            }

            anim.Play(resolvedPath, nullptr, loop);
            return true;
        }

        void Destroy() {
            if (entity.IsValid() && entity.GetScene()) {
                entity.GetScene()->DestroyEntity(entity);
            }
        }
    };

    struct PySceneWrapper {
        Scene* scene = nullptr;

        PySceneWrapper() = default;
        PySceneWrapper(Scene* s) : scene(s) {}

        bool IsValid() const { return scene != nullptr && Scene::IsSceneActive(scene); }

        PyEntityWrapper CreateEntity(const std::string& name = "Entity") {
            if (!IsValid()) return {};
            Entity e = scene->CreateEntity(name);
            return PyEntityWrapper(e);
        }

        void DestroyEntity(PyEntityWrapper e) {
            if (!IsValid() || !e.entity.IsValid()) return;
            scene->DestroyEntity(e.entity);
        }

        PyEntityWrapper FindEntity(const std::string& tag) {
            if (!IsValid()) return {};
            Entity e = scene->FindEntityByTag(tag);
            return PyEntityWrapper(e);
        }

        std::vector<PyEntityWrapper> FindEntities(const std::string& tag) {
            std::vector<PyEntityWrapper> result;
            if (!IsValid()) return result;
            for (auto e : scene->FindEntitiesByTag(tag)) {
                result.push_back(PyEntityWrapper(e));
            }
            return result;
        }

        void Clear() {
            if (IsValid()) scene->ClearEntities();
        }
    };

    static Scene* s_OverrideActiveScene = nullptr;

    PYBIND11_EMBEDDED_MODULE(engivix, m) {
        m.doc() = "Engivix Engine Python Scripting & Automation API";

        // Logging
        m.def("log", [](const std::string& msg) { ENG_INFO("[Python] {}", msg); });
        m.def("log_info", [](const std::string& msg) { ENG_INFO("[Python] {}", msg); });
        m.def("log_warn", [](const std::string& msg) { ENG_WARN("[Python] {}", msg); });
        m.def("log_error", [](const std::string& msg) { ENG_ERROR("[Python] {}", msg); });

        // Editor & Project functions
        m.def("get_active_scene", []() -> PySceneWrapper {
            if (s_OverrideActiveScene && Scene::IsSceneActive(s_OverrideActiveScene)) {
                return PySceneWrapper(s_OverrideActiveScene);
            }
            if (Application::HasInstance()) {
                auto s = Application::Get().GetActiveScene();
                return PySceneWrapper(s.get());
            }
            return PySceneWrapper(nullptr);
        });

        m.def("set_active_scene", [](PySceneWrapper s) {
            s_OverrideActiveScene = s.scene;
        });

        m.def("create_scene", []() -> PySceneWrapper {
            static std::vector<std::shared_ptr<Scene>> s_PythonScenes;
            auto s = std::make_shared<Scene>();
            s_PythonScenes.push_back(s);
            return PySceneWrapper(s.get());
        });

        m.def("save_scene", []() {
            if (Application::HasInstance()) {
                auto& app = static_cast<EditorApp&>(Application::Get());
                app.SaveScene();
            }
        });

        m.def("open_project", [](const std::string& path) {
            if (Application::HasInstance()) {
                auto& app = static_cast<EditorApp&>(Application::Get());
                app.OpenProject(path);
            }
        });

        m.def("get_project_path", []() -> std::string {
            if (Application::HasInstance()) {
                auto& app = static_cast<EditorApp&>(Application::Get());
                return app.GetProjectManager().GetActiveProjectPath();
            }
            return "";
        });

        m.def("get_project_name", []() -> std::string {
            if (Application::HasInstance()) {
                auto& app = static_cast<EditorApp&>(Application::Get());
                return app.GetProjectManager().GetProjectName();
            }
            return "";
        });

        m.def("resolve_vfs", [](const std::string& path) {
            return VFS::Resolve(path);
        });

        m.def("import_asset", [](const std::string& path) -> uint64_t {
            return static_cast<uint64_t>(AssetManager::ImportAsset(path));
        });

        // NVIDIA Kimodo Motion Diffusion Integration
        m.def("get_kimodo_models_dir", []() -> std::string {
            std::string resolved = VFS::Resolve("EngineContent/Models/AI/Kimodo");
            if (resolved.empty()) {
                resolved = (std::filesystem::current_path() / "EngineContent" / "Models" / "AI" / "Kimodo").lexically_normal().string();
            }
            std::error_code ec;
            std::filesystem::create_directories(resolved, ec);
            return resolved;
        });

        m.def("get_kimodo_scripts_dir", []() -> std::string {
            std::string resolved = VFS::Resolve("EngineContent/Scripts/Kimodo");
            if (resolved.empty()) {
                resolved = (std::filesystem::current_path() / "EngineContent" / "Scripts" / "Kimodo").lexically_normal().string();
            }
            std::error_code ec;
            std::filesystem::create_directories(resolved, ec);
            return resolved;
        });

        m.def("get_project_animations_dir", []() -> std::string {
            std::string projectDir = "";
            if (Application::HasInstance()) {
                auto* app = dynamic_cast<EditorApp*>(&Application::Get());
                if (app) {
                    std::string projPath = app->GetProjectManager().GetActiveProjectPath();
                    if (!projPath.empty()) {
                        std::filesystem::path p(projPath);
                        if (std::filesystem::is_directory(p)) {
                            projectDir = p.string();
                        } else if (p.has_parent_path()) {
                            projectDir = p.parent_path().string();
                        }
                    }
                }
            }

            if (!projectDir.empty()) {
                std::filesystem::path animDir = std::filesystem::path(projectDir) / "Content" / "Animations" / "Kimodo";
                std::error_code ec;
                std::filesystem::create_directories(animDir, ec);
                return animDir.lexically_normal().generic_string();
            }

            std::string resolved = VFS::Resolve("Content/Animations/Kimodo");
            if (!resolved.empty()) {
                std::error_code ec;
                std::filesystem::create_directories(resolved, ec);
                return std::filesystem::path(resolved).lexically_normal().generic_string();
            }

            std::filesystem::path fallback = std::filesystem::current_path() / "Content" / "Animations" / "Kimodo";
            std::error_code ec;
            std::filesystem::create_directories(fallback, ec);
            return fallback.lexically_normal().generic_string();
        });

        m.def("get_project_path", []() -> std::string {
            if (Application::HasInstance()) {
                auto* app = dynamic_cast<EditorApp*>(&Application::Get());
                if (app) {
                    return app->GetProjectManager().GetActiveProjectPath();
                }
            }
            return "";
        });

        m.def("report_download_progress", [](float pct, uint64_t downloaded, uint64_t total) {
            PythonEngine::ReportDownloadProgress(pct, downloaded, total);
            KimodoMotionPanel::ReportDownloadProgress(pct, downloaded, total);
        }, py::arg("pct"), py::arg("downloaded") = 0, py::arg("total") = 0);

        m.def("get_download_progress", []() {
            auto p = PythonEngine::GetDownloadProgress();
            py::dict d;
            d["pct"] = p.Pct;
            d["downloaded"] = p.DownloadedBytes;
            d["total"] = p.TotalBytes;
            d["is_downloading"] = p.IsDownloading;
            return d;
        });

        m.def("get_hf_token", []() -> std::string {
            return KimodoMotionPanel::GetHuggingFaceToken();
        });

        m.def("set_hf_token", [](const std::string& token) {
            KimodoMotionPanel::SetHuggingFaceToken(token);
        }, py::arg("token"));

        m.def("play_animation", [](uint64_t entity_id, const std::string& anim_path, bool loop) -> bool {
            if (!Application::HasInstance()) return false;
            auto scene = Application::Get().GetActiveScene();
            if (!scene) return false;
            Entity entity = scene->FindEntityByUUID(UUID(entity_id));
            if (!entity.IsValid()) {
                entt::entity handle = (entt::entity)entity_id;
                if (scene->GetRegistry().valid(handle)) {
                    entity = Entity(handle, scene.get());
                }
            }
            if (!entity.IsValid()) return false;
            PyEntityWrapper wrapper(entity);
            return wrapper.PlayAnimation(anim_path, loop);
        }, py::arg("entity_id"), py::arg("anim_path"), py::arg("loop") = true);

        // Entity wrapper
        py::class_<PyEntityWrapper>(m, "Entity")
            .def(py::init<>())
            .def_property_readonly("is_valid", &PyEntityWrapper::IsValid)
            .def_property("name", &PyEntityWrapper::GetName, &PyEntityWrapper::SetName)
            .def_property("tag", &PyEntityWrapper::GetName, &PyEntityWrapper::SetName)
            .def_property_readonly("id", &PyEntityWrapper::GetID)
            .def_property("position", &PyEntityWrapper::GetPosition, [](PyEntityWrapper& self, std::tuple<float, float, float> pos) {
                self.SetPosition(std::get<0>(pos), std::get<1>(pos), std::get<2>(pos));
            })
            .def_property("rotation", &PyEntityWrapper::GetRotation, [](PyEntityWrapper& self, std::tuple<float, float, float> rot) {
                self.SetRotation(std::get<0>(rot), std::get<1>(rot), std::get<2>(rot));
            })
            .def_property("scale", &PyEntityWrapper::GetScale, [](PyEntityWrapper& self, std::tuple<float, float, float> sc) {
                self.SetScale(std::get<0>(sc), std::get<1>(sc), std::get<2>(sc));
            })
            .def("set_position", &PyEntityWrapper::SetPosition, py::arg("x"), py::arg("y"), py::arg("z"))
            .def("get_position", &PyEntityWrapper::GetPosition)
            .def("set_rotation", &PyEntityWrapper::SetRotation, py::arg("x"), py::arg("y"), py::arg("z"))
            .def("get_rotation", &PyEntityWrapper::GetRotation)
            .def("set_scale", &PyEntityWrapper::SetScale, py::arg("x"), py::arg("y"), py::arg("z"))
            .def("get_scale", &PyEntityWrapper::GetScale)
            .def("add_static_mesh", &PyEntityWrapper::AddStaticMesh, py::arg("mesh_path"))
            .def("add_point_light", &PyEntityWrapper::AddPointLight, py::arg("r") = 1.0f, py::arg("g") = 1.0f, py::arg("b") = 1.0f, py::arg("intensity") = 1.0f, py::arg("radius") = 10.0f)
            .def("add_directional_light", &PyEntityWrapper::AddDirectionalLight, py::arg("r") = 1.0f, py::arg("g") = 1.0f, py::arg("b") = 1.0f, py::arg("intensity") = 1.0f)
            .def("play_animation", &PyEntityWrapper::PlayAnimation, py::arg("anim_path"), py::arg("loop") = true)
            .def("set_parent", &PyEntityWrapper::SetParent)
            .def("unparent", &PyEntityWrapper::Unparent)
            .def("destroy", &PyEntityWrapper::Destroy)
            .def("__repr__", [](const PyEntityWrapper& e) {
                return "<Engivix.Entity '" + e.GetName() + "' (Valid=" + std::string(e.IsValid() ? "True" : "False") + ")>";
            });

        // Scene wrapper
        py::class_<PySceneWrapper>(m, "Scene")
            .def(py::init<>())
            .def_property_readonly("is_valid", &PySceneWrapper::IsValid)
            .def("create_entity", &PySceneWrapper::CreateEntity, py::arg("name") = "Entity")
            .def("destroy_entity", &PySceneWrapper::DestroyEntity)
            .def("find_entity", &PySceneWrapper::FindEntity, py::arg("tag"))
            .def("find_entities", &PySceneWrapper::FindEntities, py::arg("tag"))
            .def("clear", &PySceneWrapper::Clear)
            .def("__repr__", [](const PySceneWrapper& s) {
                return "<Engivix.Scene (Valid=" + std::string(s.IsValid() ? "True" : "False") + ")>";
            });
    }

}
#endif
