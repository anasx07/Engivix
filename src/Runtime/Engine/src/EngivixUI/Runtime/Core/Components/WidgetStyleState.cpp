#include "WidgetStyleState.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Styles/StyleEngine.h"
#include <algorithm>

namespace Engivix::UI {

const StyleSet& WidgetStyleState::getComputedStyle(const SWidget& widget) const {
    const uint64_t rev = StyleEngine::get().revision();
    if (styleDirty || cachedStyleRevision != rev) {
        cachedComputedStyle = StyleEngine::get().resolve(widget);
        cachedStyleRevision = rev;
        styleDirty = false;
    }
    return cachedComputedStyle;
}

void WidgetStyleState::addClass(const std::string& cls) {
    if (cls.empty()) return;
    if (!hasFixedClass(cls)) {
        styleClasses.push_back(cls);
        invalidate();
    }
}

void WidgetStyleState::removeClass(const std::string& cls) {
    if (cls.empty()) return;
    auto it = std::remove(styleClasses.begin(), styleClasses.end(), cls);
    if (it != styleClasses.end()) {
        styleClasses.erase(it, styleClasses.end());
        invalidate();
    }
}

bool WidgetStyleState::hasFixedClass(const std::string& cls) const {
    return std::find(styleClasses.begin(), styleClasses.end(), cls) != styleClasses.end();
}

} // namespace Engivix::UI
