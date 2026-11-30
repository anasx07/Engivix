#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <cstdint>

#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix::UI {

enum class EStylePseudoClass : uint8_t {
    None     = 0,
    Hover    = 1 << 0,
    Pressed  = 1 << 1,
    Focus    = 1 << 2,
    Disabled = 1 << 3,
    Visible  = 1 << 4
};

inline constexpr EStylePseudoClass operator|(EStylePseudoClass a, EStylePseudoClass b) {
    return static_cast<EStylePseudoClass>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
}

inline constexpr bool hasPseudo(EStylePseudoClass mask, EStylePseudoClass bit) {
    return (static_cast<uint8_t>(mask) & static_cast<uint8_t>(bit)) != 0;
}

struct StyleSelector {
    // For now we support: #id, .classes, :pseudo
    // (Type selector can be added later once we introduce a stable style type name.)
    std::string id;
    std::vector<std::string> classes;
    EStylePseudoClass pseudo = EStylePseudoClass::None;

    // Descendant chain: selectors[0] is the ancestor, selectors.back() is the target.
    // If empty, this selector applies to the target widget only.
    std::vector<StyleSelector> descendants;

    int specificity() const;
    bool matches(const SWidget& widget) const;
};

inline int StyleSelector::specificity() const {
    auto selfSpec = [this]() {
        int s = 0;
        if (!id.empty()) s += 100;
        s += static_cast<int>(classes.size()) * 10;
        if (pseudo != EStylePseudoClass::None) {
            // Each pseudo counts like a class. We count bits.
            uint8_t bits = static_cast<uint8_t>(pseudo);
            while (bits) {
                s += 10;
                bits &= static_cast<uint8_t>(bits - 1);
            }
        }
        return s;
    };

    int total = selfSpec();
    for (const auto& d : descendants) {
        total += d.specificity();
    }
    return total;
}

inline bool StyleSelector::matches(const SWidget& widget) const {
    // If descendants are present, they represent a descendant selector chain.
    // descendants.back() is the target selector, and previous entries are ancestors.
    if (!descendants.empty()) {
        const StyleSelector& targetSel = descendants.back();
        if (!targetSel.matches(widget)) return false;

        // Walk up ancestors and match remaining selectors in reverse order.
        int idx = static_cast<int>(descendants.size()) - 2;
        auto current = widget.getParent();
        while (idx >= 0) {
            bool found = false;
            while (current) {
                if (descendants[idx].matches(*current)) {
                    found = true;
                    current = current->getParent();
                    break;
                }
                current = current->getParent();
            }
            if (!found) return false;
            --idx;
        }

        return true;
    }

    // Simple selector match.
    if (!id.empty() && widget.getWidgetId() != id) return false;
    for (const auto& c : classes) {
        if (!widget.hasStyleClass(c)) return false;
    }

    if (pseudo != EStylePseudoClass::None) {
        if (hasPseudo(pseudo, EStylePseudoClass::Hover) && !widget.isHovered()) return false;
        if (hasPseudo(pseudo, EStylePseudoClass::Pressed) && !widget.isPressed()) return false;
        if (hasPseudo(pseudo, EStylePseudoClass::Focus) && !widget.isFocused()) return false;
        if (hasPseudo(pseudo, EStylePseudoClass::Disabled) && widget.isEnabled()) return false;
        if (hasPseudo(pseudo, EStylePseudoClass::Visible) && !widget.isVisible()) return false;
    }

    return true;
}

} // namespace Engivix::UI




