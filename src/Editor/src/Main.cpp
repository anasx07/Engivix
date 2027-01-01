#ifndef ENG_EXCLUDE_ENTRY_POINT
#define ENG_EXCLUDE_ENTRY_POINT
#endif
#include "EditorApp.h"
#include "Editor/SplashScreen.h"
#include "Engivix/EntryPoint.h"
#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include "Engivix/Core/AssetRegistry.h"
#include <iostream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace Engivix {
    Application* CreateApplication(CommandLineArgs args) {
        return new EditorApp(args);
    }
}

int main(int argc, char** argv)
{
#ifdef _WIN32
    // Never allow Windows to show "Not Responding" ghosting dialog on heavy initialization
    DisableProcessWindowsGhosting();
#endif
    // Parse CLI arguments to detect Headless Asset Import mode
    bool isHeadless = false;
    Engivix::HeadlessImportConfig headlessConfig;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--headless-import" || arg == "--headless" || arg == "-headless") {
            isHeadless = true;
        } else if (arg == "--import" || arg == "-i") {
            isHeadless = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                headlessConfig.SourcePath = argv[++i];
            }
        } else if (arg == "--source" || arg == "-s") {
            if (i + 1 < argc) headlessConfig.SourcePath = argv[++i];
        } else if (arg == "--dest" || arg == "-d" || arg == "--destination") {
            if (i + 1 < argc) headlessConfig.DestinationPath = argv[++i];
        } else if (arg == "--profile" || arg == "-p") {
            if (i + 1 < argc) headlessConfig.ProfilePath = argv[++i];
        } else if (arg == "--cook" || arg == "-c") {
            headlessConfig.CookAssets = true;
        } else if (arg == "--verbose" || arg == "-v") {
            headlessConfig.Verbose = true;
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Engivix Game Engine - Smart Zero-Touch Asset Importer CLI\n\n"
                      << "Usage:\n"
                      << "  EngivixEditor.exe --headless-import --source <path_or_dir> [options]\n"
                      << "  EngivixEditor.exe --import <path_or_dir> [options]\n\n"
                      << "Options:\n"
                      << "  --dx12, --d3d12         Use Direct3D 12 Next-Gen RHI (default on Windows)\n"
                      << "  --vulkan, --vk          Use Vulkan Cross-Platform RHI\n"
                      << "  --dx11, --d3d11         Use Direct3D 11 Legacy DirectX RHI\n"
                      << "  --opengl, --gl          Use OpenGL Legacy Engine Backend\n"
                      << "  --source, -s <path>     Path to 3D model, texture, or directory of assets\n"
                      << "  --dest, -d <dir>        Optional output directory inside Content folder\n"
                      << "  --profile, -p <file>    Optional path to custom ImportProfile.json\n"
                      << "  --cook, -c              Run asset cooking phase after import\n"
                      << "  --verbose, -v           Enable detailed progress logging\n"
                      << "  --help, -h              Display this help message\n\n"
                      << "Zero-Touch Features:\n"
                      << "  * Auto-PBR Material: Wires _Albedo, _Normal, _Roughness, _Metallic, _AO, _ORM\n"
                      << "  * Auto-LOD: Generates 4 LOD levels (LOD0..LOD3) using QEM decimation\n"
                      << "  * Auto-Collider: Fits Box/Capsule/ConvexHull so characters never clip\n"
                      << "  * Folder Rules: Automatically inherits hierarchical ImportProfile.json rules\n";
            return 0;
        }
    }

    // Initialize Virtual File System
    Engivix::VFS::Init();
    std::filesystem::path exePath = std::filesystem::path(argv[0]).parent_path();
    Engivix::VFS::Mount("assets", (exePath / "assets").string());
    Engivix::VFS::Mount("EngineContent", (exePath / "EngineContent").string());
    Engivix::VFS::Mount("UIIcons", (exePath / "UIIcons").string());

    if (isHeadless) {
        Engivix::AssetRegistry::Initialize();
        auto result = Engivix::SmartAssetPipeline::RunHeadlessImport(headlessConfig);
        Engivix::AssetRegistry::Shutdown();
        return result.Success ? 0 : 1;
    }

    std::filesystem::path shadersPak = exePath / "assets" / "shaders.pak";
    if (std::filesystem::exists(shadersPak)) {
        Engivix::VFS::MountPak("assets/shaders", shadersPak.string());
    }

    // Launch Splash Screen immediately on process boot (<50ms response)
    Engivix::SplashScreen::Show();
    Engivix::Application::SetBootProgressCallback([](float p, const std::string& s) {
        Engivix::SplashScreen::Update(p, s);
    });
    Engivix::SplashScreen::Update(0.04f, "Mounting Virtual File System & Core Assets...");

    auto app = std::unique_ptr<Engivix::Application>(Engivix::CreateApplication({ argc, argv }));
    app->Run();
    return 0;
}
