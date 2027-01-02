#include "EngivixUI/Runtime/Core/Interfaces/IUIInputProvider.h"

namespace Engivix::UI {

    namespace {
        class NullUIInputProvider final : public IUIInputProvider {
        public:
            bool IsApplicationFocused() const override { return true; }
            bool HasKeyboardMouseActivity() const override { return false; }
            bool IsGamepadConnected(int) const override { return false; }
            bool IsGamepadButtonPressed(int, int) const override { return false; }
            float GetGamepadAxis(int, int) const override { return 0.0f; }
            std::string GetGamepadName(int) const override { return {}; }
            std::vector<KeyCode> GetActionKeys(const std::string&) const override { return {}; }
            std::vector<int> GetActionGamepadButtons(const std::string&) const override { return {}; }
        };

        IUIInputProvider* g_ActiveUIInputProvider = nullptr;

        IUIInputProvider& GetDefaultUIInputProvider() {
            static NullUIInputProvider s_Default;
            return s_Default;
        }
    }

    void SetUIInputProvider(IUIInputProvider* provider) {
        g_ActiveUIInputProvider = provider;
    }

    IUIInputProvider& GetUIInputProvider() {
        return g_ActiveUIInputProvider ? *g_ActiveUIInputProvider : GetDefaultUIInputProvider();
    }

}
