#include "Engivix/EditorSupport/AIProjectToolkit.h"
#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include "SceneAuthoring.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/DerivedDataCache.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Physics/PhysicsWorld2D.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>

using namespace Engivix;

static void PrintUsage() {
    std::cout << "EngivixProjectTool - AI-Native Creation, Validation, Playtest & Packaging CLI\n\n"
              << "Commands:\n"
              << "  dump-schema [--out <schema.json>]\n"
              << "  create      --name <ProjectName> --dir <ParentDir> [--template Empty|EndlessRunner|FirstPerson] [--out <report.json>]\n"
              << "  validate    --project <path.exproj> [--out <report.json>]\n"
              << "  playtest       --project <path.exproj> [--level <path.exlvl>] [--frames <N>] [--inputs <spec>] [--out <report.json>]\n"
              << "  package           --project <path.exproj> [--config Development|Shipping|Both] [--out-dir <distDir>] [--bin-dir <binDir>] [--out <report.json>]\n"
              << "  precompile-shaders [--backend D3D11|D3D12|Vulkan|All] [--out-dir <dir>] [--out <report.json>]\n"
              << "  install-skills    --project <path.exproj> [--out <report.json>]\n"
              << "  import            --source <model.fbx|dir> [--profile vehicle|character|prop|default] [--hierarchy] [--import-out <dir>] [--out <report.json>]\n"
              << "  add-entity        --project <path.exproj> [--level <path.exlvl>] --tag <Name> [--parent <tag|uuid>] [--pos x,y,z] [--rot rx,ry,rz] [--scale sx,sy,sz] [--mesh <p>] [--material <p>] [--collider box[:trigger][:friction=F][:restitution=R]] [--light point|spot|directional[:color=r,g,b][:intensity=I][:range=R][:falloff=F][:inner=A][:outer=B]] [--out <report.json>]\n"
              << "  set-component     --project <path.exproj> [--level <path.exlvl>] --entity <tag|uuid> [--tag <NewName>] [--pos x,y,z] [--rot rx,ry,rz] [--scale sx,sy,sz] [--mesh <p>] [--material <p>] [--collider ...] [--light ...] [--out <report.json>]\n"
              << "  delete-entity     --project <path.exproj> [--level <path.exlvl>] --entity <tag|uuid> [--out <report.json>]\n"
              << "  set-parent        --project <path.exproj> [--level <path.exlvl>] --entity <tag|uuid> --parent <tag|uuid|none> [--out <report.json>]\n"
              << "  array-spawn       --project <path.exproj> [--level <path.exlvl>] --tag <Prefix> --pos x,y,z --step dx,dy,dz --count <N> [--rot rx,ry,rz] [--scale sx,sy,sz] [--mesh <p>] [--material <p>] [--collider ...] [--light ...] [--parent <tag|uuid>] [--out <report.json>]\n"
              << "  create-material   --project <path.exproj> --name <MatName> [--mat-out <file.exmat>] [--albedo r,g,b[,a]] [--emissive r,g,b] [--metallic F] [--roughness F] [--opacity F] [--blend opaque|masked|translucent|additive] [--two-sided] [--world-uv F] [--out <report.json>]\n"
              << "  generate-pbr-texture --project <path.exproj> --preset sand|stone|cobblestone|asphalt|wood|metal|brick|concrete|grass|marble --name <Prefix> [--size 256|512|1024|2048] [--seed N] [--tiles N] [--tint r,g,b] [--normal-strength F] [--roughness-scale F] [--wetness 0..1] [--orm] [--tex-out <dir>] [--create-material <MatName>] [--mat-out <file.exmat>] [--world-uv F] [--out <report.json>]\n"
              << "  build-road-spline --project <path.exproj> [--out-mesh <file.exmesh>] [--width F] [--segments N] [--points \"x,y,z,bank;...\"] [--open] [--out <report.json>]\n"
              << "  generate-lods     --project <path.exproj> [--level <path.exlvl>] --entity <tag|uuid> [--out <report.json>]\n"
              << "  scatter-city      --project <path.exproj> [--level <path.exlvl>] [--count <N>] [--out <report.json>]\n"
              << "  organize-outliner --project <path.exproj> [--level <path.exlvl>] [--clear] [--out <report.json>]\n"
              << "  inspect-anim      --anim <path.exanim|dir> [--bones] [--out <report.json>]\n";
}

