#include "Engivix/Core/AIProjectToolkit.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include <filesystem>
#include <fstream>
#include <iostream>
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
              << "  install-skills    --project <path.exproj> [--out <report.json>]\n";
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
    int frames = 60;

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
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return 0;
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
        auto report = AIProjectToolkit::RunHeadlessPlaytest(req);
        WriteJsonOutput(outPath, report.ToJson());
        return report.Success ? 0 : 2;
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
