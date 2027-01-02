#include "AssetInspectorApp.h"
#include <Engivix/Core/VFS.h>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

static void MountStandaloneToolVFS(const char* argv0) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path exeDir = fs::current_path(ec);
    if (argv0 && argv0[0] != '\0') {
        fs::path p = fs::weakly_canonical(fs::path(argv0), ec);
        if (!ec && p.has_parent_path()) {
            exeDir = p.parent_path();
        }
    }

    auto tryMount = [&](const std::string& mountPoint, const std::vector<fs::path>& candidates) {
        for (const auto& c : candidates) {
            if (fs::exists(c, ec) && fs::is_directory(c, ec)) {
                Engivix::VFS::Mount(mountPoint, c.string());
                return;
            }
        }
    };

    tryMount("Fonts", {
        exeDir / "Fonts",
        exeDir / "Resources" / "Fonts",
        fs::current_path(ec) / "Resources" / "Fonts",
        fs::current_path(ec) / "Fonts"
    });
    tryMount("EngineContent", {
        exeDir / "EngineContent",
        fs::current_path(ec) / "EngineContent"
    });
    tryMount("Resources", {
        exeDir / "Resources",
        fs::current_path(ec) / "Resources"
    });
}

int main(int argc, char** argv) {
    MountStandaloneToolVFS(argc > 0 ? argv[0] : nullptr);

    std::string initialPath;
    int maxFrames = 0;

    std::vector<std::string> forwardedArgs;
    forwardedArgs.reserve(static_cast<size_t>(argc) + 1);
    forwardedArgs.push_back(argc > 0 ? argv[0] : "EngivixAssetInspector");

    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--max-frames" && i + 1 < argc) {
            maxFrames = std::atoi(argv[++i]);
        } else if (arg == "--dx12" || arg == "--d3d12" || arg == "-dx12" ||
                   arg == "--vulkan" || arg == "--vk" || arg == "-vulkan" ||
                   arg == "--dx11" || arg == "--d3d11" || arg == "-dx11" ||
                   arg == "--opengl" || arg == "--gl" || arg == "-opengl" ||
                   arg == "--rhi-validation" || arg == "--novsync" || arg == "--vsync") {
            forwardedArgs.emplace_back(arg);
        } else if (!arg.empty() && arg[0] != '-' && initialPath.empty()) {
            initialPath = std::string(arg);
        }
    }

    std::vector<char*> argPtrs;
    argPtrs.reserve(forwardedArgs.size());
    for (auto& s : forwardedArgs) {
        argPtrs.push_back(s.data());
    }

    Engivix::CommandLineArgs cmdArgs;
    cmdArgs.Count = static_cast<int>(argPtrs.size());
    cmdArgs.Args = argPtrs.data();

    auto app = std::make_unique<Engivix::Tools::AssetInspectorApp>(initialPath, maxFrames, cmdArgs);
    app->Run();
    return 0;
}
