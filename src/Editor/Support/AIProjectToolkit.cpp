#include "Engivix/EditorSupport/AIProjectToolkit.h"
#include "Engivix/EditorSupport/SmartBuildStripper.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/Core/DerivedDataCache.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Input.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Reflect/Reflect.h"
#include "Engivix/Scene/ComponentRegistry.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <type_traits>

extern "C" {
    #include "lua.h"
    #include "lualib.h"
    #include "lauxlib.h"
}
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Engivix {

    namespace {
        struct ScopedProjectRoot {
            std::string PreviousRoot;
            explicit ScopedProjectRoot(const std::string& nextRoot) {
                PreviousRoot = VFS::GetActiveProjectRoot();
                VFS::SetActiveProjectRoot(nextRoot);
            }
            ~ScopedProjectRoot() {
                VFS::SetActiveProjectRoot(PreviousRoot);
            }
        };

        template<typename FieldType>
        const char* DescribeFieldType() {
            if constexpr (std::is_same_v<FieldType, float>) return "float";
            else if constexpr (std::is_same_v<FieldType, double>) return "double";
            else if constexpr (std::is_same_v<FieldType, int> || std::is_same_v<FieldType, int32_t>) return "int";
            else if constexpr (std::is_same_v<FieldType, uint32_t>) return "uint32";
            else if constexpr (std::is_same_v<FieldType, uint64_t>) return "uint64";
            else if constexpr (std::is_same_v<FieldType, bool>) return "bool";
            else if constexpr (std::is_same_v<FieldType, std::string>) return "string";
            else if constexpr (std::is_same_v<FieldType, glm::vec2>) return "vec2";
            else if constexpr (std::is_same_v<FieldType, glm::vec3>) return "vec3";
            else if constexpr (std::is_same_v<FieldType, glm::vec4>) return "vec4";
            else if constexpr (std::is_same_v<FieldType, AssetHandle>) return "AssetHandle";
            else if constexpr (std::is_enum_v<FieldType>) return "enum";
            else return "struct";
        }

        std::string ToLowerTrimmed(std::string s) {
            auto notSpace = [](unsigned char ch) { return !std::isspace(ch); };
            s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
            s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        }

        KeyCode ParseKeyName(const std::string& rawName) {
            std::string k = ToLowerTrimmed(rawName);
            if (k.size() == 1 && k[0] >= 'a' && k[0] <= 'z') {
                return static_cast<KeyCode>('A' + (k[0] - 'a'));
            }
            if (k.size() == 1 && k[0] >= '0' && k[0] <= '9') {
                return static_cast<KeyCode>('0' + (k[0] - '0'));
            }
            if (k == "space") return KeyCode::Space;
            if (k == "shift" || k == "leftshift") return KeyCode::LeftShift;
            if (k == "rightshift") return KeyCode::RightShift;
            if (k == "ctrl" || k == "control" || k == "leftcontrol") return KeyCode::LeftControl;
            if (k == "alt" || k == "leftalt") return KeyCode::LeftAlt;
            if (k == "enter" || k == "return") return KeyCode::Enter;
            if (k == "tab") return KeyCode::Tab;
            if (k == "esc" || k == "escape") return KeyCode::Escape;
            if (k == "up") return KeyCode::Up;
            if (k == "down") return KeyCode::Down;
            if (k == "left") return KeyCode::Left;
            if (k == "right") return KeyCode::Right;
            if (k == "mouseleft" || k == "leftmouse" || k == "lmb") return KeyCode::LeftMouseButton;
            if (k == "mouseright" || k == "rightmouse" || k == "rmb") return KeyCode::RightMouseButton;
            if (k == "mousemiddle" || k == "middlemouse" || k == "mmb") return KeyCode::MiddleMouseButton;
            return KeyCode::Unknown;
        }

        bool AssetPathExistsInProject(const std::filesystem::path& projDir, const std::string& rawPath) {
            if (rawPath.empty()) return true;
            std::error_code ec;
            std::filesystem::path direct(rawPath);
            if (std::filesystem::exists(direct, ec)) return true;
            if (std::filesystem::exists(projDir / rawPath, ec)) return true;
            if (std::filesystem::exists(projDir / "Content" / rawPath, ec)) return true;
            if (std::filesystem::exists(projDir / "Content" / "Levels" / rawPath, ec)) return true;
            if (std::filesystem::exists(projDir / "Content" / "UI" / rawPath, ec)) return true;
            if (std::filesystem::exists(projDir / "Content" / "Blueprints" / rawPath, ec)) return true;
            if (std::filesystem::exists(projDir / "Scripts" / rawPath, ec)) return true;
            if (std::filesystem::exists(projDir / "src" / rawPath, ec)) return true;
            std::string vfsPath = VFS::Resolve(rawPath);
            if (!vfsPath.empty() && std::filesystem::exists(vfsPath, ec)) return true;
            return false;
        }

        std::string ResolveLevelPathInProject(const std::filesystem::path& projDir, const std::string& rawLevel) {
            if (rawLevel.empty()) return "";
            std::error_code ec;
            for (const auto& candidate : {
                std::filesystem::path(rawLevel),
                projDir / rawLevel,
                projDir / "Content" / rawLevel,
                projDir / "Content" / "Levels" / rawLevel
            }) {
                if (std::filesystem::exists(candidate, ec) && std::filesystem::is_regular_file(candidate, ec)) {
                    return candidate.lexically_normal().generic_string();
                }
            }
            return "";
        }

        std::filesystem::path FindEngineContentDir() {
            std::error_code ec;
            std::string resolved = VFS::Resolve("EngineContent");
            if (!resolved.empty() && std::filesystem::is_directory(resolved, ec)) {
                return std::filesystem::path(resolved);
            }
            std::filesystem::path probe = std::filesystem::current_path(ec);
            for (int depth = 0; depth < 5 && !probe.empty(); ++depth) {
                std::filesystem::path candidate = probe / "EngineContent";
                if (std::filesystem::is_directory(candidate, ec)) {
                    return candidate;
                }
                if (!probe.has_parent_path() || probe.parent_path() == probe) break;
                probe = probe.parent_path();
            }
            return {};
        }

        std::filesystem::path FindAISkillsSourceDir() {
            std::error_code ec;
#ifdef _WIN32
            char exeBuf[MAX_PATH] = { 0 };
            if (GetModuleFileNameA(NULL, exeBuf, MAX_PATH) != 0) {
                std::filesystem::path exeDir = std::filesystem::path(exeBuf).parent_path();
                std::filesystem::path besideExe = exeDir / "Resources" / "AISkills";
                if (std::filesystem::is_directory(besideExe, ec)) {
                    return besideExe;
                }
            }
#endif
            std::filesystem::path probe = std::filesystem::current_path(ec);
            for (int depth = 0; depth < 6 && !probe.empty(); ++depth) {
                std::filesystem::path candidate = probe / "Resources" / "AISkills";
                if (std::filesystem::is_directory(candidate, ec)) {
                    return candidate;
                }
                if (!probe.has_parent_path() || probe.parent_path() == probe) break;
                probe = probe.parent_path();
            }
            return {};
        }

        std::vector<std::string> CollectRelativeAssetFiles(const std::filesystem::path& baseDir, const std::string& vfsPrefix, const std::vector<std::string>& exts) {
            std::vector<std::string> out;
            std::error_code ec;
            if (!std::filesystem::is_directory(baseDir, ec)) return out;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(baseDir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                std::string ext = ToLowerTrimmed(entry.path().extension().string());
                bool match = exts.empty() || std::find(exts.begin(), exts.end(), ext) != exts.end();
                if (!match) continue;
                std::filesystem::path rel = std::filesystem::relative(entry.path(), baseDir, ec);
                if (!ec) {
                    out.push_back(vfsPrefix + "/" + rel.generic_string());
                }
            }
            std::sort(out.begin(), out.end());
            return out;
        }

        std::string CompactKey(const std::string& raw) {
            std::string out;
            out.reserve(raw.size());
            for (unsigned char c : raw) {
                if (!std::isspace(c) && c != '_' && c != '-') {
                    out.push_back(static_cast<char>(std::tolower(c)));
                }
            }
            return out;
        }

        std::filesystem::path FindRuntimeBinDir(const std::string& overrideDir, bool preferRelease = false) {
            std::error_code ec;
            auto hasPlayer = [&](const std::filesystem::path& dir) {
                return !dir.empty() && std::filesystem::exists(dir / "EngivixPlayer.exe", ec);
            };
            if (!overrideDir.empty() && hasPlayer(overrideDir)) {
                return std::filesystem::path(overrideDir);
            }
            std::filesystem::path exeDir;
#ifdef _WIN32
            char exeBuf[MAX_PATH] = {0};
            if (GetModuleFileNameA(nullptr, exeBuf, MAX_PATH) > 0) {
                exeDir = std::filesystem::path(exeBuf).parent_path();
            }
#endif
            std::filesystem::path cwd = std::filesystem::current_path(ec);
            if (preferRelease) {
                for (const auto& candidate : {
                    exeDir.empty() ? std::filesystem::path{} : (exeDir.parent_path() / "Release"),
                    cwd / "build" / "bin" / "Release",
                    exeDir,
                    cwd,
                    cwd / "build" / "bin" / "Debug"
                }) {
                    if (hasPlayer(candidate)) return candidate;
                }
            } else {
                for (const auto& candidate : {
                    exeDir.empty() ? std::filesystem::path{} : (exeDir.parent_path() / "Debug"),
                    cwd / "build" / "bin" / "Debug",
                    exeDir,
                    cwd,
                    cwd / "build" / "bin" / "Release"
                }) {
                    if (hasPlayer(candidate)) return candidate;
                }
            }
            return {};
        }

        bool CopyTreeFiltered(const std::filesystem::path& srcDir, const std::filesystem::path& dstDir, const std::string& skipSubstring, size_t& outCopied, std::vector<std::string>& outErrors) {
            std::error_code ec;
            if (!std::filesystem::exists(srcDir, ec) || !std::filesystem::is_directory(srcDir, ec)) {
                return true;
            }
            for (const auto& entry : std::filesystem::recursive_directory_iterator(srcDir, ec)) {
                if (ec) {
                    outErrors.push_back("Failed iterating directory '" + srcDir.string() + "': " + ec.message());
                    return false;
                }
                if (!entry.is_regular_file(ec)) continue;
                std::filesystem::path rel = std::filesystem::relative(entry.path(), srcDir, ec);
                if (ec) continue;
                if (!skipSubstring.empty() && rel.generic_string().find(skipSubstring) != std::string::npos) {
                    continue;
                }
                std::filesystem::path target = dstDir / rel;
                std::filesystem::create_directories(target.parent_path(), ec);
                if (std::filesystem::copy_file(entry.path(), target, std::filesystem::copy_options::overwrite_existing, ec)) {
                    outCopied++;
                } else {
                    outErrors.push_back("Failed copying '" + entry.path().string() + "' -> '" + target.string() + "': " + ec.message());
                    return false;
                }
            }
            return true;
        }
    }

    nlohmann::json ProjectValidationReport::ToJson() const {
        return {
            { "valid", Valid },
            { "projectPath", ProjectPath },
            { "projectName", ProjectName },
            { "language", Language },
            { "startupLevel", StartupLevel },
            { "checkedFiles", CheckedFiles },
            { "errors", Errors },
            { "warnings", Warnings }
        };
    }

    nlohmann::json HeadlessPlaytestReport::ToJson() const {
        nlohmann::json entitiesArr = nlohmann::json::array();
        for (const auto& e : Entities) {
            nlohmann::json item = {
                { "entityID", e.EntityID },
                { "tag", e.Tag },
                { "position", { e.Position.x, e.Position.y, e.Position.z } },
                { "worldPosition", { e.WorldPosition.x, e.WorldPosition.y, e.WorldPosition.z } },
                { "rotation", { e.Rotation.x, e.Rotation.y, e.Rotation.z } },
                { "scale", { e.Scale.x, e.Scale.y, e.Scale.z } },
                { "forward", { e.Forward.x, e.Forward.y, e.Forward.z } },
                { "up", { e.Up.x, e.Up.y, e.Up.z } },
                { "hasCamera", e.HasCamera },
                { "isPrimaryCamera", e.IsPrimaryCamera },
                { "hasScript", e.HasScript },
                { "scriptError", e.ScriptError },
                { "hasPhysicsBody", e.HasPhysicsBody },
                { "hasMeshRenderer", e.HasMeshRenderer }
            };
            if (e.HasCamera) {
                item["projectionType"] = e.ProjectionType;
                item["fovDeg"] = e.FovDeg;
                item["orthoSize"] = e.OrthoSize;
                item["nearClip"] = e.NearClip;
                item["farClip"] = e.FarClip;
            }
            if (e.HasPhysicsBody) {
                item["linearVelocity"] = { e.LinearVelocity.x, e.LinearVelocity.y, e.LinearVelocity.z };
            }
            entitiesArr.push_back(std::move(item));
        }
        return {
            { "success", Success },
            { "projectPath", ProjectPath },
            { "loadedLevel", LoadedLevel },
            { "simulatedFrames", SimulatedFrames },
            { "simulatedSeconds", SimulatedSeconds },
            { "entityCountStart", EntityCountStart },
            { "entityCountEnd", EntityCountEnd },
            { "hasPrimaryCamera", HasPrimaryCamera },
            { "errors", Errors },
            { "warnings", Warnings },
            { "screenMessages", ScreenMessages },
            { "entities", entitiesArr }
        };
    }

    nlohmann::json AIProjectToolkit::DumpSchemaJson() {
        nlohmann::json root;
        root["schemaVersion"] = 1;
        root["coordinateSystem"] = {
            { "up", "+Y" },
            { "forward", "-Z" },
            { "right", "+X" },
            { "units", "meters" },
            { "rotationFormat", "radians (Euler XYZ)" }
        };

        nlohmann::json componentsJson = nlohmann::json::array();
        ForEachComponent(AllComponents{}, [&]<typename T>() {
            nlohmann::json compEntry;
            compEntry["name"] = T::GetTypeName();
            nlohmann::json fieldsJson = nlohmann::json::array();
            if constexpr (requires { T::GetFields(); }) {
                Reflect::ForEachField<T>([&](const auto& field) {
                    using FieldType = typename std::decay_t<decltype(field)>::ValueType;
                    fieldsJson.push_back({
                        { "name", field.Name },
                        { "type", DescribeFieldType<FieldType>() },
                        { "readOnly", field.IsReadOnly },
                        { "advanced", field.IsAdvanced },
                        { "min", field.Min },
                        { "max", field.Max }
                    });
                });
            }
            compEntry["fields"] = std::move(fieldsJson);
            componentsJson.push_back(std::move(compEntry));
        });
        root["components"] = std::move(componentsJson);

        root["primitiveShapes"] = { "Cube", "Sphere", "Cylinder" };
        root["luaCallbacks"] = {
            "OnCreate()", "OnUpdate(dt)", "OnFixedUpdate(fixedDt)", "OnDestroy()",
            "OnCollisionBegin(otherId)", "OnCollisionEnd(otherId)",
            "OnTriggerEnter(otherId)", "OnTriggerExit(otherId)", "OnAnimNotify(name, payload)"
        };
        root["luaAPI"] = {
            { "entity", {
                "Entity.id", "CreateEntity(name)", "DuplicateEntity(id)", "DestroyEntity(id)",
                "FindEntityByTag(tag)", "GetEntityTag(id)", "SetActive(id, bool)", "IsActive(id)",
                "AttachScript(id, scriptPath)", "SetPrimitiveMesh(id, shape)",
                "SetMaterialColor(id, r, g, b, a, metallic, roughness)",
                "GetPosition()", "SetPosition(x, y, z)", "GetRotation()", "SetRotation(x, y, z)",
                "GetScale()", "SetScale(x, y, z)", "GetEntityPosition(id)", "SetEntityPosition(id, x, y, z)",
                "GetEntityRotation(id)", "SetEntityRotation(id, x, y, z)",
                "GetEntityScale(id)", "SetEntityScale(id, x, y, z)",
                "GetEntityForward(id)", "GetEntityRight(id)", "LookAt(id, x, y, z)"
            } },
            { "ecs", {
                "ECS.Query(...)", "ECS.GetComponent(id, name)", "ECS.AddComponent(id, name)", "ECS.HasComponent(id, name)"
            } },
            { "input", {
                "Input.IsKeyPressed(key)", "Input.IsKeyJustPressed(key)", "Input.IsKeyReleased(key)",
                "Input.IsMouseButtonPressed(btn)", "Input.IsMouseButtonJustPressed(btn)",
                "Input.IsMouseButtonReleased(btn)", "Input.GetMousePosition()", "Input.GetMouseDelta()",
                "Input.SetCursorLocked(bool)", "Input.IsCursorLocked()",
                "KeyCode.W/A/S/D/Space/LeftShift/LeftControl/E/F/Q/R/Enter/Tab/Escape/D0..D9/Up/Down/Left/Right",
                "MouseButton.Left/Right/Middle"
            } },
            { "physics", {
                "Physics.Raycast(ox, oy, oz, dx, dy, dz, dist)",
                "Physics.RaycastIgnoring(ox, oy, oz, dx, dy, dz, dist, ignoreId)",
                "Physics.OverlapSphere(x, y, z, radius)",
                "Physics.ApplyImpulse(id, ix, iy, iz)",
                "Physics.SetLinearVelocity(id, vx, vy, vz)",
                "Physics.GetLinearVelocity(id)",
                "Physics.IsGrounded(id)",
                "Physics.Teleport(id, x, y, z [, zeroVelocity])",
                "Physics.SetFriction(id, val)",
                "Physics.GetFriction(id)",
                "Physics.SetRestitution(id, val)",
                "Physics.GetRestitution(id)",
                "Jump(speed)", "SetVelocity(vx, vy, vz)"
            } },
            { "cameraAudioSceneUI", {
                "Camera.GetMain()", "Camera.SetMain(id)", "Camera.SetFOV(id, deg)", "Camera.Shake(intensity, duration)", "Camera.GetForward()", "Camera.GetRight()",
                "Particle.Spawn(type, x, y, z, ...)", "Particle.Burst(preset, x, y, z, ...)",
                "Light.SetColor(id, r, g, b)", "Light.SetIntensity(id, val)", "Light.GetIntensity(id)", "Light.SetRadius(id, r)", "Light.CreatePoint(x, y, z, r, g, b, intensity, radius)",
                "Audio.Play(path, volume, loop [, bus])", "Audio.PlayMusic(path, fadeInSec)", "Audio.CrossfadeMusic(path, fadeSec, vol, loop)", "Audio.StopMusic(fadeOutSec)", "Audio.FadeVolume(id, factor, sec)", "Audio.PlaySFX(path, vol, loop)", "Audio.PlayAt(path, x, y, z, vol, minDist, maxDist [, bus])", "Audio.Pause(id)", "Audio.Resume(id)", "Audio.Stop(id [, fadeOutSec])", "Audio.SetVolume(id, vol)", "Audio.GetCurrentVolume(id)", "Audio.SetBus(id, bus)", "Audio.SetMasterVolume(v)", "Audio.SetSFXVolume(v)", "Audio.SetMusicVolume(v)", "Audio.SetBusVolume(bus, v)", "Audio.SetBusMuted(bus, bool)", "Audio.PauseBus(bus)", "Audio.ResumeBus(bus)", "Audio.SaveSettings()", "Audio.LoadSettings()",
                "Script.SetTickWhenPaused([id,] bool)", "Script.IsTickWhenPaused([id])", "Script.SetEnabled([id,] bool)", "Script.IsEnabled([id])",
                "Scene.CreateEntity(name)", "Scene.DuplicateEntity(id)", "Scene.LoadLevel(path)", "Scene.GetDeltaTime()", "Scene.SetPaused(bool)", "Scene.IsPaused()",
                "UI.SetBinding(key, value)", "UI.SetVisible(widgetName, bool)", "UI.IsVisible(widgetName)", "UI.SetText(widgetName, text)", "UI.OnClicked(widgetName, fn)", "UI.SetFocus(widgetName)", "UI.Navigate(dir)", "UI.Submit()", "UI.GetFocused()", "HUD.Message(key, text, duration, r, g, b)",
                "IGUI_SetText(widgetName, text)", "IGUI_OnClicked(widgetName, fn)",
                "SaveGame(table, relPath)", "LoadGame(relPath)"
            } }
        };

        std::filesystem::path engineContentDir = FindEngineContentDir();
        nlohmann::json templatesArr = nlohmann::json::array();
        std::vector<std::string> soundsList;
        std::vector<std::string> materialsList;
        if (!engineContentDir.empty()) {
            std::error_code ec;
            std::filesystem::path templatesDir = engineContentDir / "Templates";
            if (std::filesystem::is_directory(templatesDir, ec)) {
                for (const auto& entry : std::filesystem::directory_iterator(templatesDir, ec)) {
                    if (!entry.is_directory(ec)) continue;
                    nlohmann::json tplObj;
                    tplObj["folder"] = entry.path().filename().string();
                    tplObj["name"] = entry.path().filename().string();
                    tplObj["description"] = "";
                    tplObj["mode"] = "3D";
                    std::filesystem::path manifest = entry.path() / "template.json";
                    if (std::filesystem::exists(manifest, ec)) {
                        try {
                            std::ifstream mf(manifest);
                            nlohmann::json m;
                            mf >> m;
                            if (m.contains("name") && m["name"].is_string()) tplObj["name"] = m["name"];
                            if (m.contains("description") && m["description"].is_string()) tplObj["description"] = m["description"];
                            if (m.contains("mode") && m["mode"].is_string()) tplObj["mode"] = m["mode"];
                        } catch (...) {}
                    }
                    templatesArr.push_back(tplObj);
                }
                std::sort(templatesArr.begin(), templatesArr.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
                    return a.value("name", "") < b.value("name", "");
                });
            }
            soundsList = CollectRelativeAssetFiles(engineContentDir / "Sounds", "EngineContent/Sounds", {".wav", ".ogg", ".mp3"});
            materialsList = CollectRelativeAssetFiles(engineContentDir / "materials", "EngineContent/materials", {".exmat"});
        }
        root["templates"] = templatesArr;
        root["builtInAssets"] = {
            { "primitives", { "Cube", "Sphere", "Cylinder" } },
            { "sounds", soundsList },
            { "materials", materialsList }
        };
        return root;
    }

    bool AIProjectToolkit::WriteSchemaToFile(const std::string& outputPath) {
        std::filesystem::path out(outputPath);
        if (out.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(out.parent_path(), ec);
        }
        std::ofstream f(out);
        if (!f.is_open()) return false;
        f << DumpSchemaJson().dump(2);
        return true;
    }

    ProjectValidationReport AIProjectToolkit::ValidateProject(const std::string& projectPath) {
        ProjectValidationReport report;
        report.ProjectPath = projectPath;

        std::error_code ec;
        if (!std::filesystem::exists(projectPath, ec)) {
            report.Errors.push_back("Project file not found: " + projectPath);
            return report;
        }

        std::filesystem::path projFilePath(projectPath);
        std::filesystem::path projDir = projFilePath.parent_path();
        ScopedProjectRoot rootGuard(projDir.generic_string());

        nlohmann::json projJson;
        try {
            std::ifstream pf(projFilePath);
            pf >> projJson;
            report.CheckedFiles++;
        } catch (const std::exception& e) {
            report.Errors.push_back(std::string("Invalid .exproj JSON: ") + e.what());
            return report;
        }

        report.ProjectName = projJson.value("Name", projFilePath.stem().string());
        report.Language = projJson.value("Language", "Lua");
        report.StartupLevel = projJson.value("StartupLevel", "");

        if (report.StartupLevel.empty()) {
            report.Warnings.push_back("Missing 'StartupLevel' in .exproj.");
        } else if (!AssetPathExistsInProject(projDir, report.StartupLevel)) {
            report.Errors.push_back("StartupLevel not found: " + report.StartupLevel);
        }

        // 1. Validate all .lua scripts (syntax compile check via luaL_loadfile)
        lua_State* checkL = luaL_newstate();
        if (checkL) {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(projDir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                if (entry.path().extension() == ".lua") {
                    report.CheckedFiles++;
                    std::string p = entry.path().lexically_normal().generic_string();
                    if (luaL_loadfile(checkL, p.c_str()) != LUA_OK) {
                        const char* err = lua_tostring(checkL, -1);
                        report.Errors.push_back("Lua syntax error in " + p + ": " + (err ? err : "unknown"));
                        lua_pop(checkL, 1);
                    } else {
                        lua_pop(checkL, 1); // Pop compiled chunk
                    }
                }
            }
            lua_close(checkL);
        }

        // 2. Validate .exbp Blueprints
        for (const auto& entry : std::filesystem::recursive_directory_iterator(projDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (entry.path().extension() == ".exbp") {
                report.CheckedFiles++;
                Ref<BlueprintAsset> bp;
                if (!BlueprintSerializer::Deserialize(entry.path().generic_string(), bp) || !bp) {
                    report.Errors.push_back("Failed to deserialize Blueprint: " + entry.path().generic_string());
                }
            }
        }

        // 3. Validate .exlvl Levels & referenced script/blueprint/audio/prefab assets
        for (const auto& entry : std::filesystem::recursive_directory_iterator(projDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (entry.path().extension() != ".exlvl") continue;
            report.CheckedFiles++;
            std::string levelPath = entry.path().lexically_normal().generic_string();

            nlohmann::json levelJson;
            try {
                std::ifstream lf(entry.path());
                lf >> levelJson;
            } catch (const std::exception& e) {
                report.Errors.push_back("Invalid .exlvl JSON in " + levelPath + ": " + e.what());
                continue;
            }

            const char* entitiesKey = levelJson.contains("entities")
                ? "entities"
                : (levelJson.contains("Entities") ? "Entities" : nullptr);
            if (!entitiesKey || !levelJson[entitiesKey].is_array()) {
                report.Errors.push_back("Missing 'entities' array in level: " + levelPath);
                continue;
            }

            bool hasCamera = false;
            for (const auto& ent : levelJson[entitiesKey]) {
                if (ent.contains("CameraComponent")) {
                    hasCamera = true;
                }
                if (ent.contains("NativeScriptComponent")) {
                    std::string sName = ent["NativeScriptComponent"].value("ScriptName", "");
                    if (!sName.empty() && sName.size() > 4 && sName.substr(sName.size() - 4) == ".lua") {
                        if (!AssetPathExistsInProject(projDir, sName)) {
                            report.Errors.push_back("Missing Lua script '" + sName + "' referenced by level " + levelPath);
                        }
                    }
                }
                if (ent.contains("BlueprintComponent")) {
                    std::string bpPath = ent["BlueprintComponent"].value("BlueprintPath", "");
                    if (!bpPath.empty() && !AssetPathExistsInProject(projDir, bpPath)) {
                        report.Errors.push_back("Missing Blueprint '" + bpPath + "' referenced by level " + levelPath);
                    }
                }
                if (ent.contains("AudioSourceComponent")) {
                    std::string sndPath = ent["AudioSourceComponent"].value("SoundPath", "");
                    if (!sndPath.empty() && !AssetPathExistsInProject(projDir, sndPath)) {
                        report.Warnings.push_back("Audio file not found '" + sndPath + "' referenced in " + levelPath);
                    }
                }
            }
            if (!hasCamera) {
                report.Warnings.push_back("No CameraComponent in level: " + levelPath);
            }
        }

        // 4. Validate .exprefab and .exui JSON files & asset references
        for (const auto& entry : std::filesystem::recursive_directory_iterator(projDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            const std::string ext = ToLowerTrimmed(entry.path().extension().string());
            const std::string filePath = entry.path().lexically_normal().generic_string();

            if (ext == ".exprefab") {
                report.CheckedFiles++;
                try {
                    std::ifstream pf(entry.path());
                    nlohmann::json prefabJson;
                    pf >> prefabJson;
                    if (!prefabJson.contains("entities") || !prefabJson["entities"].is_array()) {
                        report.Errors.push_back("Missing 'entities' array in prefab: " + filePath);
                    } else {
                        for (const auto& ent : prefabJson["entities"]) {
                            if (ent.contains("NativeScriptComponent")) {
                                std::string sName = ent["NativeScriptComponent"].value("ScriptName", "");
                                if (!sName.empty() && sName.size() > 4 && sName.substr(sName.size() - 4) == ".lua") {
                                    if (!AssetPathExistsInProject(projDir, sName)) {
                                        report.Errors.push_back("Missing Lua script '" + sName + "' referenced by prefab " + filePath);
                                    }
                                }
                            }
                            if (ent.contains("BlueprintComponent")) {
                                std::string bpPath = ent["BlueprintComponent"].value("BlueprintPath", "");
                                if (!bpPath.empty() && !AssetPathExistsInProject(projDir, bpPath)) {
                                    report.Errors.push_back("Missing Blueprint '" + bpPath + "' referenced by prefab " + filePath);
                                }
                            }
                        }
                    }
                } catch (const std::exception& e) {
                    report.Errors.push_back("Invalid .exprefab JSON in " + filePath + ": " + e.what());
                }
            } else if (ext == ".exui") {
                report.CheckedFiles++;
                try {
                    std::ifstream uf(entry.path());
                    nlohmann::json uiJson;
                    uf >> uiJson;
                    if (!uiJson.is_object() && !uiJson.is_array()) {
                        report.Errors.push_back("Invalid root JSON type in .exui: " + filePath);
                    }
                } catch (const std::exception& e) {
                    report.Errors.push_back("Invalid .exui JSON in " + filePath + ": " + e.what());
                }
            }
        }

        report.Valid = report.Errors.empty();
        return report;
    }

    std::vector<PlaytestInputEvent> AIProjectToolkit::ParseInputSpec(const std::string& spec) {
        std::vector<PlaytestInputEvent> events;
        std::stringstream ss(spec);
        std::string token;
        while (std::getline(ss, token, ';')) {
            if (token.empty()) continue;
            // Formats:
            //   Key:W:0-30
            //   MouseButton:Left:10-12
            //   MouseMove:120,40:5-5
            std::vector<std::string> parts;
            std::stringstream ts(token);
            std::string part;
            while (std::getline(ts, part, ':')) {
                parts.push_back(part);
            }
            if (parts.size() < 3) continue;

            int startF = 0, endF = 0;
            size_t dashPos = parts[2].find('-');
            try {
                if (dashPos != std::string::npos) {
                    startF = std::stoi(parts[2].substr(0, dashPos));
                    endF = std::stoi(parts[2].substr(dashPos + 1));
                } else {
                    startF = endF = std::stoi(parts[2]);
                }
            } catch (...) {
                continue;
            }

            std::string kind = ToLowerTrimmed(parts[0]);
            PlaytestInputEvent ev;
            ev.StartFrame = startF;
            ev.EndFrame = endF;

            if (kind == "key") {
                ev.Type = PlaytestInputEvent::ActionType::Key;
                ev.Code = ParseKeyName(parts[1]);
                if (ev.Code != KeyCode::Unknown) events.push_back(ev);
            } else if (kind == "mousebutton" || kind == "mouse") {
                ev.Type = PlaytestInputEvent::ActionType::MouseButton;
                std::string btn = ToLowerTrimmed(parts[1]);
                if (btn == "left" || btn == "lmb" || btn == "0") ev.Code = KeyCode::LeftMouseButton;
                else if (btn == "right" || btn == "rmb" || btn == "1") ev.Code = KeyCode::RightMouseButton;
                else if (btn == "middle" || btn == "mmb" || btn == "2") ev.Code = KeyCode::MiddleMouseButton;
                if (ev.Code != KeyCode::Unknown) events.push_back(ev);
            } else if (kind == "mousemove") {
                ev.Type = PlaytestInputEvent::ActionType::MouseMove;
                size_t comma = parts[1].find(',');
                if (comma != std::string::npos) {
                    try {
                        ev.MouseX = std::stof(parts[1].substr(0, comma));
                        ev.MouseY = std::stof(parts[1].substr(comma + 1));
                        events.push_back(ev);
                    } catch (...) {}
                }
            }
        }
        return events;
    }

    HeadlessPlaytestReport AIProjectToolkit::RunHeadlessPlaytest(const HeadlessPlaytestRequest& request) {
        HeadlessPlaytestReport report;
        report.ProjectPath = request.ProjectPath;

        std::error_code ec;
        if (!std::filesystem::exists(request.ProjectPath, ec)) {
            report.Errors.push_back("Project file not found: " + request.ProjectPath);
            return report;
        }

        std::filesystem::path projFile(request.ProjectPath);
        std::filesystem::path projDir = projFile.parent_path();
        ScopedProjectRoot rootGuard(projDir.generic_string());

        nlohmann::json projJson;
        try {
            std::ifstream f(projFile);
            f >> projJson;
        } catch (const std::exception& e) {
            report.Errors.push_back(std::string("Failed to parse .exproj: ") + e.what());
            return report;
        }

        std::string levelRel = !request.LevelOverride.empty()
            ? request.LevelOverride
            : projJson.value("StartupLevel", "Content/Levels/Default.exlvl");

        std::string resolvedLevel = ResolveLevelPathInProject(projDir, levelRel);
        if (resolvedLevel.empty()) {
            report.Errors.push_back("Could not locate level for playtest: " + levelRel);
            return report;
        }
        report.LoadedLevel = resolvedLevel;

        ScriptEngine::Init();

        auto scene = std::make_shared<Scene>();
        SceneSerializer serializer(scene);
        if (!serializer.Deserialize(resolvedLevel)) {
            report.Errors.push_back("Failed to deserialize level: " + resolvedLevel);
            return report;
        }

        auto& reg = scene->GetRegistry();
        report.EntityCountStart = reg.view<TagComponent>().size();

        Input::SetHeadlessMode(true);
        scene->OnRuntimeStart();

        const int totalFrames = std::max(0, request.Frames);
        const float dt = request.FixedDeltaTime > 0.0f ? request.FixedDeltaTime : (1.0f / 60.0f);

        for (int frame = 0; frame < totalFrames; ++frame) {
            Input::BeginHeadlessFrame();
            for (const auto& ev : request.Inputs) {
                bool active = (frame >= ev.StartFrame && frame <= ev.EndFrame);
                if (ev.Type == PlaytestInputEvent::ActionType::Key) {
                    if (active) Input::InjectKeyState(ev.Code, true);
                    else if (frame == ev.EndFrame + 1) Input::InjectKeyState(ev.Code, false);
                } else if (ev.Type == PlaytestInputEvent::ActionType::MouseButton) {
                    if (active) Input::InjectMouseButtonState(ev.Code, true);
                    else if (frame == ev.EndFrame + 1) Input::InjectMouseButtonState(ev.Code, false);
                } else if (ev.Type == PlaytestInputEvent::ActionType::MouseMove && active) {
                    Input::InjectMousePosition(ev.MouseX, ev.MouseY);
                }
            }

            scene->UpdateRuntime(dt);
            report.SimulatedFrames++;
            report.SimulatedSeconds += dt;
        }

        report.EntityCountEnd = reg.view<TagComponent>().size();

        for (const auto& msg : scene->GetScreenMessages()) {
            report.ScreenMessages.push_back(msg.Text);
        }

        auto* pw = reg.ctx().find<PhysicsWorld>();
        auto view = reg.view<TransformComponent, TagComponent>();
        for (auto e : view) {
            PlaytestEntitySnapshot snap;
            snap.EntityID = static_cast<uint32_t>(e);
            snap.Tag = view.get<TagComponent>(e).Tag;
            const auto& tc = view.get<TransformComponent>(e);
            snap.Position = tc.Translation;
            snap.Rotation = tc.Rotation;
            snap.Scale = tc.Scale;

            glm::mat4 worldMat = scene->GetWorldTransform(e);
            snap.WorldPosition = glm::vec3(worldMat[3]);
            glm::vec3 colZ = glm::vec3(worldMat[2]);
            glm::vec3 colY = glm::vec3(worldMat[1]);
            snap.Forward = (glm::dot(colZ, colZ) > 1e-6f) ? -glm::normalize(colZ) : glm::vec3(0.0f, 0.0f, -1.0f);
            snap.Up = (glm::dot(colY, colY) > 1e-6f) ? glm::normalize(colY) : glm::vec3(0.0f, 1.0f, 0.0f);

            if (reg.all_of<CameraComponent>(e)) {
                const auto& cam = reg.get<CameraComponent>(e);
                snap.HasCamera = true;
                snap.IsPrimaryCamera = cam.Primary;
                snap.ProjectionType = (cam.ProjectionType == CameraProjectionType::Perspective) ? "Perspective" : "Orthographic";
                snap.FovDeg = glm::degrees(cam.PerspFOV);
                snap.OrthoSize = cam.OrthoSize;
                snap.NearClip = (cam.ProjectionType == CameraProjectionType::Perspective) ? cam.PerspNear : cam.OrthoNear;
                snap.FarClip = (cam.ProjectionType == CameraProjectionType::Perspective) ? cam.PerspFar : cam.OrthoFar;
                if (snap.IsPrimaryCamera) {
                    report.HasPrimaryCamera = true;
                    if (cam.ProjectionType != CameraProjectionType::Perspective) {
                        report.Warnings.push_back("Primary camera '" + snap.Tag + "' is Orthographic (ProjectionType=0). Set ProjectionType=1 for 3D Perspective.");
                    }
                    if (snap.Up.y < 0.7f) {
                        report.Warnings.push_back("Primary camera '" + snap.Tag + "' is tilted/rolled or upside down (up.y=" + std::to_string(snap.Up.y) + ").");
                    }
                    if (snap.Forward.y < -0.8f) {
                        report.Warnings.push_back("Primary camera '" + snap.Tag + "' is pitched steeply downward (forward.y=" + std::to_string(snap.Forward.y) + ").");
                    }
                }
            }
            if (reg.all_of<NativeScriptComponent>(e)) {
                snap.HasScript = true;
                const auto& nsc = reg.get<NativeScriptComponent>(e);
                if (auto* lua = dynamic_cast<LuaScript*>(nsc.Instance)) {
                    if (*lua->m_HasError) {
                        snap.ScriptError = true;
                        report.Errors.push_back("Lua runtime error on entity '" + snap.Tag + "' (" + nsc.ScriptName + ")");
                    }
                }
            }
            snap.HasPhysicsBody = reg.any_of<RigidbodyComponent, CharacterControllerComponent>(e);
            if (snap.HasPhysicsBody && pw && pw->Get3D() != nullptr) {
                snap.LinearVelocity = pw->GetLinearVelocity(snap.EntityID);
            }
            snap.HasMeshRenderer = reg.all_of<MeshRendererComponent>(e);
            report.Entities.push_back(std::move(snap));
        }

        scene->OnRuntimeStop();
        Input::SetHeadlessMode(false);

        report.Success = report.Errors.empty();
        return report;
    }

    nlohmann::json CreateProjectReport::ToJson() const {
        return {
            { "success", Success },
            { "projectPath", ProjectPath },
            { "projectDir", ProjectDir },
            { "templateUsed", TemplateUsed },
            { "errors", Errors }
        };
    }

    nlohmann::json PackageProjectReport::ToJson() const {
        return {
            { "success", Success },
            { "projectPath", ProjectPath },
            { "outputDir", OutputDir },
            { "executablePath", ExecutablePath },
            { "configuration", Configuration },
            { "copiedFiles", CopiedFiles },
            { "prewarmedShaders", PrewarmedShaders },
            { "pakArchives", PakArchives },
            { "errors", Errors }
        };
    }

    CreateProjectReport AIProjectToolkit::CreateProject(const CreateProjectRequest& request) {
        CreateProjectReport report;
        std::string safeName;
        for (char c : request.ProjectName) {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ') {
                safeName.push_back(c);
            }
        }
        while (!safeName.empty() && safeName.back() == ' ') safeName.pop_back();
        while (!safeName.empty() && safeName.front() == ' ') safeName.erase(safeName.begin());
        if (safeName.empty()) {
            report.Errors.push_back("Invalid or empty project name.");
            return report;
        }
        if (request.ParentDir.empty()) {
            report.Errors.push_back("ParentDir is required.");
            return report;
        }

        std::error_code ec;
        std::filesystem::path projectDir = std::filesystem::path(request.ParentDir) / safeName;
        std::filesystem::create_directories(projectDir / "Content" / "Levels", ec);
        std::filesystem::create_directories(projectDir / "Content" / "Prefabs", ec);
        std::filesystem::create_directories(projectDir / "Content" / "UI", ec);
        std::filesystem::create_directories(projectDir / "Content" / "Blueprints", ec);
        std::filesystem::create_directories(projectDir / "Scripts", ec);
        if (ec) {
            report.Errors.push_back("Failed creating project directories: " + ec.message());
            return report;
        }

        std::string requestedKey = CompactKey(request.TemplateName.empty() ? "Empty" : request.TemplateName);
        std::string resolvedMode = request.Mode.empty() ? "3D" : request.Mode;
        std::filesystem::path matchedTemplateDir;
        std::filesystem::path engineContent = FindEngineContentDir();
        if (!engineContent.empty() && std::filesystem::is_directory(engineContent / "Templates", ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(engineContent / "Templates", ec)) {
                if (!entry.is_directory(ec)) continue;
                std::string folderKey = CompactKey(entry.path().filename().string());
                std::string manifestName = entry.path().filename().string();
                std::string manifestMode = resolvedMode;
                std::filesystem::path manifest = entry.path() / "template.json";
                if (std::filesystem::exists(manifest, ec)) {
                    try {
                        std::ifstream mf(manifest);
                        nlohmann::json mj;
                        mf >> mj;
                        if (mj.contains("name") && mj["name"].is_string()) manifestName = mj["name"];
                        if (mj.contains("mode") && mj["mode"].is_string()) manifestMode = mj["mode"];
                    } catch (...) {}
                }
                if (folderKey == requestedKey || CompactKey(manifestName) == requestedKey) {
                    matchedTemplateDir = entry.path();
                    report.TemplateUsed = manifestName;
                    resolvedMode = manifestMode;
                    break;
                }
            }
        }

        if (!matchedTemplateDir.empty()) {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(matchedTemplateDir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                if (entry.path().filename() == "template.json") continue;
                std::filesystem::path rel = std::filesystem::relative(entry.path(), matchedTemplateDir, ec);
                if (ec) continue;
                std::filesystem::path target = projectDir / rel;
                std::filesystem::create_directories(target.parent_path(), ec);
                std::filesystem::copy_file(entry.path(), target, std::filesystem::copy_options::overwrite_existing, ec);
            }
        } else {
            report.TemplateUsed = "Empty (fallback)";
        }

        std::filesystem::path exprojPath = projectDir / (safeName + ".exproj");
        {
            std::ofstream pf(exprojPath);
            pf << nlohmann::json({
                { "Name", safeName },
                { "EngineVersion", "0.1.0" },
                { "Language", "Lua" },
                { "Mode", resolvedMode },
                { "StartupLevel", "Content/Levels/Default.exlvl" }
            }).dump(2);
        }

        if (!std::filesystem::exists(projectDir / "Scripts" / "GameController.lua", ec) && matchedTemplateDir.empty()) {
            std::ofstream sf(projectDir / "Scripts" / "GameController.lua");
            sf << "-- " << safeName << " Starter Lua Controller\n"
               << "function OnCreate()\n"
               << "    HUD.Message('Welcome', 'Engivix Lua Project Ready!', 2.5, 0.3, 0.9, 1.0)\n"
               << "end\n\n"
               << "function OnUpdate(dt)\n"
               << "end\n";
        }

        if (!std::filesystem::exists(projectDir / "Content" / "Levels" / "Default.exlvl", ec)) {
            std::ofstream lf(projectDir / "Content" / "Levels" / "Default.exlvl");
            lf << nlohmann::json({
                { "type", "Level" },
                { "Version", 2 },
                { "entities", {
                    { { "entity", 1 }, { "TagComponent", { { "Tag", "MainCamera" } } }, { "TransformComponent", { { "Translation", { 0, 2.5, 6 } }, { "Rotation", { -0.25, 0, 0 } } } }, { "CameraComponent", { { "Primary", true }, { "ProjectionType", 0 }, { "PerspFOV", 1.15 }, { "PerspNear", 0.1 }, { "PerspFar", 1000.0 }, { "AspectRatio", 1.7778 } } } },
                    { { "entity", 2 }, { "TagComponent", { { "Tag", "Ground" } } }, { "TransformComponent", { { "Translation", { 0, -0.5, 0 } }, { "Scale", { 20, 1, 20 } } } }, { "MeshRendererComponent", { { "MeshData", 0 } } }, { "BoxColliderComponent", { { "Size", { 1, 1, 1 } } } } },
                    { { "entity", 3 }, { "TagComponent", { { "Tag", "DirectionalLight" } } }, { "TransformComponent", { { "Translation", { 0, 12, 0 } }, { "Rotation", { -0.65, 0.75, 0 } } } }, { "DirectionalLightComponent", { { "Intensity", 1.2 } } } }
                } }
            }).dump(2);
        }

        InstallProjectAISkills(projectDir, safeName, "Lua", false);

        report.ProjectDir = projectDir.lexically_normal().generic_string();
        report.ProjectPath = exprojPath.lexically_normal().generic_string();
        report.Success = true;
        return report;
    }

    size_t AIProjectToolkit::InstallProjectAISkills(
        const std::filesystem::path& projectDir,
        const std::string& projectName,
        const std::string& language,
        bool overwriteExisting
    ) {
        std::error_code ec;
        if (projectDir.empty() || !std::filesystem::exists(projectDir, ec)) {
            return 0;
        }

        const std::string safeName = projectName.empty() ? projectDir.filename().string() : projectName;
        const bool isCpp = (ToLowerTrimmed(language) == "c++" || ToLowerTrimmed(language) == "cpp");

        std::filesystem::path skillsDstRoot = projectDir / ".agents" / "skills";
        std::filesystem::create_directories(skillsDstRoot, ec);

        size_t installedSkills = 0;
        std::filesystem::path skillsSrcRoot = FindAISkillsSourceDir();
        if (!skillsSrcRoot.empty()) {
            for (const auto& entry : std::filesystem::directory_iterator(skillsSrcRoot, ec)) {
                if (ec || !entry.is_directory(ec)) continue;
                std::string skillName = entry.path().filename().string();
                if (!isCpp && skillName == "engivix-cpp-gameplay") {
                    continue;
                }
                std::filesystem::path srcSkillMd = entry.path() / "SKILL.md";
                if (!std::filesystem::exists(srcSkillMd, ec)) continue;

                std::filesystem::path dstSkillDir = skillsDstRoot / skillName;
                std::filesystem::create_directories(dstSkillDir, ec);
                std::filesystem::path dstSkillMd = dstSkillDir / "SKILL.md";
                if (overwriteExisting || !std::filesystem::exists(dstSkillMd, ec)) {
                    if (std::filesystem::copy_file(srcSkillMd, dstSkillMd, std::filesystem::copy_options::overwrite_existing, ec)) {
                        installedSkills++;
                    }
                } else {
                    installedSkills++;
                }
            }
        }

        std::filesystem::path agentsPath = projectDir / "AGENTS.md";
        if (overwriteExisting || !std::filesystem::exists(agentsPath, ec)) {
            std::ofstream agentsFile(agentsPath);
            if (agentsFile.is_open()) {
                agentsFile << "# " << safeName << " — Engivix AI Game Project Guide\n\n"
                           << "## Rules (" << (isCpp ? "C++ / ScriptableEntity" : "Zero-C++ Lua") << " Project)\n"
                           << "- Author assets inside `Content/Levels/*.exlvl`, `Content/Materials/*.exmat`, `Content/Blueprints/*.exbp`, `Content/UI/*.exui`, `Content/Prefabs/*.exprefab`, and `Scripts/*.lua`.\n"
                           << "- Use portable relative paths (e.g., `Scripts/Player.lua`, `Content/Levels/Default.exlvl`, `EngineContent/models/Sphere.glb`).\n"
                           << "- Coordinate system: `+Y Up`, `-Z Forward`, meters, Euler radians for `.exlvl` `Rotation`.\n\n"
                           << "## Modular AI Skills (`.agents/skills/`)\n"
                           << "Load the specialized skill matching the task before editing project files:\n"
                           << "- `engivix-project-workflow` — `.exproj`, CLI validation/playtest, Development vs Shipping `.pak` builds\n"
                           << "- `engivix-lua-gameplay` — `Scripts/*.lua` lifecycle, Input, Physics, Camera, Audio, UI bindings\n"
                           << "- `engivix-blueprint-graph` — `.exbp` Blueprint JSON schema & `GraphNodeRegistry` nodes\n"
                           << "- `engivix-material-shaders` — `.exmat` PBR parameters, blend modes, shading models, textures\n"
                           << "- `engivix-level-ecs` — `.exlvl`/`.exprefab` ECS components, colliders, primitives\n"
                           << "- `engivix-ui-hud` — `.exui` widgets, anchors, `InputGlyph`, data bindings\n";
                if (isCpp) {
                    agentsFile << "- `engivix-cpp-gameplay` — `ScriptableEntity`, `build.bat`, `Gameplay.dll` hot-reload\n";
                }
                agentsFile << "\n## CLI Schema, Validation & Headless Playtest\n"
                           << "- `EngivixProjectTool.exe dump-schema --out schema.json`\n"
                           << "- `EngivixProjectTool.exe validate --project " << safeName << ".exproj`\n"
                           << "- `EngivixProjectTool.exe playtest --project " << safeName << ".exproj --frames 60`\n"
                           << "- `EngivixProjectTool.exe install-skills --project " << safeName << ".exproj`\n";
            }
        }

        return installedSkills;
    }

    namespace {
        bool IsFileLockedForOverwrite(const std::filesystem::path& filePath) {
            std::error_code ec;
            if (!std::filesystem::exists(filePath, ec) || !std::filesystem::is_regular_file(filePath, ec)) {
                return false;
            }
#ifdef _WIN32
            HANDLE h = CreateFileW(
                filePath.c_str(),
                GENERIC_WRITE | DELETE,
                0,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr
            );
            if (h == INVALID_HANDLE_VALUE) {
                const DWORD err = GetLastError();
                if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION || err == ERROR_ACCESS_DENIED) {
                    return true;
                }
            } else {
                CloseHandle(h);
            }
#endif
            return false;
        }

        const std::vector<std::string>& GetRuntimeDllNames(bool isShipping) {
            static const std::vector<std::string> kShippingDlls = {
                "Engine.dll", "Engivix.Renderer.dll", "Engivix.Foundation.dll", "Engivix.Platform.dll",
                "Engivix.VFS.dll", "EngivixUI_Core.dll", "Engivix.Physics2D.dll", "Engivix.Physics3D.dll",
                "Engined.dll", "Engivix.Rendererd.dll", "Engivix.Foundationd.dll", "Engivix.Platformd.dll",
                "Engivix.VFSd.dll", "EngivixUI_Cored.dll", "Engivix.Physics2Dd.dll", "Engivix.Physics3Dd.dll"
            };
            static const std::vector<std::string> kDevDlls = {
                "Engined.dll", "Engivix.Rendererd.dll", "Engivix.Foundationd.dll", "Engivix.Platformd.dll",
                "Engivix.VFSd.dll", "EngivixUI_Cored.dll", "Engivix.Physics2Dd.dll", "Engivix.Physics3Dd.dll",
                "Engine.dll", "Engivix.Renderer.dll", "Engivix.Foundation.dll", "Engivix.Platform.dll",
                "Engivix.VFS.dll", "EngivixUI_Core.dll", "Engivix.Physics2D.dll", "Engivix.Physics3D.dll"
            };
            return isShipping ? kShippingDlls : kDevDlls;
        }

        bool CheckPackageOutputWritable(
            const std::string& projName,
            const std::filesystem::path& outDir,
            bool isShipping,
            PackageProjectReport& report
        ) {
            std::error_code ec;
            if (!std::filesystem::exists(outDir, ec)) {
                return true;
            }

            std::vector<std::filesystem::path> checkFiles;
            checkFiles.push_back(outDir / (projName + ".exe"));
            for (const auto& dll : GetRuntimeDllNames(isShipping)) {
                checkFiles.push_back(outDir / dll);
            }
            if (isShipping) {
                checkFiles.push_back(outDir / "EngineContent.pak");
                checkFiles.push_back(outDir / "Content.pak");
                checkFiles.push_back(outDir / "Scripts.pak");
            }

            for (const auto& candidate : checkFiles) {
                if (IsFileLockedForOverwrite(candidate)) {
                    const std::string lockPath = candidate.lexically_normal().generic_string();
                    const std::string msg = "Close " + projName + ".exe before packaging (file in use: " + lockPath + ").";
                    ENG_CORE_ERROR("PackageProject pre-flight lock check failed: {}", msg);
                    report.Errors.push_back(msg);
                    return false;
                }
            }
            return true;
        }

        bool PackageSingleConfiguration(
            const std::filesystem::path& projFile,
            const std::filesystem::path& projDir,
            const std::string& startupLevel,
            const std::filesystem::path& outDir,
            const std::string& binDirOverride,
            bool isShipping,
            PackageProjectReport& report
        ) {
            std::error_code ec;
            const std::string projName = projFile.stem().string();

            std::filesystem::path binDir = FindRuntimeBinDir(binDirOverride, isShipping);
            if (binDir.empty()) {
                report.Errors.push_back("Could not locate EngivixPlayer.exe runtime binary directory.");
                return false;
            }

            std::filesystem::create_directories(outDir, ec);
            if (ec) {
                report.Errors.push_back("Failed creating package output directory: " + ec.message());
                return false;
            }

            std::filesystem::path exeTarget = outDir / (projName + ".exe");
            if (!std::filesystem::copy_file(binDir / "EngivixPlayer.exe", exeTarget, std::filesystem::copy_options::overwrite_existing, ec)) {
                report.Errors.push_back("Failed copying EngivixPlayer.exe: " + ec.message());
                return false;
            }
            report.CopiedFiles++;
            report.ExecutablePath = exeTarget.lexically_normal().generic_string();

            for (const auto& dll : GetRuntimeDllNames(isShipping)) {
                std::filesystem::path srcDll = binDir / dll;
                if (std::filesystem::exists(srcDll, ec)) {
                    if (!std::filesystem::copy_file(srcDll, outDir / dll, std::filesystem::copy_options::overwrite_existing, ec)) {
                        report.Errors.push_back("Close " + projName + ".exe before packaging (failed copying " + dll + ": " + ec.message() + ").");
                        return false;
                    }
                    report.CopiedFiles++;
                }
            }

            if (!CopyTreeFiltered(binDir / "assets", outDir / "assets", "", report.CopiedFiles, report.Errors)) return false;
            if (!CopyTreeFiltered(binDir / "Fonts", outDir / "Fonts", "", report.CopiedFiles, report.Errors)) return false;

            std::filesystem::path engineContentSrc = std::filesystem::exists(binDir / "EngineContent", ec)
                ? (binDir / "EngineContent")
                : FindEngineContentDir();
            if (!engineContentSrc.empty()) {
                auto engineStats = SmartBuildStripper::StripAndStageEngineContent(projDir, engineContentSrc, outDir / "EngineContent", startupLevel);
                report.CopiedFiles += engineStats.RetainedAssets;
            }

            // Precompile engine NVRHI shader bytecode into EngineContent/Shaders/Cache/NVRHI
            // so first-run gameplay loads binary shaders cleanly from EngineContent / EngineContent.pak.
            if (std::filesystem::exists(outDir / "EngineContent", ec)) {
                NVRHIBackend targetBackend = NVRHIBackend::D3D11;
                try {
                    std::ifstream pf(projFile);
                    if (pf.is_open()) {
                        nlohmann::json pj;
                        pf >> pj;
                        std::string rhiStr = ToLowerTrimmed(pj.value("RHIBackend", "Direct3D 11"));
                        if (rhiStr.find("12") != std::string::npos || rhiStr == "dx12" || rhiStr == "d3d12") {
                            targetBackend = NVRHIBackend::D3D12;
                        } else if (rhiStr.find("vulkan") != std::string::npos) {
                            targetBackend = NVRHIBackend::Vulkan;
                        }
                    }
                } catch (...) {}

                const std::filesystem::path shaderCacheOut = outDir / "EngineContent" / "Shaders" / "Cache" / "NVRHI";
                auto preReport = NVRHIPipelineCache::Get().PrecompileEngineShaders(targetBackend, shaderCacheOut);
                const size_t backendOk = preReport.CompiledCount + preReport.CachedCount;
                report.PrewarmedShaders += backendOk;
                report.CopiedFiles += backendOk;
                if (targetBackend != NVRHIBackend::D3D11) {
                    auto d3d11Report = NVRHIPipelineCache::Get().PrecompileEngineShaders(NVRHIBackend::D3D11, shaderCacheOut);
                    const size_t fallbackOk = d3d11Report.CompiledCount + d3d11Report.CachedCount;
                    report.PrewarmedShaders += fallbackOk;
                    report.CopiedFiles += fallbackOk;
                }
            }

            if (isShipping) {
                auto contentStats = SmartBuildStripper::StripAndStageContent(projDir, outDir / "Content", startupLevel);
                report.CopiedFiles += contentStats.RetainedAssets;
            } else {
                if (!CopyTreeFiltered(projDir / "Content", outDir / "Content", "", report.CopiedFiles, report.Errors)) return false;
            }

            if (!CopyTreeFiltered(projDir / "Scripts", outDir / "Scripts", "", report.CopiedFiles, report.Errors)) return false;

            if (std::filesystem::copy_file(projFile, outDir / projFile.filename(), std::filesystem::copy_options::overwrite_existing, ec)) {
                report.CopiedFiles++;
            }
            if (std::filesystem::copy_file(projFile, outDir / "game.exproj", std::filesystem::copy_options::overwrite_existing, ec)) {
                report.CopiedFiles++;
            }

            // Dual-format Animation Cooking: pre-cook all .exanim JSON files into binary ENGANIM1 v1
            // blobs inside <outDir>/.engivix_ddc/Animations/ so shipped builds load instantly on frame 1
            // while keeping human/AI-readable .exanim JSON in Development & source control.
            if (std::filesystem::exists(outDir / "Content", ec)) {
                const std::string prevDdcDir = DerivedDataCache::GetCacheDirectory();
                const std::filesystem::path pkgDdcDir = outDir / ".engivix_ddc";
                std::filesystem::create_directories(pkgDdcDir, ec);
                DerivedDataCache::SetCacheDirectory(pkgDdcDir.string());
                AnimationClip::ClearCache();

                uint32_t cookedAnimCount = 0;
                for (const auto& entry : std::filesystem::recursive_directory_iterator(outDir / "Content", ec)) {
                    if (ec || !entry.is_regular_file(ec)) continue;
                    std::string ext = entry.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (ext == ".exanim") {
                        if (auto clip = AnimationClip::LoadFromFile(entry.path().string())) {
                            cookedAnimCount++;
                            if (isShipping) {
                                std::vector<uint8_t> cookedBytes;
                                if (clip->SerializeCookedBinary(cookedBytes) && !cookedBytes.empty()) {
                                    std::ofstream outBin(entry.path(), std::ios::binary | std::ios::trunc);
                                    if (outBin.is_open()) {
                                        outBin.write(reinterpret_cast<const char*>(cookedBytes.data()), static_cast<std::streamsize>(cookedBytes.size()));
                                    }
                                }
                            }
                        }
                    }
                }
                if (cookedAnimCount > 0) {
                    ENG_CORE_INFO("[Package] Pre-cooked {} .exanim clip(s) into DDC '{}'", cookedAnimCount, pkgDdcDir.generic_string());
                }
                AnimationClip::ClearCache();
                DerivedDataCache::SetCacheDirectory(prevDdcDir);
            }

            if (isShipping) {
                auto packDirToPak = [&](const std::string& dirName, const std::string& pakName) -> bool {
                    std::filesystem::path srcDir = outDir / dirName;
                    std::filesystem::path dstPak = outDir / pakName;
                    if (!std::filesystem::exists(srcDir, ec)) return true;

                    bool hasFiles = false;
                    for (const auto& entry : std::filesystem::recursive_directory_iterator(srcDir, ec)) {
                        if (!ec && entry.is_regular_file(ec)) {
                            hasFiles = true;
                            break;
                        }
                    }
                    if (!hasFiles) {
                        std::filesystem::remove_all(srcDir, ec);
                        return true;
                    }

                    if (!VFS::BuildPak(srcDir.string(), dstPak.string(), true, true)) {
                        report.Errors.push_back("Failed building Shipping EPAK v2 archive: " + pakName);
                        return false;
                    }
                    std::filesystem::remove_all(srcDir, ec);
                    report.PakArchives.push_back(dstPak.lexically_normal().generic_string());
                    return true;
                };

                if (!packDirToPak("EngineContent", "EngineContent.pak")) return false;
                if (!packDirToPak("Content", "Content.pak")) return false;
                if (!packDirToPak("Scripts", "Scripts.pak")) return false;
            } else {
                std::filesystem::remove(outDir / "EngineContent.pak", ec);
                std::filesystem::remove(outDir / "Content.pak", ec);
                std::filesystem::remove(outDir / "Scripts.pak", ec);
            }

            return true;
        }
    }

    PackageProjectReport AIProjectToolkit::PackageProject(const PackageProjectRequest& request) {
        PackageProjectReport report;
        report.ProjectPath = request.ProjectPath;

        std::error_code ec;
        if (!std::filesystem::exists(request.ProjectPath, ec)) {
            report.Errors.push_back("Project file not found: " + request.ProjectPath);
            return report;
        }

        if (!request.SkipValidation) {
            auto val = ValidateProject(request.ProjectPath);
            if (!val.Valid) {
                report.Errors = val.Errors;
                return report;
            }
        }

        std::filesystem::path projFile(request.ProjectPath);
        std::filesystem::path projDir = projFile.parent_path();

        std::string exprojCfg;
        std::string startupLevel;
        try {
            std::ifstream pf(projFile);
            nlohmann::json pj;
            pf >> pj;
            exprojCfg = pj.value("BuildConfiguration", "");
            startupLevel = pj.value("StartupLevel", "");
        } catch (...) {}

        std::string rawCfg = ToLowerTrimmed(!request.BuildConfiguration.empty() ? request.BuildConfiguration : exprojCfg);
        std::vector<std::pair<std::string, bool>> targets;
        if (rawCfg == "both") {
            targets = { { "Development", false }, { "Shipping", true } };
            report.Configuration = "Both";
        } else if (rawCfg == "shipping" || rawCfg == "release") {
            targets = { { "Shipping", true } };
            report.Configuration = "Shipping";
        } else {
            targets = { { "Development", false } };
            report.Configuration = "Development";
        }

        const std::string projName = projFile.stem().string();
        const bool hasExplicitOutDir = !request.OutputDir.empty();
        const std::filesystem::path baseOut = hasExplicitOutDir
            ? std::filesystem::path(request.OutputDir)
            : (projDir / "build");

        // Pre-flight check: fail fast before building any .pak archives if the target .exe/.dll/.pak is locked by a running instance
        for (const auto& [cfgName, isShipping] : targets) {
            const std::filesystem::path targetDir = (hasExplicitOutDir && targets.size() == 1)
                ? baseOut
                : (baseOut / cfgName);
            if (!CheckPackageOutputWritable(projName, targetDir, isShipping, report)) {
                return report;
            }
        }

        std::filesystem::path lastTargetDir = baseOut;
        for (const auto& [cfgName, isShipping] : targets) {
            const std::filesystem::path targetDir = (hasExplicitOutDir && targets.size() == 1)
                ? baseOut
                : (baseOut / cfgName);
            lastTargetDir = targetDir;
            if (!PackageSingleConfiguration(projFile, projDir, startupLevel, targetDir, request.BinDirOverride, isShipping, report)) {
                return report;
            }
        }

        report.OutputDir = (targets.size() == 1 ? lastTargetDir : baseOut).lexically_normal().generic_string();
        report.Success = report.Errors.empty();
        return report;
    }

}
