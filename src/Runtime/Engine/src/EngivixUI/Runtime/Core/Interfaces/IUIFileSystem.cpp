#include "EngivixUI/Runtime/Core/Interfaces/IUIFileSystem.h"
#include <filesystem>
#include <fstream>
#include <thread>

namespace Engivix::UI {

    namespace {
        class StdUIFileSystem final : public IUIFileSystem {
        public:
            std::vector<uint8_t> ReadFile(const std::string& path) const override {
                if (path.empty()) return {};
                std::error_code ec;
                if (!std::filesystem::exists(path, ec)) return {};
                std::ifstream in(path, std::ios::binary | std::ios::ate);
                if (!in.is_open()) return {};
                const std::streamsize size = in.tellg();
                if (size <= 0) return {};
                std::vector<uint8_t> buffer(static_cast<size_t>(size));
                in.seekg(0, std::ios::beg);
                if (!in.read(reinterpret_cast<char*>(buffer.data()), size)) return {};
                return buffer;
            }

            std::string Resolve(const std::string& path) const override {
                if (path.empty()) return {};
                std::error_code ec;
                if (std::filesystem::exists(path, ec)) {
                    return std::filesystem::path(path).lexically_normal().generic_string();
                }
                return {};
            }
        };

        IUIFileSystem* g_ActiveUIFileSystem = nullptr;

        IUIFileSystem& GetDefaultUIFileSystem() {
            static StdUIFileSystem s_Default;
            return s_Default;
        }
    }

    void SetUIFileSystem(IUIFileSystem* fs) {
        g_ActiveUIFileSystem = fs;
    }

    IUIFileSystem& GetUIFileSystem() {
        return g_ActiveUIFileSystem ? *g_ActiveUIFileSystem : GetDefaultUIFileSystem();
    }

    namespace {
        UIAsyncDispatchFn g_ActiveUIAsyncDispatcher;
    }

    void SetUIAsyncDispatcher(UIAsyncDispatchFn fn) {
        g_ActiveUIAsyncDispatcher = std::move(fn);
    }

    void DispatchUIAsyncTask(std::function<void()> task) {
        if (!task) return;
        if (g_ActiveUIAsyncDispatcher) {
            g_ActiveUIAsyncDispatcher(std::move(task));
        } else {
            std::thread(std::move(task)).detach();
        }
    }

}
