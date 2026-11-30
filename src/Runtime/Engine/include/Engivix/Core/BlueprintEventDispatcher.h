#pragma once
#include <vector>
#include <string>
#include <memory>
#include <algorithm>
#include "Engivix/Core/BlueprintCallStack.h"

namespace Engivix {

    class BlueprintEventDispatcher {
    public:
        BlueprintEventDispatcher() = default;
        BlueprintEventDispatcher(const std::string& name) : m_Name(name) {}

        const std::string& GetName() const { return m_Name; }

        void Bind(const BPDelegate& delegate) {
            auto it = std::find(m_Bindings.begin(), m_Bindings.end(), delegate);
            if (it == m_Bindings.end()) {
                m_Bindings.push_back(delegate);
            }
        }

        void Unbind(const BPDelegate& delegate) {
            auto it = std::find(m_Bindings.begin(), m_Bindings.end(), delegate);
            if (it != m_Bindings.end()) {
                m_Bindings.erase(it);
            }
        }

        const std::vector<BPDelegate>& GetBindings() const { return m_Bindings; }

    private:
        std::string m_Name;
        std::vector<BPDelegate> m_Bindings;
    };

}
