#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "EngivixUI/Runtime/Core/Styles/StyleProperties.h"

namespace Engivix::UI {

class SWidget;

/**
 * @brief Encapsulates style state and resolution for a widget.
 */
struct ENG_UI_CORE_API WidgetStyleState {
    std::vector<std::string> styleClasses;
    StyleSet inlineStyle;

    mutable StyleSet cachedComputedStyle;
    mutable uint64_t cachedStyleRevision = 0;
    mutable bool styleDirty = true;

    void invalidate() {
        styleDirty = true;
    }

    const StyleSet& getComputedStyle(const SWidget& widget) const;

    void addClass(const std::string& cls);
    void removeClass(const std::string& cls);
    bool hasFixedClass(const std::string& cls) const;

    void setStyle(FPropertyId property, StyleValue value) {
        inlineStyle.set(property, std::move(value));
        invalidate();
    }
};

} // namespace Engivix::UI
