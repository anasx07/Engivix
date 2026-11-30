#pragma once
#include "Engivix/Application.h"
#include "Engivix/Core/VFS.h"
#include <filesystem>

#ifdef ENG_PLATFORM_WINDOWS

extern Engivix::Application* Engivix::CreateApplication(CommandLineArgs args);

#ifndef ENG_EXCLUDE_ENTRY_POINT
int main(int argc, char** argv)
{
    Engivix::VFS::Init();
    
    std::filesystem::path exePath = std::filesystem::path(argv[0]).parent_path();
    
    // Always mount the loose assets folder as fallback/base
    Engivix::VFS::Mount("assets", (exePath / "assets").string());
    
    // Mount EngineContent as well
    Engivix::VFS::Mount("EngineContent", (exePath / "EngineContent").string());
    std::filesystem::path engineContentPak = exePath / "EngineContent.pak";
    if (std::filesystem::exists(engineContentPak))
    {
        Engivix::VFS::MountPak("EngineContent", engineContentPak.string());
    }
    
    // Mount UIIcons as well
    Engivix::VFS::Mount("UIIcons", (exePath / "UIIcons").string());
    
    // Mount the packed shaders archive if it exists (takes precedence)
    std::filesystem::path shadersPak = exePath / "assets" / "shaders.pak";
    if (std::filesystem::exists(shadersPak)) {
        Engivix::VFS::MountPak("assets/shaders", shadersPak.string());
    }

    auto app = std::unique_ptr<Engivix::Application>(Engivix::CreateApplication({ argc, argv }));
    app->Run();
    return 0;
}
#endif

#endif
