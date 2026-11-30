#pragma once

#include <cstdint>

#include "EngivixUI/Runtime/Core/Styles/StyleSelector.h"
#include "EngivixUI/Runtime/Core/Styles/StyleProperties.h"

namespace Engivix::UI {

struct StyleRule {
    StyleSelector selector;
    StyleSet declarations;

    // Order within a stylesheet for stable tie-breaking (later overrides earlier).
    uint32_t order = 0;
};

} // namespace Engivix::UI


