#pragma once

#include <vector>

#include "EngivixUI/Runtime/Core/Styles/StyleRule.h"

namespace Engivix::UI {

class StyleSheet {
public:
    void addRule(StyleRule rule) {
        rule.order = static_cast<uint32_t>(m_rules.size());
        m_rules.push_back(std::move(rule));
    }

    const std::vector<StyleRule>& rules() const { return m_rules; }

private:
    std::vector<StyleRule> m_rules;
};

} // namespace Engivix::UI

