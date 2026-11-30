#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Plugin.h"
#include "Engivix/Scripting/Abstraction/IScriptBackend.h"
#include <memory>
#include <functional>

namespace Engivix {

    // Adapter: wraps any IScriptBackend into an IScriptPlugin
    class ENGIVIX_API ScriptPluginAdapter : public IScriptPlugin {
    public:
        ScriptPluginAdapter(const char* name, std::unique_ptr<IScriptBackend> backend)
            : m_Name(name), m_Backend(std::move(backend)), m_BackendProvider(nullptr) {}

        ScriptPluginAdapter(const char* name, std::function<IScriptBackend*()> provider)
            : m_Name(name), m_Backend(nullptr), m_BackendProvider(std::move(provider)) {}

        ScriptPluginAdapter(const char* name, IScriptBackend* backend)
            : m_Name(name), m_Backend(nullptr), m_BackendProvider([backend]() { return backend; }) {}

        const char* GetName() const override { return m_Name; }
        bool Initialize() override { return GetBackend() != nullptr; }
        void Shutdown() override {
            if (m_Backend) m_Backend.reset();
        }
        IScriptBackend* GetBackend() override {
            if (m_Backend) return m_Backend.get();
            if (m_BackendProvider) return m_BackendProvider();
            return nullptr;
        }

    private:
        const char* m_Name;
        std::unique_ptr<IScriptBackend> m_Backend;
        std::function<IScriptBackend*()> m_BackendProvider;
    };

}
