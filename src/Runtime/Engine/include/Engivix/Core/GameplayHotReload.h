#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/DynamicLibrary.h"
#include <string>
#include <memory>
#include <filesystem>

namespace Engivix {

    class Scene;

    class ENGIVIX_API GameplayHotReload {
    public:
        static void Initialize();
        static void Shutdown();

        // Check if Gameplay.dll has changed and trigger dynamic reloading
        static void Update();

        static bool IsLoaded() { return s_GameplayLib.IsLoaded(); }

    private:
        static void DoReload();

        static std::string s_OriginalPath;
        static std::string s_LoadedPath;
        static DynamicLibrary s_GameplayLib;
        static std::filesystem::file_time_type s_LastWriteTime;
        static bool s_Initialized;
    };

}
