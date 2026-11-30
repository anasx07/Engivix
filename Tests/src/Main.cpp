#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <gtest/gtest.h>
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/BlueprintFiber.h"
#include <cstdlib>
#include <filesystem>

namespace Engivix {
    class EngineTestEnvironment : public ::testing::Environment {
    public:
        void SetUp() override {
            Log::Init();
#ifdef _WIN32
            _putenv_s("ENGIVIX_RUNNING_TESTS", "1");
#else
            setenv("ENGIVIX_RUNNING_TESTS", "1", 1);
#endif
            VFS::Init();

            std::filesystem::path cwd = std::filesystem::current_path();
            std::vector<std::filesystem::path> searchRoots = {
                cwd,
                cwd / "build" / "bin" / "Release",
                cwd / "build" / "bin" / "Debug",
                cwd.parent_path(),
                cwd.parent_path() / "build" / "bin" / "Release",
                cwd.parent_path() / "build" / "bin" / "Debug"
            };
#ifdef _WIN32
            wchar_t exeBuf[MAX_PATH];
            if (GetModuleFileNameW(NULL, exeBuf, MAX_PATH)) {
                std::filesystem::path exeDir = std::filesystem::path(exeBuf).parent_path();
                searchRoots.push_back(exeDir);
                searchRoots.push_back(exeDir.parent_path());
                searchRoots.push_back(exeDir.parent_path().parent_path());
                searchRoots.push_back(exeDir.parent_path().parent_path().parent_path());
            }
#endif
            for (const auto& root : searchRoots) {
                if (std::filesystem::exists(root / "EngineContent")) {
                    VFS::Mount("EngineContent", (root / "EngineContent").lexically_normal().string());
                    break;
                }
            }
            for (const auto& root : searchRoots) {
                if (std::filesystem::exists(root / "assets")) {
                    VFS::Mount("assets", (root / "assets").lexically_normal().string());
                    break;
                }
            }
        }
    };
    auto* const engine_env = ::testing::AddGlobalTestEnvironment(new EngineTestEnvironment);
}