
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Styles/AllStyles.h"
#include "EngivixUI/Runtime/Theming/Theme.h"

namespace Engivix::UI {

// Hidden static instance pointer
static UIApplication* g_ApplicationInstance = nullptr;

UIApplication& UIApplication::get() {
    return *g_ApplicationInstance;
}

bool UIApplication::isSet() {
    return g_ApplicationInstance != nullptr;
}

void UIApplication::setInstance(UIApplication* instance) {
    g_ApplicationInstance = instance;
}

FStyleTheme& UIApplication::currentTheme() {
    return Theme::get();
}

} // namespace Engivix::UI





