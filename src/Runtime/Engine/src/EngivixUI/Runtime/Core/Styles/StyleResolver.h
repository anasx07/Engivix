#pragma once

#include <algorithm>
#include <vector>

#include "EngivixUI/Runtime/Core/Styles/StyleSheet.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix::UI {

class SWidget;

struct ResolvedRule {
    const StyleRule* rule = nullptr;
    int specificity = 0;
    uint32_t order = 0;
};

class StyleResolver {
public:
    void addStyleSheet(const StyleSheet* sheet) {
        if (!sheet) return;
        m_sheets.push_back(sheet);
    }

    void clearStyleSheets() {
        m_sheets.clear();
    }

    // Resolve computed style for a widget.
    // Note: This does NOT yet implement inheritance/cascade across parent computed styles.
    StyleSet resolve(const SWidget& widget) const;

private:
    std::vector<const StyleSheet*> m_sheets;
};

inline StyleSet StyleResolver::resolve(const SWidget& widget) const {
    std::vector<ResolvedRule> matches;
    matches.reserve(64);

    for (const auto* sheet : m_sheets) {
        if (!sheet) continue;
        for (const auto& rule : sheet->rules()) {
            if (rule.selector.matches(widget)) {
                matches.push_back(ResolvedRule{&rule, rule.selector.specificity(), rule.order});
            }
        }
    }

    std::sort(matches.begin(), matches.end(), [](const ResolvedRule& a, const ResolvedRule& b) {
        if (a.specificity != b.specificity) return a.specificity < b.specificity;
        return a.order < b.order;
    });

    StyleSet out;
    for (const auto& m : matches) {
        if (!m.rule) continue;
        for (const auto& [prop, val] : m.rule->declarations.values()) {
            out.set(prop, val);
        }
    }

    for (const auto& [prop, val] : widget.inlineStyle().values()) {
        out.set(prop, val);
    }

    return out;
}

} // namespace Engivix::UI

