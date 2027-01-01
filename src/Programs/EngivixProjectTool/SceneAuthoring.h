#pragma once

#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Gameplay/RoadSplineGenerator.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/MeshLODGenerator.h"
#include "Engivix/Renderer/ProceduralTextureGenerator.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/SceneSerializer.h"
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace Engivix::CLI {

    struct SceneAuthoringArgs {
        std::string ProjectPath;
        std::string LevelPath;
        std::string EntityTarget;   // tag or UUID for set-component / delete-entity / set-parent
        std::string Tag;            // tag name for add-entity / array-spawn prefix
        std::string ParentTarget;   // tag, UUID, or "none"
        std::string MeshPath;
        std::string MaterialPath;
        std::string ColliderSpec;   // "box[:trigger][:friction][:restitution]"
        std::string LightSpec;      // "point|spot|directional[:r,g,b][:intensity][:radius/range][:falloff][:inner][:outer]"
        std::string PlayerStartSpec;// "default" or "index=0:tag=Start:offset=0,0.55,0:target=PlayerCar:snap=1"
        std::string PosSpec;        // "x,y,z"
        std::string RotSpec;        // "rx,ry,rz" (degrees)
        std::string ScaleSpec;      // "sx,sy,sz"
        std::string StepSpec;       // "dx,dy,dz" for array-spawn
        int Count = 1;
        // Material creation options
        std::string MatName;
        std::string MatOutPath;
        std::string AlbedoSpec;     // "r,g,b[,a]"
        std::string EmissiveSpec;   // "r,g,b"
        float Metallic = 0.0f;
        float Roughness = 0.5f;
        float Opacity = 1.0f;
        float WorldUVScale = 0.0f;
        std::string BlendModeStr = "opaque";
        bool TwoSided = false;
        bool CastRTShadows = true;
        // Road spline options
        std::string RoadOutMesh;
        std::string RoadPointsSpec; // "x,y,z,bankDeg;..."
        float RoadWidth = 20.0f;
        int RoadSegments = 200;
        bool RoadClosed = true;
        // Procedural PBR texture generation options
        std::string TexPreset = "stone";
        std::string TexOutDir;
        std::string TexTintSpec;     // "r,g,b"
        uint32_t TexSize = 1024;
        uint32_t TexSeed = 1337;
        uint32_t TexTileRepeat = 1;
        float TexNormalStrength = 1.0f;
        float TexRoughnessScale = 1.0f;
        float TexWetness = 0.0f;
        bool TexGenerateORM = false;
        std::string TexCreateMaterialName;
    };

    inline std::string ToLowerStr(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    inline std::vector<std::string> SplitStr(const std::string& s, char delim) {
        std::vector<std::string> parts;
        std::stringstream ss(s);
        std::string item;
        while (std::getline(ss, item, delim)) {
            parts.push_back(item);
        }
        return parts;
    }

    inline bool ParseVec3(const std::string& s, glm::vec3& out) {
        auto p = SplitStr(s, ',');
        if (p.size() != 3) return false;
        try {
            out = glm::vec3(std::stof(p[0]), std::stof(p[1]), std::stof(p[2]));
            return true;
        } catch (...) {
            return false;
        }
    }

    inline bool ParseVec4(const std::string& s, glm::vec4& out) {
        auto p = SplitStr(s, ',');
        if (p.size() == 3) {
            try { out = glm::vec4(std::stof(p[0]), std::stof(p[1]), std::stof(p[2]), 1.0f); return true; } catch (...) { return false; }
        }
        if (p.size() == 4) {
            try { out = glm::vec4(std::stof(p[0]), std::stof(p[1]), std::stof(p[2]), std::stof(p[3])); return true; } catch (...) { return false; }
        }
        return false;
    }

    inline bool ResolveProjectAndLevel(const SceneAuthoringArgs& args, std::filesystem::path& outProjectRoot, std::filesystem::path& outLevelPath, std::string& outErr) {
        if (args.ProjectPath.empty()) {
            outErr = "Missing --project <path.exproj>";
            return false;
        }
        std::filesystem::path projFile(args.ProjectPath);
        if (!std::filesystem::exists(projFile)) {
            outErr = "Project file not found: " + args.ProjectPath;
            return false;
        }
        outProjectRoot = projFile.parent_path();
        VFS::SetActiveProjectRoot(outProjectRoot.generic_string());
        AssetRegistry::Initialize();

        std::string startupLevel = "Content/Levels/New Level.exlvl";
        try {
            std::ifstream pf(projFile);
            if (pf.is_open()) {
                nlohmann::json pj;
                pf >> pj;
                if (pj.contains("StartupLevel") && pj["StartupLevel"].is_string()) {
                    startupLevel = pj["StartupLevel"].get<std::string>();
                }
            }
        } catch (...) {}

        std::string targetLevel = !args.LevelPath.empty() ? args.LevelPath : startupLevel;
        std::filesystem::path lvl(targetLevel);
        if (!lvl.is_absolute()) {
            if (std::filesystem::exists(outProjectRoot / lvl)) {
                lvl = outProjectRoot / lvl;
            } else if (std::filesystem::exists(outProjectRoot / "Content" / "Levels" / lvl)) {
                lvl = outProjectRoot / "Content" / "Levels" / lvl;
            } else {
                lvl = outProjectRoot / lvl;
            }
        }
        outLevelPath = lvl.lexically_normal();
        return true;
    }

    inline void RegisterAssetSimple(AssetHandle handle, const std::string& path, AssetType type) {
        AssetMetadata meta;
        meta.Handle = handle;
        meta.FilePath = path;
        meta.Type = type;
        AssetRegistry::RegisterAsset(meta);
    }

    inline Entity FindEntityByTarget(const std::shared_ptr<Scene>& scene, const std::string& target) {
        if (!scene || target.empty()) return {};
        // Try numeric UUID first
        bool allDigits = std::all_of(target.begin(), target.end(), [](unsigned char c) { return std::isdigit(c); });
        if (allDigits && target.size() >= 10) {
            try {
                uint64_t uuidVal = std::stoull(target);
                Entity byId = scene->FindEntityByUUID(UUID(uuidVal));
                if (byId) return byId;
            } catch (...) {}
        }
        // Fallback: exact tag match
        auto view = scene->GetRegistry().view<TagComponent>();
        for (auto e : view) {
            if (view.get<TagComponent>(e).Tag == target) {
                return Entity(e, scene.get());
            }
        }
        return {};
    }

    inline AssetHandle ResolveAssetHandleFromPath(const std::filesystem::path& projectRoot, const std::string& rawPath) {
        if (rawPath.empty()) return 0;
        std::string norm = rawPath;
        std::replace(norm.begin(), norm.end(), '\\', '/');
        AssetHandle h = AssetRegistry::GetHandleFromPath(norm);
        if (h != 0) return h;

        std::filesystem::path absPath(norm);
        if (!absPath.is_absolute()) {
            absPath = projectRoot / norm;
        }
        if (std::filesystem::exists(absPath)) {
            h = AssetRegistry::GetHandleFromPath(absPath.generic_string());
            if (h != 0) return h;
            h = AssetManager::ImportAsset(absPath.generic_string());
            if (h != 0) return h;
        }
        // Stable deterministic fallback hash matching Engine convention for EngineContent / Content virtual paths
        std::string lower = ToLowerStr(norm);
        return static_cast<AssetHandle>(std::hash<std::string>{}(lower));
    }

    inline void ApplyEntityOptions(Entity ent, const std::filesystem::path& projectRoot, const SceneAuthoringArgs& args, const glm::vec3* posOverride = nullptr) {
        auto& tc = ent.GetComponent<TransformComponent>();
        if (posOverride) {
            tc.Translation = *posOverride;
        } else if (!args.PosSpec.empty()) {
            glm::vec3 p;
            if (ParseVec3(args.PosSpec, p)) tc.Translation = p;
        }
        if (!args.RotSpec.empty()) {
            glm::vec3 rDeg;
            if (ParseVec3(args.RotSpec, rDeg)) tc.Rotation = glm::radians(rDeg);
        }
        if (!args.ScaleSpec.empty()) {
            glm::vec3 s;
            if (ParseVec3(args.ScaleSpec, s)) tc.Scale = s;
        }

        if (!args.MeshPath.empty() || !args.MaterialPath.empty()) {
            auto& mrc = ent.HasComponent<MeshRendererComponent>()
                ? ent.GetComponent<MeshRendererComponent>()
                : ent.AddComponent<MeshRendererComponent>();
            if (!args.MeshPath.empty()) {
                mrc.MeshData = ResolveAssetHandleFromPath(projectRoot, args.MeshPath);
                if (mrc.MeshData != 0) {
                    std::string normMesh = args.MeshPath;
                    std::replace(normMesh.begin(), normMesh.end(), '\\', '/');
                    RegisterAssetSimple(mrc.MeshData, ToLowerStr(normMesh), AssetType::Mesh);
                }
            }
            if (!args.MaterialPath.empty()) {
                AssetHandle matH = ResolveAssetHandleFromPath(projectRoot, args.MaterialPath);
                if (matH != 0) {
                    std::string normMat = args.MaterialPath;
                    std::replace(normMat.begin(), normMat.end(), '\\', '/');
                    RegisterAssetSimple(matH, ToLowerStr(normMat), AssetType::Material);
                    mrc.SetMaterial(0, matH);
                }
            }
        }

        if (!args.ColliderSpec.empty()) {
            auto parts = SplitStr(args.ColliderSpec, ':');
            if (!parts.empty() && ToLowerStr(parts[0]) == "box") {
                auto& col = ent.HasComponent<BoxColliderComponent>()
                    ? ent.GetComponent<BoxColliderComponent>()
                    : ent.AddComponent<BoxColliderComponent>();
                col.Size = glm::vec3(0.5f);
                col.IsTrigger = false;
                for (size_t i = 1; i < parts.size(); ++i) {
                    std::string tok = ToLowerStr(parts[i]);
                    if (tok == "trigger") { col.IsTrigger = true; }
                    else if (tok.rfind("friction=", 0) == 0) { try { col.Friction = std::stof(tok.substr(9)); } catch (...) {} }
                    else if (tok.rfind("restitution=", 0) == 0) { try { col.Restitution = std::stof(tok.substr(12)); } catch (...) {} }
                }
            }
        }

        if (!args.LightSpec.empty()) {
            auto parts = SplitStr(args.LightSpec, ':');
            if (!parts.empty()) {
                std::string ltype = ToLowerStr(parts[0]);
                glm::vec3 color(1.0f);
                float intensity = 8.0f;
                float range = 18.0f;
                float falloff = 2.0f;
                float innerAngle = 20.0f;
                float outerAngle = 38.0f;
                for (size_t i = 1; i < parts.size(); ++i) {
                    std::string tok = ToLowerStr(parts[i]);
                    if (tok.rfind("color=", 0) == 0) ParseVec3(tok.substr(6), color);
                    else if (tok.rfind("intensity=", 0) == 0) { try { intensity = std::stof(tok.substr(10)); } catch (...) {} }
                    else if (tok.rfind("radius=", 0) == 0) { try { range = std::stof(tok.substr(7)); } catch (...) {} }
                    else if (tok.rfind("range=", 0) == 0) { try { range = std::stof(tok.substr(6)); } catch (...) {} }
                    else if (tok.rfind("falloff=", 0) == 0) { try { falloff = std::stof(tok.substr(8)); } catch (...) {} }
                    else if (tok.rfind("inner=", 0) == 0) { try { innerAngle = std::stof(tok.substr(6)); } catch (...) {} }
                    else if (tok.rfind("outer=", 0) == 0) { try { outerAngle = std::stof(tok.substr(6)); } catch (...) {} }
                }
                if (ltype == "point") {
                    auto& pl = ent.HasComponent<PointLightComponent>() ? ent.GetComponent<PointLightComponent>() : ent.AddComponent<PointLightComponent>();
                    pl.Color = color; pl.Intensity = intensity; pl.Radius = range; pl.Falloff = falloff; pl.CastShadows = false;
                } else if (ltype == "spot") {
                    auto& sl = ent.HasComponent<SpotLightComponent>() ? ent.GetComponent<SpotLightComponent>() : ent.AddComponent<SpotLightComponent>();
                    sl.Color = color; sl.Intensity = intensity; sl.Range = range; sl.Falloff = falloff;
                    sl.InnerAngle = innerAngle; sl.OuterAngle = outerAngle; sl.CastShadows = false;
                } else if (ltype == "directional") {
                    auto& dl = ent.HasComponent<DirectionalLightComponent>() ? ent.GetComponent<DirectionalLightComponent>() : ent.AddComponent<DirectionalLightComponent>();
                    dl.Color = color; dl.Intensity = intensity;
                }
            }
        }

        if (!args.PlayerStartSpec.empty()) {
            auto& ps = ent.HasComponent<PlayerStartComponent>()
                ? ent.GetComponent<PlayerStartComponent>()
                : ent.AddComponent<PlayerStartComponent>();
            auto parts = SplitStr(args.PlayerStartSpec, ':');
            for (const auto& raw : parts) {
                std::string tok = ToLowerStr(raw);
                if (tok.rfind("index=", 0) == 0) { try { ps.PlayerIndex = std::stoi(raw.substr(6)); } catch (...) {} }
                else if (tok.rfind("tag=", 0) == 0) { ps.StartTag = raw.substr(4); }
                else if (tok.rfind("target=", 0) == 0) { ps.TargetEntityTag = raw.substr(7); }
                else if (tok.rfind("offset=", 0) == 0) { ParseVec3(raw.substr(7), ps.SpawnOffset); }
                else if (tok.rfind("snap=", 0) == 0) { ps.AutoSnapToGround = (raw.substr(5) != "0" && tok.substr(5) != "false"); }
                else if (tok.rfind("radius=", 0) == 0) { try { ps.SpawnRadius = std::stof(raw.substr(7)); } catch (...) {} }
            }
        }
    }

    inline nlohmann::json RunAddEntity(const SceneAuthoringArgs& args) {
        std::filesystem::path projectRoot, levelPath;
        std::string err;
        if (!ResolveProjectAndLevel(args, projectRoot, levelPath, err)) {
            return { {"success", false}, {"error", err} };
        }
        auto scene = std::make_shared<Scene>();
        SceneSerializer serializer(scene);
        if (std::filesystem::exists(levelPath)) {
            if (!serializer.Deserialize(levelPath.generic_string())) {
                return { {"success", false}, {"error", "Failed to deserialize level: " + levelPath.generic_string()} };
            }
        }

        std::string tag = !args.Tag.empty() ? args.Tag : "NewEntity";
        Entity ent = scene->CreateEntity(tag);
        ApplyEntityOptions(ent, projectRoot, args);

        if (!args.ParentTarget.empty() && ToLowerStr(args.ParentTarget) != "none") {
            Entity parent = FindEntityByTarget(scene, args.ParentTarget);
            if (!parent) return { {"success", false}, {"error", "Parent entity not found: " + args.ParentTarget} };
            scene->ParentEntity(ent, parent);
        }

        serializer.Serialize(levelPath.generic_string());
        if (!std::filesystem::exists(levelPath)) {
            return { {"success", false}, {"error", "Failed to serialize level: " + levelPath.generic_string()} };
        }
        return {
            {"success", true},
            {"level", levelPath.generic_string()},
            {"tag", tag},
            {"uuid", static_cast<uint64_t>(ent.GetComponent<IDComponent>().ID)}
        };
    }

    inline nlohmann::json RunSetComponent(const SceneAuthoringArgs& args) {
        std::filesystem::path projectRoot, levelPath;
        std::string err;
        if (!ResolveProjectAndLevel(args, projectRoot, levelPath, err)) {
            return { {"success", false}, {"error", err} };
        }
        if (args.EntityTarget.empty()) return { {"success", false}, {"error", "Missing --entity <tag|uuid>"} };

        auto scene = std::make_shared<Scene>();
        SceneSerializer serializer(scene);
        if (!serializer.Deserialize(levelPath.generic_string())) {
            return { {"success", false}, {"error", "Failed to deserialize level: " + levelPath.generic_string()} };
        }
        Entity ent = FindEntityByTarget(scene, args.EntityTarget);
        if (!ent) return { {"success", false}, {"error", "Entity not found: " + args.EntityTarget} };

        ApplyEntityOptions(ent, projectRoot, args);
        if (!args.Tag.empty()) {
            ent.GetComponent<TagComponent>().Tag = args.Tag;
        }
        serializer.Serialize(levelPath.generic_string());
        if (!std::filesystem::exists(levelPath)) {
            return { {"success", false}, {"error", "Failed to serialize level: " + levelPath.generic_string()} };
        }
        return {
            {"success", true},
            {"level", levelPath.generic_string()},
            {"tag", ent.GetComponent<TagComponent>().Tag},
            {"uuid", static_cast<uint64_t>(ent.GetComponent<IDComponent>().ID)}
        };
    }

    inline nlohmann::json RunDeleteEntity(const SceneAuthoringArgs& args) {
        std::filesystem::path projectRoot, levelPath;
        std::string err;
        if (!ResolveProjectAndLevel(args, projectRoot, levelPath, err)) {
            return { {"success", false}, {"error", err} };
        }
        if (args.EntityTarget.empty()) return { {"success", false}, {"error", "Missing --entity <tag|uuid>"} };

        auto scene = std::make_shared<Scene>();
        SceneSerializer serializer(scene);
        if (!serializer.Deserialize(levelPath.generic_string())) {
            return { {"success", false}, {"error", "Failed to deserialize level: " + levelPath.generic_string()} };
        }
        Entity ent = FindEntityByTarget(scene, args.EntityTarget);
        if (!ent) return { {"success", false}, {"error", "Entity not found: " + args.EntityTarget} };

        uint64_t removedUuid = static_cast<uint64_t>(ent.GetComponent<IDComponent>().ID);
        std::string removedTag = ent.GetComponent<TagComponent>().Tag;
        scene->DestroyEntity(ent);
        serializer.Serialize(levelPath.generic_string());
        if (!std::filesystem::exists(levelPath)) {
            return { {"success", false}, {"error", "Failed to serialize level: " + levelPath.generic_string()} };
        }
        return { {"success", true}, {"level", levelPath.generic_string()}, {"deletedTag", removedTag}, {"deletedUuid", removedUuid} };
    }

    inline nlohmann::json RunSetParent(const SceneAuthoringArgs& args) {
        std::filesystem::path projectRoot, levelPath;
        std::string err;
        if (!ResolveProjectAndLevel(args, projectRoot, levelPath, err)) {
            return { {"success", false}, {"error", err} };
        }
        if (args.EntityTarget.empty()) return { {"success", false}, {"error", "Missing --entity <tag|uuid>"} };

        auto scene = std::make_shared<Scene>();
        SceneSerializer serializer(scene);
        if (!serializer.Deserialize(levelPath.generic_string())) {
            return { {"success", false}, {"error", "Failed to deserialize level: " + levelPath.generic_string()} };
        }
        Entity ent = FindEntityByTarget(scene, args.EntityTarget);
        if (!ent) return { {"success", false}, {"error", "Entity not found: " + args.EntityTarget} };

        if (args.ParentTarget.empty() || ToLowerStr(args.ParentTarget) == "none") {
            scene->UnparentEntity(ent);
        } else {
            Entity parent = FindEntityByTarget(scene, args.ParentTarget);
            if (!parent) return { {"success", false}, {"error", "Parent entity not found: " + args.ParentTarget} };
            scene->ParentEntity(ent, parent);
        }
        serializer.Serialize(levelPath.generic_string());
        if (!std::filesystem::exists(levelPath)) {
            return { {"success", false}, {"error", "Failed to serialize level: " + levelPath.generic_string()} };
        }
        return { {"success", true}, {"level", levelPath.generic_string()}, {"entity", args.EntityTarget}, {"parent", args.ParentTarget} };
    }

    inline nlohmann::json RunArraySpawn(const SceneAuthoringArgs& args) {
        std::filesystem::path projectRoot, levelPath;
        std::string err;
        if (!ResolveProjectAndLevel(args, projectRoot, levelPath, err)) {
            return { {"success", false}, {"error", err} };
        }
        glm::vec3 start(0.0f), step(0.0f, 0.0f, 10.0f);
        if (!args.PosSpec.empty()) ParseVec3(args.PosSpec, start);
        if (!args.StepSpec.empty()) ParseVec3(args.StepSpec, step);
        const int count = std::max(1, std::min(args.Count, 5000));

        auto scene = std::make_shared<Scene>();
        SceneSerializer serializer(scene);
        if (std::filesystem::exists(levelPath)) {
            if (!serializer.Deserialize(levelPath.generic_string())) {
                return { {"success", false}, {"error", "Failed to deserialize level: " + levelPath.generic_string()} };
            }
        }
        Entity parent;
        if (!args.ParentTarget.empty() && ToLowerStr(args.ParentTarget) != "none") {
            parent = FindEntityByTarget(scene, args.ParentTarget);
            if (!parent) return { {"success", false}, {"error", "Parent entity not found: " + args.ParentTarget} };
        }

        std::string prefix = !args.Tag.empty() ? args.Tag : "ArrayItem";
        nlohmann::json spawned = nlohmann::json::array();
        for (int i = 0; i < count; ++i) {
            glm::vec3 p = start + step * static_cast<float>(i);
            std::string tag = prefix + "_" + std::to_string(i);
            Entity ent = scene->CreateEntity(tag);
            ApplyEntityOptions(ent, projectRoot, args, &p);
            if (parent) scene->ParentEntity(ent, parent);
            spawned.push_back({ {"tag", tag}, {"uuid", static_cast<uint64_t>(ent.GetComponent<IDComponent>().ID)} });
        }

        serializer.Serialize(levelPath.generic_string());
        if (!std::filesystem::exists(levelPath)) {
            return { {"success", false}, {"error", "Failed to serialize level: " + levelPath.generic_string()} };
        }
        return { {"success", true}, {"level", levelPath.generic_string()}, {"spawnedCount", count}, {"entities", spawned} };
    }

    inline nlohmann::json RunCreateMaterial(const SceneAuthoringArgs& args) {
        if (args.MatName.empty() || args.ProjectPath.empty()) {
            return { {"success", false}, {"error", "Missing --project <path.exproj> or --name <MatName>"} };
        }
        std::filesystem::path projectRoot = std::filesystem::path(args.ProjectPath).parent_path();
        VFS::SetActiveProjectRoot(projectRoot.generic_string());
        AssetRegistry::Initialize();

        std::filesystem::path outFile = !args.MatOutPath.empty()
            ? std::filesystem::path(args.MatOutPath)
            : (projectRoot / "Content" / "Materials" / (args.MatName + ".exmat"));
        if (!outFile.is_absolute()) outFile = projectRoot / outFile;
        outFile = outFile.lexically_normal();

        std::error_code ec;
        std::filesystem::create_directories(outFile.parent_path(), ec);

        glm::vec4 albedo(0.8f, 0.8f, 0.8f, 1.0f);
        glm::vec3 emissive(0.0f);
        if (!args.AlbedoSpec.empty()) ParseVec4(args.AlbedoSpec, albedo);
        if (!args.EmissiveSpec.empty()) ParseVec3(args.EmissiveSpec, emissive);

        int blendMode = 0; // Opaque
        std::string bm = ToLowerStr(args.BlendModeStr);
        if (bm == "masked") blendMode = 1;
        else if (bm == "translucent" || bm == "transparent") blendMode = 2;
        else if (bm == "additive") blendMode = 3;

        std::string relVirt = VFS::ToVirtualPath(outFile.generic_string());
        if (relVirt.empty()) relVirt = "content/materials/" + ToLowerStr(args.MatName) + ".exmat";
        AssetHandle handle = static_cast<AssetHandle>(std::hash<std::string>{}(ToLowerStr(relVirt)));

        nlohmann::ordered_json params;
        params["AlbedoColor"] = { {"type", "Color"}, {"value", { albedo.r, albedo.g, albedo.b, albedo.a }} };
        params["EmissiveColor"] = { {"type", "Vector3"}, {"value", { emissive.r, emissive.g, emissive.b }} };
        params["Metallic"] = { {"type", "Scalar"}, {"value", args.Metallic} };
        params["Roughness"] = { {"type", "Scalar"}, {"value", args.Roughness} };
        params["Opacity"] = { {"type", "Scalar"}, {"value", args.Opacity} };
        if (args.WorldUVScale > 0.0f) {
            params["WorldAlignedUVScale"] = { {"type", "Scalar"}, {"value", args.WorldUVScale} };
        }

        nlohmann::ordered_json matJson = {
            {"Handle", static_cast<uint64_t>(handle)},
            {"Name", args.MatName},
            {"Type", 6},
            {"ShaderPath", "assets/shaders/Renderer3D.exsh"},
            {"Parameters", params},
            {"Properties", {
                {"BlendMode", blendMode},
                {"CastRayTracedShadows", args.CastRTShadows},
                {"Domain", 0},
                {"EnableGPWire", false},
                {"IsThinSurface", false},
                {"ShadingModel", 0},
                {"TwoSided", args.TwoSided},
                {"UseMaterialAttributes", false}
            }},
            {"Tags", nlohmann::json::array()},
            {"ThumbnailPath", ""}
        };

        std::ofstream f(outFile);
        if (!f.is_open()) return { {"success", false}, {"error", "Failed to write material file: " + outFile.generic_string()} };
        f << matJson.dump(2) << "\n";
        RegisterAssetSimple(handle, ToLowerStr(relVirt), AssetType::Material);

        return {
            {"success", true},
            {"name", args.MatName},
            {"path", outFile.generic_string()},
            {"virtualPath", relVirt},
            {"handle", static_cast<uint64_t>(handle)},
            {"blendMode", blendMode}
        };
    }

    inline nlohmann::json RunBuildRoadSpline(const SceneAuthoringArgs& args) {
        if (args.ProjectPath.empty()) {
            return { {"success", false}, {"error", "Missing --project <path.exproj>"} };
        }
        std::filesystem::path projectRoot = std::filesystem::path(args.ProjectPath).parent_path();
        VFS::SetActiveProjectRoot(projectRoot.generic_string());
        AssetRegistry::Initialize();

        RoadSplineParams params = RoadSplineGenerator::MakeNightCityCircuitPreset();
        params.RoadWidth = args.RoadWidth;
        params.Segments = std::max(8, args.RoadSegments);
        params.Closed = args.RoadClosed;

        if (!args.RoadPointsSpec.empty()) {
            params.ControlPoints.clear();
            for (const auto& entry : SplitStr(args.RoadPointsSpec, ';')) {
                auto vals = SplitStr(entry, ',');
                if (vals.size() >= 3) {
                    try {
                        RoadControlPoint cp;
                        cp.Position = { std::stof(vals[0]), std::stof(vals[1]), std::stof(vals[2]) };
                        if (vals.size() >= 4) cp.BankDeg = std::stof(vals[3]);
                        params.ControlPoints.push_back(cp);
                    } catch (...) {}
                }
            }
        }

        auto gen = RoadSplineGenerator::Generate(params);
        if (gen.Vertices.empty() || gen.Indices.empty()) {
            return { {"success", false}, {"error", "RoadSplineGenerator produced empty geometry (check control points)."} };
        }

        std::filesystem::path outFile = !args.RoadOutMesh.empty()
            ? std::filesystem::path(args.RoadOutMesh)
            : (projectRoot / "Content" / "Track" / "SM_Circuit_Spline.exmesh");
        if (!outFile.is_absolute()) outFile = projectRoot / outFile;
        outFile = outFile.lexically_normal();

        std::error_code ec;
        std::filesystem::create_directories(outFile.parent_path(), ec);
        if (!Mesh::SaveToExMesh(outFile.generic_string(), gen.Vertices, gen.Indices, gen.Submeshes)) {
            return { {"success", false}, {"error", "Failed to save .exmesh: " + outFile.generic_string()} };
        }

        std::string relVirt = VFS::ToVirtualPath(outFile.generic_string());
        if (relVirt.empty()) relVirt = "content/track/sm_circuit_spline.exmesh";

        return {
            {"success", true},
            {"path", outFile.generic_string()},
            {"virtualPath", relVirt},
            {"vertices", gen.Vertices.size()},
            {"triangles", gen.Indices.size() / 3},
            {"submeshes", gen.Submeshes.size()},
            {"totalLengthMeters", gen.TotalLength}
        };
    }

    inline nlohmann::json RunGenerateLODs(const SceneAuthoringArgs& args) {
        std::filesystem::path projectRoot, levelPath;
        std::string err;
        if (!ResolveProjectAndLevel(args, projectRoot, levelPath, err)) {
            return { {"success", false}, {"error", err} };
        }
        if (args.EntityTarget.empty()) return { {"success", false}, {"error", "Missing --entity <tag|uuid>"} };

        auto scene = std::make_shared<Scene>();
        SceneSerializer serializer(scene);
        if (!serializer.Deserialize(levelPath.generic_string())) {
            return { {"success", false}, {"error", "Failed to deserialize level: " + levelPath.generic_string()} };
        }
        Entity ent = FindEntityByTarget(scene, args.EntityTarget);
        if (!ent || !ent.HasComponent<MeshRendererComponent>()) {
            return { {"success", false}, {"error", "Entity with MeshRendererComponent not found: " + args.EntityTarget} };
        }
        auto& mrc = ent.GetComponent<MeshRendererComponent>();
        std::string meshPath = AssetManager::GetPath(mrc.MeshData);
        if (meshPath.empty()) {
            AssetMetadata meta;
            if (AssetRegistry::GetAssetData(mrc.MeshData, meta)) meshPath = meta.FilePath;
        }
        std::string resolved = VFS::Resolve(meshPath);
        if (resolved.empty()) resolved = meshPath;
        if (resolved.empty() || !std::filesystem::exists(resolved)) {
            return { {"success", false}, {"error", "Source mesh file not found on disk: " + meshPath} };
        }

        std::vector<AssetHandle> lodHandles;
        std::vector<float> lodDists;
        if (!MeshLODGenerator::GenerateLODFiles(resolved, lodHandles, lodDists, { 0.5f, 0.22f }, { 25.0f, 65.0f })) {
            return { {"success", false}, {"error", "MeshLODGenerator::GenerateLODFiles failed for: " + resolved} };
        }

        mrc.LODMeshes = lodHandles;
        mrc.LODDistances = lodDists;
        serializer.Serialize(levelPath.generic_string());
        return {
            {"success", true},
            {"entity", args.EntityTarget},
            {"sourceMesh", resolved},
            {"lodCount", lodHandles.size()},
            {"lodDistances", lodDists}
        };
    }

    inline nlohmann::json RunScatterCity(const SceneAuthoringArgs& args) {
        std::filesystem::path projectRoot, levelPath;
        std::string err;
        if (!ResolveProjectAndLevel(args, projectRoot, levelPath, err)) {
            return { {"success", false}, {"error", err} };
        }

        auto scene = std::make_shared<Scene>();
        SceneSerializer serializer(scene);
        if (!serializer.Deserialize(levelPath.generic_string())) {
            return { {"success", false}, {"error", "Failed to deserialize level: " + levelPath.generic_string()} };
        }

        // Remove any previous CityProp_* / TrackBollard_* / City_*_ISM entities so scatter-city is cleanly idempotent
        {
            std::vector<entt::entity> toRemove;
            auto view = scene->GetRegistry().view<TagComponent>();
            for (auto e : view) {
                const auto& t = view.get<TagComponent>(e).Tag;
                if (t.rfind("CityProp_", 0) == 0 || t.rfind("TrackBollard_", 0) == 0 || t.rfind("City_", 0) == 0) {
                    if (t.rfind("City_", 0) == 0 && t.find("_ISM") == std::string::npos) continue;
                    toRemove.push_back(e);
                }
            }
            for (auto e : toRemove) scene->DestroyEntity(Entity(e, scene.get()));
        }

        const AssetHandle hCube = ResolveAssetHandleFromPath(projectRoot, "enginecontent/models/cube.glb");
        const AssetHandle hCyl  = ResolveAssetHandleFromPath(projectRoot, "enginecontent/models/cylinder.glb");
        RegisterAssetSimple(hCube, "enginecontent/models/cube.glb", AssetType::Mesh);
        RegisterAssetSimple(hCyl,  "enginecontent/models/cylinder.glb", AssetType::Mesh);

        const AssetHandle hBldg  = ResolveAssetHandleFromPath(projectRoot, "content/materials/m_citybuilding.exmat");
        const AssetHandle hBarr  = ResolveAssetHandleFromPath(projectRoot, "content/materials/m_barrier.exmat");
        const AssetHandle hCyan  = ResolveAssetHandleFromPath(projectRoot, "content/materials/m_neoncyan.exmat");
        const AssetHandle hAmber = ResolveAssetHandleFromPath(projectRoot, "content/materials/m_neonamber.exmat");
        RegisterAssetSimple(hBldg,  "content/materials/m_citybuilding.exmat", AssetType::Material);
        RegisterAssetSimple(hBarr,  "content/materials/m_barrier.exmat", AssetType::Material);
        RegisterAssetSimple(hCyan,  "content/materials/m_neoncyan.exmat", AssetType::Material);
        RegisterAssetSimple(hAmber, "content/materials/m_neonamber.exmat", AssetType::Material);

        // UE5-grade InstancedStaticMeshComponent buckets (1 entity = hundreds/thousands of GPU-instanced transforms!)
        auto makeISM = [&](const std::string& tag, AssetHandle meshH, AssetHandle matH) -> InstancedStaticMeshComponent& {
            Entity e = scene->CreateEntity(tag);
            auto& ism = e.AddComponent<InstancedStaticMeshComponent>();
            ism.MeshData = meshH;
            ism.Material = matH;
            ism.CastShadows = true;
            ism.EnableFrustumCulling = true;
            return ism;
        };
        auto& ismBldg   = makeISM("City_Buildings_ISM",       hCube, hBldg);
        auto& ismCyan   = makeISM("City_NeonCyan_ISM",        hCube, hCyan);
        auto& ismAmber  = makeISM("City_NeonAmber_ISM",       hCube, hAmber);
        auto& ismPylon  = makeISM("City_Pylons_ISM",          hCube, hBarr);
        auto& ismTrunks = makeISM("City_TreeTrunks_ISM",      hCyl,  hBarr);

        auto roadParams = RoadSplineGenerator::MakeNightCityCircuitPreset();
        roadParams.Segments = 180;
        auto road = RoadSplineGenerator::Generate(roadParams);

        int spawnedCount = 0;

        // 1. Trackside Neon Guide Bollards along the entire 649m curved spline
        for (size_t i = 0; i + 1 < road.Samples.size(); i += 1) {
            const auto& s = road.Samples[i];
            const float yaw = std::atan2(s.Forward.x, s.Forward.z);
            const float edge = roadParams.RoadWidth * 0.5f + roadParams.CurbWidth + 0.35f;
            const float yBase = roadParams.CurbHeight + roadParams.BarrierHeight + 0.25f;
            ismCyan.AddInstance(s.Position - s.Right * edge + s.Up * yBase, { 0.0f, yaw, 0.0f }, { 0.14f, 0.45f, 0.14f });
            ismAmber.AddInstance(s.Position + s.Right * edge + s.Up * yBase, { 0.0f, yaw, 0.0f }, { 0.14f, 0.45f, 0.14f });
            spawnedCount += 2;
        }

        auto distToRoad = [&](float x, float z) -> float {
            float bestSq = 1e9f;
            for (size_t i = 0; i < road.Samples.size(); i += 2) {
                float dx = x - road.Samples[i].Position.x;
                float dz = z - road.Samples[i].Position.z;
                bestSq = std::min(bestSq, dx * dx + dz * dz);
            }
            return std::sqrt(bestSq);
        };

        uint32_t seed = 0x5EED4211u;
        auto nextRand = [&]() -> float {
            seed = seed * 1664525u + 1013904223u;
            return static_cast<float>((seed >> 8) & 0xFFFFFFu) / static_cast<float>(0x1000000u);
        };

        // 2. Dense Night City Skyline + Trees + Pylons packed into 5 compact ISM entities
        const int targetCityProps = std::clamp(args.Count > 1 ? args.Count : 1500, 100, 4000);
        int cityIdx = 0;
        for (int attempt = 0; attempt < targetCityProps * 4 && cityIdx < targetCityProps; ++attempt) {
            float x = -190.0f + nextRand() * 520.0f;
            float z = -230.0f + nextRand() * 540.0f;
            float d = distToRoad(x, z);
            if (d < 22.0f) continue;

            float rType = nextRand();
            if (rType < 0.36f && d > 28.0f) {
                float w = 8.0f + nextRand() * 18.0f;
                float dep = 8.0f + nextRand() * 18.0f;
                float h = 14.0f + nextRand() * 68.0f;
                ismBldg.AddInstance({ x, h * 0.5f, z }, { 0.0f, 0.0f, 0.0f }, { w, h, dep });
                cityIdx++; spawnedCount++;
                if (cityIdx < targetCityProps && nextRand() < 0.55f) {
                    if (nextRand() < 0.5f) ismCyan.AddInstance({ x, h + 0.18f, z }, { 0.0f, 0.0f, 0.0f }, { w + 0.35f, 0.32f, dep + 0.35f });
                    else ismAmber.AddInstance({ x, h + 0.18f, z }, { 0.0f, 0.0f, 0.0f }, { w + 0.35f, 0.32f, dep + 0.35f });
                    cityIdx++; spawnedCount++;
                }
            } else if (rType < 0.68f) {
                float th = 3.2f + nextRand() * 3.5f;
                ismTrunks.AddInstance({ x, th * 0.5f, z }, { 0.0f, 0.0f, 0.0f }, { 0.45f, th, 0.45f });
                cityIdx++; spawnedCount++;
                if (cityIdx < targetCityProps) {
                    float cw = 2.4f + nextRand() * 2.2f;
                    ismBldg.AddInstance({ x, th + cw * 0.42f, z }, { 0.0f, 0.0f, 0.0f }, { cw, cw * 0.9f, cw });
                    cityIdx++; spawnedCount++;
                }
            } else {
                float ph = 3.0f + nextRand() * 8.0f;
                if (nextRand() < 0.25f) {
                    if (nextRand() < 0.5f) ismCyan.AddInstance({ x, ph * 0.5f, z }, { 0.0f, 0.0f, 0.0f }, { 0.8f, ph, 0.8f });
                    else ismAmber.AddInstance({ x, ph * 0.5f, z }, { 0.0f, 0.0f, 0.0f }, { 0.8f, ph, 0.8f });
                } else {
                    ismPylon.AddInstance({ x, ph * 0.5f, z }, { 0.0f, 0.0f, 0.0f }, { 0.8f, ph, 0.8f });
                }
                cityIdx++; spawnedCount++;
            }
        }

        serializer.Serialize(levelPath.generic_string());
        return {
            {"success", true},
            {"level", levelPath.generic_string()},
            {"ismEntities", 5},
            {"spawnedProps", spawnedCount}
        };
    }

    inline nlohmann::json RunGeneratePBRTexture(const SceneAuthoringArgs& args) {
        if (args.ProjectPath.empty()) {
            return { {"success", false}, {"error", "Missing --project <path.exproj>"} };
        }
        std::error_code projEc;
        std::filesystem::path projArg(args.ProjectPath);
        std::filesystem::path projectRoot = std::filesystem::is_directory(projArg, projEc)
            ? projArg
            : projArg.parent_path();
        VFS::SetActiveProjectRoot(projectRoot.generic_string());
        AssetRegistry::Initialize();

        ProceduralTextureParams params;
        if (!ProceduralTextureGenerator::ParsePreset(args.TexPreset, params.Preset)) {
            return {
                {"success", false},
                {"error", "Unknown preset '" + args.TexPreset + "'. Supported: sand, stone, cobblestone, asphalt, wood, metal, brick, concrete, grass, marble"}
            };
        }
        params.Size = std::clamp(args.TexSize, 64u, 2048u);
        params.Seed = args.TexSeed;
        params.TileRepeat = std::clamp(args.TexTileRepeat, 1u, 16u);
        params.NormalStrength = args.TexNormalStrength;
        params.RoughnessScale = args.TexRoughnessScale;
        params.Wetness = args.TexWetness;
        params.GenerateORM = args.TexGenerateORM;
        if (!args.TexTintSpec.empty()) {
            glm::vec3 tint(1.0f);
            if (ParseVec3(args.TexTintSpec, tint)) {
                params.Tint = tint;
                params.UseCustomTint = true;
            }
        }

        std::filesystem::path texDir = !args.TexOutDir.empty()
            ? std::filesystem::path(args.TexOutDir)
            : (projectRoot / "Content" / "Textures");
        if (!texDir.is_absolute()) texDir = projectRoot / texDir;
        texDir = texDir.lexically_normal();

        std::string prefix = !args.MatName.empty() ? args.MatName : ("T_" + ProceduralTextureGenerator::PresetToString(params.Preset));
        auto exp = ProceduralTextureGenerator::GenerateToFiles(params, texDir.generic_string(), prefix);
        if (!exp.Success) {
            return { {"success", false}, {"error", exp.Error} };
        }

        nlohmann::json result = {
            {"success", true},
            {"preset", exp.PresetName},
            {"size", exp.Width},
            {"seed", params.Seed},
            {"albedoPath", exp.AlbedoPath},
            {"normalPath", exp.NormalPath},
            {"roughnessPath", exp.RoughnessPath},
            {"aoPath", exp.AOPath},
            {"averageRoughness", exp.AverageRoughness},
            {"averageMetallic", exp.AverageMetallic}
        };
        if (!exp.MetallicPath.empty()) result["metallicPath"] = exp.MetallicPath;
        if (!exp.ORMPath.empty()) result["ormPath"] = exp.ORMPath;

        // Optional 1-click ready-to-use .exmat material wired to all generated PBR maps
        if (!args.TexCreateMaterialName.empty() || !args.MatOutPath.empty()) {
            const bool autoMatName = (args.TexCreateMaterialName.empty() || args.TexCreateMaterialName == "__AUTO__");
            std::filesystem::path outMat;
            std::string matName;
            if (!args.MatOutPath.empty()) {
                outMat = std::filesystem::path(args.MatOutPath);
                matName = autoMatName ? outMat.stem().string() : args.TexCreateMaterialName;
            } else {
                matName = autoMatName ? ("M_" + prefix) : args.TexCreateMaterialName;
                outMat = projectRoot / "Content" / "Materials" / (matName + ".exmat");
            }
            if (!outMat.is_absolute()) outMat = projectRoot / outMat;
            outMat = outMat.lexically_normal();
            std::error_code ec;
            std::filesystem::create_directories(outMat.parent_path(), ec);

            std::string relVirt = VFS::ToVirtualPath(outMat.generic_string());
            if (relVirt.empty()) relVirt = "content/materials/" + ToLowerStr(matName) + ".exmat";
            AssetHandle matHandle = static_cast<AssetHandle>(std::hash<std::string>{}(ToLowerStr(relVirt)));

            // Preserve existing material Handle when overwriting an existing .exmat so level references stay intact
            if (std::filesystem::exists(outMat, ec)) {
                try {
                    std::ifstream existing(outMat);
                    nlohmann::json ej;
                    existing >> ej;
                    if (ej.contains("Handle") && ej["Handle"].is_number_unsigned()) {
                        uint64_t existingHandle = ej["Handle"].get<uint64_t>();
                        if (existingHandle != 0) matHandle = static_cast<AssetHandle>(existingHandle);
                    }
                } catch (...) {}
            }

            auto toPortableTexPath = [&](const std::string& absPath) -> std::string {
                if (absPath.empty()) return "";
                std::string virt = VFS::ToVirtualPath(absPath);
                if (!virt.empty() && virt.rfind("content/", 0) == 0) return virt;
                std::error_code relEc;
                auto rel = std::filesystem::relative(absPath, projectRoot, relEc);
                if (!relEc && !rel.empty() && rel.generic_string().rfind("..", 0) != 0) {
                    return rel.generic_string();
                }
                return absPath;
            };

            const std::string albedoRef    = toPortableTexPath(exp.AlbedoPath);
            const std::string normalRef    = toPortableTexPath(exp.NormalPath);
            const std::string roughRef     = toPortableTexPath(exp.RoughnessPath);
            const std::string aoRef        = toPortableTexPath(exp.AOPath);
            const std::string metallicRef  = toPortableTexPath(exp.MetallicPath);
            const std::string ormRef       = toPortableTexPath(exp.ORMPath);

            nlohmann::ordered_json matParams;
            matParams["AlbedoColor"]  = { {"type", "Color"},   {"value", { 1.0f, 1.0f, 1.0f, 1.0f }} };
            matParams["AlbedoMap"]    = { {"type", "Texture"}, {"value", albedoRef}, {"path", albedoRef} };
            matParams["NormalMap"]    = { {"type", "Texture"}, {"value", normalRef}, {"path", normalRef} };
            matParams["RoughnessMap"] = { {"type", "Texture"}, {"value", roughRef},  {"path", roughRef} };
            matParams["AOMap"]        = { {"type", "Texture"}, {"value", aoRef},     {"path", aoRef} };
            matParams["Roughness"]    = { {"type", "Scalar"},  {"value", exp.AverageRoughness} };
            matParams["Metallic"]     = { {"type", "Scalar"},  {"value", exp.AverageMetallic} };
            if (!metallicRef.empty()) {
                matParams["MetallicMap"] = { {"type", "Texture"}, {"value", metallicRef}, {"path", metallicRef} };
            }
            if (!ormRef.empty()) {
                matParams["ORMMap"] = { {"type", "Texture"}, {"value", ormRef}, {"path", ormRef} };
            }
            if (args.WorldUVScale > 0.0f) {
                matParams["WorldAlignedUVScale"] = { {"type", "Scalar"}, {"value", args.WorldUVScale} };
            }

            nlohmann::ordered_json textures = {
                {"Albedo", albedoRef},
                {"Normal", normalRef},
                {"Roughness", roughRef},
                {"AO", aoRef}
            };
            if (!metallicRef.empty()) textures["Metallic"] = metallicRef;
            if (!ormRef.empty()) textures["ORM"] = ormRef;

            nlohmann::ordered_json matJson = {
                {"Version", 1},
                {"Handle", static_cast<uint64_t>(matHandle)},
                {"Name", matName},
                {"ShaderPath", "assets/shaders/Renderer3D.exsh"},
                {"AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f }},
                {"Roughness", exp.AverageRoughness},
                {"Metallic", exp.AverageMetallic},
                {"AlbedoMapPath", albedoRef},
                {"NormalMapPath", normalRef},
                {"RoughnessMapPath", roughRef},
                {"AOMapPath", aoRef},
                {"Textures", textures},
                {"Parameters", matParams},
                {"Properties", {
                    {"BlendMode", 0},
                    {"Domain", 0},
                    {"OpacityMaskClipValue", 0.5},
                    {"ShadingModel", 0},
                    {"TwoSided", false}
                }}
            };
            if (!metallicRef.empty()) matJson["MetallicMapPath"] = metallicRef;
            if (!ormRef.empty()) matJson["ORMMapPath"] = ormRef;

            std::ofstream mf(outMat);
            if (mf.is_open()) {
                mf << matJson.dump(2) << "\n";
                RegisterAssetSimple(matHandle, ToLowerStr(relVirt), AssetType::Material);
                result["materialPath"] = outMat.generic_string();
                result["materialVirtualPath"] = relVirt;
                result["materialHandle"] = static_cast<uint64_t>(matHandle);
            }
        }
        return result;
    }

}