static bool WriteJsonOutput(const std::string& outPath, const nlohmann::json& j) {
    if (outPath.empty()) {
        std::cout << j.dump(2) << "\n";
        return true;
    }
    std::filesystem::path p(outPath);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
    std::ofstream f(p);
    if (!f.is_open()) {
        std::cerr << "Failed to open output file: " << outPath << "\n";
        return false;
    }
    f << j.dump(2) << "\n";
    return true;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        PrintUsage();
        return 1;
    }

    Log::Init();
    VFS::Init();

    std::string cmd = argv[1];
    std::string projectPath;
    std::string projectName;
    std::string parentDir;
    std::string templateName = "Empty";
    std::string levelOverride;
    std::string outPath;
    std::string outDir;
    std::string binDir;
    std::string buildConfig;
    std::string backendName = "D3D11";
    std::string inputSpec;
    std::string sourcePath;
    std::string profileName = "default";
    std::string importOutDir;
    bool hierarchyMode = false;
    int frames = 60;
    CLI::SceneAuthoringArgs sa;

    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        if ((arg == "--project" || arg == "-p") && i + 1 < argc) {
            projectPath = argv[++i];
        } else if ((arg == "--name" || arg == "-n") && i + 1 < argc) {
            projectName = argv[++i];
        } else if ((arg == "--dir" || arg == "-d") && i + 1 < argc) {
            parentDir = argv[++i];
        } else if ((arg == "--template" || arg == "-t") && i + 1 < argc) {
            templateName = argv[++i];
        } else if ((arg == "--level" || arg == "-l") && i + 1 < argc) {
            levelOverride = argv[++i];
        } else if ((arg == "--out" || arg == "-o") && i + 1 < argc) {
            outPath = argv[++i];
        } else if ((arg == "--out-dir") && i + 1 < argc) {
            outDir = argv[++i];
        } else if ((arg == "--bin-dir") && i + 1 < argc) {
            binDir = argv[++i];
        } else if ((arg == "--config" || arg == "-c") && i + 1 < argc) {
            buildConfig = argv[++i];
        } else if ((arg == "--backend" || arg == "-b") && i + 1 < argc) {
            backendName = argv[++i];
        } else if ((arg == "--frames" || arg == "-f") && i + 1 < argc) {
            try { frames = std::stoi(argv[++i]); } catch (...) {}
        } else if ((arg == "--inputs" || arg == "-i") && i + 1 < argc) {
            inputSpec = argv[++i];
        } else if ((arg == "--source" || arg == "-s") && i + 1 < argc) {
            sourcePath = argv[++i];
        } else if ((arg == "--profile") && i + 1 < argc) {
            profileName = argv[++i];
        } else if (arg == "--hierarchy") {
            hierarchyMode = true;
        } else if (arg == "--import-out" && i + 1 < argc) {
            importOutDir = argv[++i];
        } else if (arg == "--tag" && i + 1 < argc) {
            sa.Tag = argv[++i];
        } else if (arg == "--entity" && i + 1 < argc) {
            sa.EntityTarget = argv[++i];
        } else if (arg == "--parent" && i + 1 < argc) {
            sa.ParentTarget = argv[++i];
        } else if (arg == "--mesh" && i + 1 < argc) {
            sa.MeshPath = argv[++i];
        } else if (arg == "--material" && i + 1 < argc) {
            sa.MaterialPath = argv[++i];
        } else if (arg == "--collider" && i + 1 < argc) {
            sa.ColliderSpec = argv[++i];
        } else if (arg == "--light" && i + 1 < argc) {
            sa.LightSpec = argv[++i];
        } else if (arg == "--player-start" && i + 1 < argc) {
            sa.PlayerStartSpec = argv[++i];
        } else if (arg == "--pos" && i + 1 < argc) {
            sa.PosSpec = argv[++i];
        } else if (arg == "--rot" && i + 1 < argc) {
            sa.RotSpec = argv[++i];
        } else if (arg == "--scale" && i + 1 < argc) {
            sa.ScaleSpec = argv[++i];
        } else if (arg == "--step" && i + 1 < argc) {
            sa.StepSpec = argv[++i];
        } else if (arg == "--count" && i + 1 < argc) {
            try { sa.Count = std::stoi(argv[++i]); } catch (...) {}
        } else if (arg == "--mat-out" && i + 1 < argc) {
            sa.MatOutPath = argv[++i];
        } else if (arg == "--albedo" && i + 1 < argc) {
            sa.AlbedoSpec = argv[++i];
        } else if (arg == "--emissive" && i + 1 < argc) {
            sa.EmissiveSpec = argv[++i];
        } else if (arg == "--metallic" && i + 1 < argc) {
            try { sa.Metallic = std::stof(argv[++i]); } catch (...) {}
        } else if (arg == "--roughness" && i + 1 < argc) {
            try { sa.Roughness = std::stof(argv[++i]); } catch (...) {}
        } else if (arg == "--opacity" && i + 1 < argc) {
            try { sa.Opacity = std::stof(argv[++i]); } catch (...) {}
        } else if (arg == "--world-uv" && i + 1 < argc) {
            try { sa.WorldUVScale = std::stof(argv[++i]); } catch (...) {}
        } else if (arg == "--blend" && i + 1 < argc) {
            sa.BlendModeStr = argv[++i];
        } else if (arg == "--two-sided") {
            sa.TwoSided = true;
        } else if (arg == "--out-mesh" && i + 1 < argc) {
            sa.RoadOutMesh = argv[++i];
        } else if (arg == "--points" && i + 1 < argc) {
            sa.RoadPointsSpec = argv[++i];
        } else if (arg == "--width" && i + 1 < argc) {
            try { sa.RoadWidth = std::stof(argv[++i]); } catch (...) {}
        } else if (arg == "--segments" && i + 1 < argc) {
            try { sa.RoadSegments = std::stoi(argv[++i]); } catch (...) {}
        } else if (arg == "--open") {
            sa.RoadClosed = false;
        } else if (arg == "--preset" && i + 1 < argc) {
            sa.TexPreset = argv[++i];
        } else if (arg == "--size" && i + 1 < argc) {
            try { sa.TexSize = static_cast<uint32_t>(std::stoul(argv[++i])); } catch (...) {}
        } else if (arg == "--seed" && i + 1 < argc) {
            try { sa.TexSeed = static_cast<uint32_t>(std::stoul(argv[++i])); } catch (...) {}
        } else if (arg == "--tiles" && i + 1 < argc) {
            try { sa.TexTileRepeat = static_cast<uint32_t>(std::stoul(argv[++i])); } catch (...) {}
        } else if (arg == "--tint" && i + 1 < argc) {
            sa.TexTintSpec = argv[++i];
        } else if (arg == "--normal-strength" && i + 1 < argc) {
            try { sa.TexNormalStrength = std::stof(argv[++i]); } catch (...) {}
        } else if (arg == "--roughness-scale" && i + 1 < argc) {
            try { sa.TexRoughnessScale = std::stof(argv[++i]); } catch (...) {}
        } else if (arg == "--wetness" && i + 1 < argc) {
            try { sa.TexWetness = std::stof(argv[++i]); } catch (...) {}
        } else if (arg == "--orm") {
            sa.TexGenerateORM = true;
        } else if (arg == "--tex-out" && i + 1 < argc) {
            sa.TexOutDir = argv[++i];
        } else if (arg == "--create-material") {
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                sa.TexCreateMaterialName = argv[++i];
            } else {
                sa.TexCreateMaterialName = "__AUTO__";
            }
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return 0;
        }
    }

    // Smartly resolve --project when user passes a project folder instead of the .exproj file path
    if (!projectPath.empty()) {
        std::error_code projEc;
        std::filesystem::path pp(projectPath);
        if (std::filesystem::is_directory(pp, projEc)) {
            for (const auto& entry : std::filesystem::directory_iterator(pp, projEc)) {
                if (entry.is_regular_file(projEc) && entry.path().extension() == ".exproj") {
                    projectPath = entry.path().generic_string();
                    break;
                }
            }
        }
    }

    if (cmd == "dump-schema") {
        auto schema = AIProjectToolkit::DumpSchemaJson();
        return WriteJsonOutput(outPath, schema) ? 0 : 1;
    }

    if (cmd == "create") {
        if (projectName.empty() || parentDir.empty()) {
            std::cerr << "Missing --name <ProjectName> or --dir <ParentDir>\n";
            return 1;
        }
        CreateProjectRequest req;
        req.ProjectName = projectName;
        req.ParentDir = parentDir;
        req.TemplateName = templateName;
        auto report = AIProjectToolkit::CreateProject(req);
        WriteJsonOutput(outPath, report.ToJson());
        return report.Success ? 0 : 2;
    }

    if (cmd == "inspect-anim") {
        std::string animPath;
        bool includeBones = false;
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--anim" && i + 1 < argc) animPath = argv[++i];
            else if (a == "--bones") includeBones = true;
        }
        if (animPath.empty()) {
            std::cerr << "Missing --anim <path.exanim|dir>\n";
            return 1;
        }

        std::error_code ec;
        std::filesystem::path target(animPath);
        if (!std::filesystem::exists(target, ec)) {
            nlohmann::json err = { {"success", false}, {"error", "Path not found: " + animPath} };
            WriteJsonOutput(outPath, err);
            return 2;
        }

        auto inspectOne = [&](const std::filesystem::path& file) -> nlohmann::json {
            nlohmann::json summary;
            summary["file"] = file.generic_string();
            const uint64_t fileBytes = std::filesystem::file_size(file, ec);
            summary["fileSizeKB"] = std::round((static_cast<double>(fileBytes) / 1024.0) * 100.0) / 100.0;

            std::ifstream in(file);
            if (!in.is_open()) {
                summary["success"] = false;
                summary["error"] = "Failed to open file";
                return summary;
            }
            nlohmann::json j;
            try { in >> j; } catch (const std::exception& e) {
                summary["success"] = false;
                summary["error"] = std::string("Invalid JSON: ") + e.what();
                return summary;
            }

            summary["success"] = true;
            summary["name"] = j.value("name", file.stem().string());
            float fps = j.value("fps", 25.0f);
            float durSec = j.value("duration", 0.0f);
            float totalFrames = durSec * fps;
            if (j.contains("Metadata") && j["Metadata"].is_object()) {
                const auto& meta = j["Metadata"];
                if (meta.contains("TicksPerSecond") && meta["TicksPerSecond"].is_number())
                    fps = meta["TicksPerSecond"].get<float>();
                if (meta.contains("TotalFrames") && meta["TotalFrames"].is_number())
                    totalFrames = meta["TotalFrames"].get<float>();
                if (durSec <= 0.0f && fps > 0.0001f)
                    durSec = totalFrames / fps;
                if (meta.contains("AnimationPath") && meta["AnimationPath"].is_string())
                    summary["sourceAnimation"] = meta["AnimationPath"].get<std::string>();
            }
            summary["fps"] = fps;
            summary["durationSec"] = std::round(durSec * 1000.0f) / 1000.0f;
            summary["totalFrames"] = totalFrames;

            uint64_t totalPos = 0, totalRot = 0, totalScale = 0;
            nlohmann::json boneNames = nlohmann::json::array();
            uint32_t channelCount = 0;
            if (j.contains("tracks") && j["tracks"].is_object()) {
                channelCount = static_cast<uint32_t>(j["tracks"].size());
                for (auto it = j["tracks"].begin(); it != j["tracks"].end(); ++it) {
                    if (includeBones) boneNames.push_back(it.key());
                    if (!it.value().is_object()) continue;
                    if (it.value().contains("positions") && it.value()["positions"].is_array())
                        totalPos += it.value()["positions"].size();
                    if (it.value().contains("rotations") && it.value()["rotations"].is_array())
                        totalRot += it.value()["rotations"].size();
                    if (it.value().contains("scales") && it.value()["scales"].is_array())
                        totalScale += it.value()["scales"].size();
                }
            }
            summary["channelCount"] = channelCount;
            summary["totalPosKeys"] = totalPos;
            summary["totalRotKeys"] = totalRot;
            summary["totalScaleKeys"] = totalScale;
            if (includeBones) summary["bones"] = boneNames;

            nlohmann::json notifies = nlohmann::json::array();
            if (j.contains("notifies") && j["notifies"].is_array()) {
                for (const auto& n : j["notifies"]) {
                    if (!n.is_object()) continue;
                    notifies.push_back({
                        { "name", n.value("name", std::string("")) },
                        { "time", n.value("time", n.value("timeStamp", 0.0f)) },
                        { "payload", n.value("payload", std::string("")) }
                    });
                }
            } else if (j.contains("Notifies") && j["Notifies"].is_array()) {
                for (const auto& n : j["Notifies"]) {
                    if (!n.is_object()) continue;
                    notifies.push_back({
                        { "name", n.value("Name", std::string("")) },
                        { "time", n.value("TimeStamp", 0.0f) },
                        { "payload", n.value("Payload", std::string("")) }
                    });
                }
            }
            summary["notifyCount"] = notifies.size();
            summary["notifies"] = notifies;

            uint64_t ddcKey = DerivedDataCache::ComputeFileHash(file.string());
            if (ddcKey != 0) ddcKey = DerivedDataCache::ComputeStringHash("ENGANIM1_v1", ddcKey);
            summary["hasCookedBinaryCache"] = (ddcKey != 0) && DerivedDataCache::Contains("Animations", ddcKey);
            return summary;
        };

        if (std::filesystem::is_directory(target, ec)) {
            nlohmann::json items = nlohmann::json::array();
            for (const auto& entry : std::filesystem::directory_iterator(target, ec)) {
                if (!entry.is_regular_file()) continue;
                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (ext == ".exanim") {
                    items.push_back(inspectOne(entry.path()));
                }
            }
            nlohmann::json report = {
                { "success", true },
                { "directory", target.generic_string() },
                { "count", items.size() },
                { "animations", items }
            };
            WriteJsonOutput(outPath, report);
            return 0;
        } else {
            nlohmann::json rep = inspectOne(target);
            WriteJsonOutput(outPath, rep);
            return rep.value("success", false) ? 0 : 2;
        }
    }

    if (cmd == "organize-outliner") {
        if (projectPath.empty()) {
            std::cerr << "Missing --project <path.exproj>\n";
            return 1;
        }
        bool clearMode = false;
        for (int i = 2; i < argc; ++i) {
            if (std::string(argv[i]) == "--clear") clearMode = true;
        }
        std::filesystem::path projFile(projectPath);
        std::filesystem::path projDir = projFile.parent_path();
        std::string relLevel = levelOverride;
        if (relLevel.empty()) {
            try {
                std::ifstream pf(projFile);
                if (pf.is_open()) {
                    nlohmann::json pj;
                    pf >> pj;
                    relLevel = pj.value("StartupLevel", std::string("Content/Levels/Default.exlvl"));
                }
            } catch (...) {}
            if (relLevel.empty()) relLevel = "Content/Levels/Default.exlvl";
        }
        std::filesystem::path lvlPath = std::filesystem::path(relLevel).is_absolute()
            ? std::filesystem::path(relLevel)
            : (projDir / relLevel);
        if (!std::filesystem::exists(lvlPath)) {
            WriteJsonOutput(outPath, { {"success", false}, {"error", "Level not found: " + lvlPath.string()} });
            return 2;
        }

        nlohmann::json lvlJson;
        {
            std::ifstream lf(lvlPath);
            if (!lf.is_open()) {
                WriteJsonOutput(outPath, { {"success", false}, {"error", "Failed to open level: " + lvlPath.string()} });
                return 2;
            }
            lf >> lvlJson;
        }

        std::map<std::string, int> folderCounts;
        int organizedCount = 0;
        if (lvlJson.contains("entities") && lvlJson["entities"].is_array()) {
            for (auto& e : lvlJson["entities"]) {
                if (!e.contains("TagComponent") || !e["TagComponent"].is_object()) continue;
                auto& tc = e["TagComponent"];
                if (clearMode) {
                    tc["FolderPath"] = "";
                    organizedCount++;
                    continue;
                }
                const std::string t = tc.value("Tag", std::string());
                std::string folder;
                if (t.find("Wall") != std::string::npos) folder = "Environment/Walls";
                else if (t.find("Pillar") != std::string::npos) folder = "Environment/Pillars";
                else if (t.find("Torch") != std::string::npos) folder = "Environment/Torches";
                else if (t.find("Floor") != std::string::npos || t.find("CenterRing") != std::string::npos) folder = "Environment/Ground";
                else if (t.find("Sword") != std::string::npos || t.find("Weapon") != std::string::npos || t.find("Shield") != std::string::npos) folder = "Weapons";
                else if (t.find("Hero") != std::string::npos || t.find("PlayerStart") != std::string::npos) folder = "Characters/Hero";
                else if (t.find("Enemy") != std::string::npos) folder = "Characters/Enemies";
                else if (t.find("Camera") != std::string::npos) folder = "Cameras";
                else if (t.find("PostProcess") != std::string::npos || t.find("NavMesh") != std::string::npos) folder = "Volumes";
                else if (t.find("Controller") != std::string::npos || t.find("Game") != std::string::npos) folder = "Gameplay";
                else if (const size_t us = t.find('_'); us != std::string::npos && us > 1) folder = t.substr(0, us);
                else folder = "Misc";

                tc["FolderPath"] = folder;
                folderCounts[folder]++;
                organizedCount++;
            }
        }

        {
            std::ofstream out(lvlPath);
            if (!out.is_open()) {
                WriteJsonOutput(outPath, { {"success", false}, {"error", "Failed to write level: " + lvlPath.string()} });
                return 2;
            }
            out << lvlJson.dump(2);
        }

        nlohmann::json foldersJson = nlohmann::json::object();
        for (const auto& [k, v] : folderCounts) foldersJson[k] = v;
        WriteJsonOutput(outPath, {
            {"success", true},
            {"levelPath", lvlPath.generic_string()},
            {"cleared", clearMode},
            {"organizedCount", organizedCount},
            {"folders", foldersJson}
        });
        return 0;
    }

    if (cmd == "validate") {
        if (projectPath.empty()) {
            std::cerr << "Missing --project <path.exproj>\n";
            return 1;
        }
        auto report = AIProjectToolkit::ValidateProject(projectPath);
        WriteJsonOutput(outPath, report.ToJson());
        return report.Valid ? 0 : 2;
    }

    if (cmd == "playtest") {
        if (projectPath.empty()) {
            std::cerr << "Missing --project <path.exproj>\n";
            return 1;
        }
        HeadlessPlaytestRequest req;
        req.ProjectPath = projectPath;
        req.LevelOverride = levelOverride;
        req.Frames = frames;
        if (!inputSpec.empty()) {
            req.Inputs = AIProjectToolkit::ParseInputSpec(inputSpec);
        }
        PhysicsWorld2D::Init();
        PhysicsWorld3D::Init();
        auto report = AIProjectToolkit::RunHeadlessPlaytest(req);
        WriteJsonOutput(outPath, report.ToJson());
        return report.Success ? 0 : 2;
    }

    if (cmd == "import") {
        if (sourcePath.empty()) {
            std::cerr << "Missing --source <model.fbx|dir>\n";
            return 1;
        }
        if (!projectPath.empty()) {
            std::filesystem::path projDir = std::filesystem::path(projectPath).parent_path();
            if (std::filesystem::is_directory(projDir / "Content")) {
                VFS::Mount("content", (projDir / "Content").string());
            }
        }

        ImportProfile profile = ImportProfile::GetDefault();
        if (profileName == "vehicle") profile = ImportProfile::GetVehicleProfile();
        else if (profileName == "character") profile = ImportProfile::GetCharacterProfile();
        else if (profileName == "prop") profile = ImportProfile::GetEnvironmentPropProfile();

        std::vector<std::string> materialPaths;
        if (hierarchyMode) {
            SceneHierarchyImportOptions opts;
            opts.SourceFile = sourcePath;
            opts.OutputDirectory = importOutDir;
            opts.ExtractMaterials = true;
            opts.GenerateLODs = false;
            opts.GenerateCollision = false;
            opts.CreatePrefab = true;
            opts.PlaceInActiveScene = false;
            auto hr = SmartAssetPipeline::ImportSceneHierarchy(opts, nullptr);
            nlohmann::json hreport = {
                { "success", hr.Success },
                { "sourcePath", sourcePath },
                { "mode", "hierarchy" },
                { "prefabPath", hr.PrefabPath },
                { "nodesCreated", hr.NodesCreated },
                { "uniqueMeshesCreated", hr.UniqueMeshesCreated },
                { "materialsCreated", hr.MaterialsCreated },
                { "createdAssetPaths", hr.CreatedAssetPaths },
                { "messages", hr.Messages }
            };
            WriteJsonOutput(outPath, hreport);
            return hr.Success ? 0 : 2;
        }
        // Register source (and optional --import-out) directories as authorized VFS roots so
        // absolute CLI paths don't trigger false path-traversal errors while preserving sandbox checks.
        std::filesystem::path srcFs(sourcePath);
        std::filesystem::path srcDir = std::filesystem::is_directory(srcFs) ? srcFs : srcFs.parent_path();
        if (!srcDir.empty()) {
            VFS::SetActiveProjectRoot(srcDir.lexically_normal().generic_string());
        }
        if (!importOutDir.empty()) {
            std::filesystem::path outFs(importOutDir);
            std::error_code ec;
            std::filesystem::create_directories(outFs, ec);
            VFS::Mount("ImportOut", outFs.lexically_normal().generic_string());
        }

        if (profileName == "character") {
            auto skelRes = SmartAssetPipeline::ImportSkeletalCharacterZeroTouch(
                sourcePath, profile, nullptr, false, importOutDir
            );
            nlohmann::json report = {
                { "success", skelRes.Success },
                { "sourcePath", sourcePath },
                { "profile", profileName },
                { "outputDir", importOutDir },
                { "isSkeletalMesh", skelRes.IsSkeletalMesh },
                { "boneCount", skelRes.BoneCount },
                { "skeletonPath", skelRes.SkeletonPath },
                { "animationPaths", skelRes.AnimationPaths },
                { "materialCount", skelRes.MaterialPaths.size() },
                { "materialPaths", skelRes.MaterialPaths }
            };
            WriteJsonOutput(outPath, report);
            return skelRes.Success ? 0 : 2;
        }

        bool matOk = SmartAssetPipeline::ExtractAndCreateMaterialsForMesh(sourcePath, profile, materialPaths);
        bool meshOk = SmartAssetPipeline::ImportMeshZeroTouch(sourcePath, profile);

        nlohmann::json report = {
            { "success", matOk || meshOk },
            { "sourcePath", sourcePath },
            { "profile", profileName },
            { "materialsExtracted", matOk },
            { "zeroTouchImported", meshOk },
            { "materialCount", materialPaths.size() },
            { "materialPaths", materialPaths }
        };
        WriteJsonOutput(outPath, report);
        return (matOk || meshOk) ? 0 : 2;
    }

    if (cmd == "package") {
        if (projectPath.empty()) {
            std::cerr << "Missing --project <path.exproj>\n";
            return 1;
        }
        PackageProjectRequest req;
        req.ProjectPath = projectPath;
        req.OutputDir = outDir;
        req.BinDirOverride = binDir;
        req.BuildConfiguration = buildConfig;
        auto report = AIProjectToolkit::PackageProject(req);
        WriteJsonOutput(outPath, report.ToJson());
        return report.Success ? 0 : 2;
    }

    if (cmd == "precompile-shaders") {
        std::filesystem::path targetDir = outDir.empty()
            ? std::filesystem::path("EngineContent/Shaders/Cache/NVRHI")
            : std::filesystem::path(outDir);
        NVRHIPipelineCache::Get().Init(targetDir);

        auto runBackend = [&](NVRHIBackend b, const char* label) {
            auto r = NVRHIPipelineCache::Get().PrecompileEngineShaders(b, targetDir);
            return nlohmann::json{
                {"backend", label},
                {"totalEntries", r.TotalEntries},
                {"compiledCount", r.CompiledCount},
                {"cachedCount", r.CachedCount},
                {"failedCount", r.FailedCount},
                {"failedShaders", r.FailedShaders}
            };
        };

        std::string lowerB = backendName;
        for (char& ch : lowerB) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

        nlohmann::json results = nlohmann::json::array();
        bool ok = true;
        auto appendBackendResult = [&](NVRHIBackend backend, const char* label) {
            auto result = runBackend(backend, label);
            ok = ok && result["failedCount"].get<size_t>() == 0;
            results.push_back(std::move(result));
        };
        if (lowerB == "all") {
            appendBackendResult(NVRHIBackend::D3D11, "D3D11");
            appendBackendResult(NVRHIBackend::D3D12, "D3D12");
            appendBackendResult(NVRHIBackend::Vulkan, "Vulkan");
        } else if (lowerB == "d3d12" || lowerB == "dx12") {
            appendBackendResult(NVRHIBackend::D3D12, "D3D12");
        } else if (lowerB == "vulkan" || lowerB == "vk") {
            appendBackendResult(NVRHIBackend::Vulkan, "Vulkan");
        } else {
            appendBackendResult(NVRHIBackend::D3D11, "D3D11");
        }

        nlohmann::json rep = {
            {"success", ok},
            {"outputDir", targetDir.lexically_normal().generic_string()},
            {"backends", results}
        };
        WriteJsonOutput(outPath, rep);
        return ok ? 0 : 2;
    }

    if (cmd == "cook-textures") {
        if (importOutDir.empty() && outDir.empty()) {
            std::cerr << "Missing --out-dir <texturesDir>\n";
            return 1;
        }
        std::filesystem::path texDir = !outDir.empty() ? std::filesystem::path(outDir) : std::filesystem::path(importOutDir);
        std::error_code ec;
        if (!std::filesystem::exists(texDir, ec)) {
            std::cerr << "Directory not found: " << texDir.string() << "\n";
            return 2;
        }
        size_t cooked = 0, failed = 0;
        nlohmann::json files = nlohmann::json::array();
        for (const auto& entry : std::filesystem::directory_iterator(texDir, ec)) {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".tga" && ext != ".bmp") continue;

            std::string lowStem = entry.path().stem().string();
            for (char& ch : lowStem) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            ETextureMapType mapType = ETextureMapType::Albedo;
            if (lowStem.find("norm") != std::string::npos || lowStem.find("nrm") != std::string::npos || lowStem.find("bump") != std::string::npos) {
                mapType = ETextureMapType::Normal;
            } else if (lowStem.find("rough") != std::string::npos) {
                mapType = ETextureMapType::Roughness;
            } else if (lowStem.find("metal") != std::string::npos) {
                mapType = ETextureMapType::Metallic;
            } else if (lowStem.find("_ao") != std::string::npos || lowStem.find("ambient") != std::string::npos || lowStem.find("alpha") != std::string::npos || lowStem.find("mask") != std::string::npos) {
                mapType = ETextureMapType::AO;
            } else if (lowStem.find("orm") != std::string::npos) {
                mapType = ETextureMapType::ORM;
            }

            std::string srcTex = entry.path().generic_string();
            std::string ddsPath = SmartAssetPipeline::CompressTextureToDDSForPipeline(srcTex, mapType, true, texDir.generic_string());
            if (!ddsPath.empty()) {
                cooked++;
                files.push_back(std::filesystem::path(ddsPath).filename().string());
            } else {
                failed++;
            }
        }
        nlohmann::json rep = { {"success", failed == 0}, {"cookedCount", cooked}, {"failedCount", failed}, {"files", files} };
        WriteJsonOutput(outPath, rep);
        return failed == 0 ? 0 : 2;
    }

    if (cmd == "generate-pbr-texture") {
        sa.ProjectPath = projectPath;
        sa.MatName = projectName;
        auto rep = CLI::RunGeneratePBRTexture(sa);
        WriteJsonOutput(outPath, rep);
        return rep.value("success", false) ? 0 : 2;
    }

    if (cmd == "build-road-spline") {
        sa.ProjectPath = projectPath;
        auto rep = CLI::RunBuildRoadSpline(sa);
        WriteJsonOutput(outPath, rep);
        return rep.value("success", false) ? 0 : 2;
    }

    if (cmd == "generate-lods" || cmd == "scatter-city") {
        sa.ProjectPath = projectPath;
        sa.LevelPath = levelOverride;
        auto rep = (cmd == "generate-lods") ? CLI::RunGenerateLODs(sa) : CLI::RunScatterCity(sa);
        WriteJsonOutput(outPath, rep);
        return rep.value("success", false) ? 0 : 2;
    }

    if (cmd == "add-entity" || cmd == "set-component" || cmd == "delete-entity" || cmd == "set-parent" || cmd == "array-spawn" || cmd == "create-material") {
        sa.ProjectPath = projectPath;
        sa.LevelPath = levelOverride;
        sa.MatName = projectName;
        nlohmann::json rep;
        if (cmd == "add-entity") rep = CLI::RunAddEntity(sa);
        else if (cmd == "set-component") rep = CLI::RunSetComponent(sa);
        else if (cmd == "delete-entity") rep = CLI::RunDeleteEntity(sa);
        else if (cmd == "set-parent") rep = CLI::RunSetParent(sa);
        else if (cmd == "array-spawn") rep = CLI::RunArraySpawn(sa);
        else if (cmd == "create-material") rep = CLI::RunCreateMaterial(sa);
        WriteJsonOutput(outPath, rep);
        return rep.value("success", false) ? 0 : 2;
    }

    if (cmd == "install-skills") {
        if (projectPath.empty()) {
            std::cerr << "Missing --project <path.exproj>\n";
            return 1;
        }
        std::filesystem::path projFile(projectPath);
        if (!std::filesystem::exists(projFile)) {
            std::cerr << "Project file not found: " << projectPath << "\n";
            return 2;
        }
        std::string name = projFile.stem().string();
        std::string language = "Lua";
        try {
            std::ifstream pf(projFile);
            if (pf.is_open()) {
                nlohmann::json pj;
                pf >> pj;
                name = pj.value("Name", name);
                language = pj.value("Language", "Lua");
            }
        } catch (...) {}

        size_t count = AIProjectToolkit::InstallProjectAISkills(projFile.parent_path(), name, language, true);
        nlohmann::json rep = {
            {"Success", count > 0},
            {"ProjectPath", projectPath},
            {"InstalledSkills", count},
            {"SkillsDir", (projFile.parent_path() / ".agents" / "skills").lexically_normal().generic_string()}
        };
        WriteJsonOutput(outPath, rep);
        return count > 0 ? 0 : 2;
    }

    std::cerr << "Unknown command: " << cmd << "\n";
    PrintUsage();
    return 1;
}
