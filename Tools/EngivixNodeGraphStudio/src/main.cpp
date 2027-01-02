#include "NodeGraphStudioApp.h"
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
        if (!ec && p.has_parent_path()) exeDir = p.parent_path();
    }
    auto tryMount = [&](const std::string& mountPoint, const std::vector<fs::path>& candidates) {
        for (const auto& c : candidates) {
            if (fs::exists(c, ec) && fs::is_directory(c, ec)) {
                Engivix::VFS::Mount(mountPoint, c.string());
                return;
            }
        }
    };
    tryMount("Fonts", { exeDir / "Fonts", exeDir / "Resources" / "Fonts", fs::current_path(ec) / "Resources" / "Fonts" });
    tryMount("EngineContent", { exeDir / "EngineContent", fs::current_path(ec) / "EngineContent" });
    tryMount("Resources", { exeDir / "Resources", fs::current_path(ec) / "Resources" });
}

int main(int argc, char** argv) {
    MountStandaloneToolVFS(argc > 0 ? argv[0] : nullptr);

    int maxFrames = 0;
    std::vector<std::string> forwarded;
    forwarded.push_back(argc > 0 ? argv[0] : "EngivixNodeGraphStudio");
    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--max-frames" && i + 1 < argc) {
            maxFrames = std::atoi(argv[++i]);
        } else {
            forwarded.emplace_back(arg);
        }
    }

    std::vector<char*> ptrs;
    ptrs.reserve(forwarded.size());
    for (auto& s : forwarded) ptrs.push_back(s.data());

    Engivix::CommandLineArgs cmdArgs;
    cmdArgs.Count = static_cast<int>(ptrs.size());
    cmdArgs.Args = ptrs.data();

    auto app = std::make_unique<Engivix::Tools::NodeGraphStudioApp>(maxFrames, cmdArgs);
    app->Run();
    return 0;
}
