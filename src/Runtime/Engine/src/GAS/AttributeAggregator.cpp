#include "Engivix/GAS/AttributeAggregator.h"
#include "Engivix/GAS/GAS.h"
#include <cmath>

namespace Engivix {

    float AttributeAggregator::CalculateCurrent(
        uint32_t level,
        const std::vector<AttributeModifier>& modifiers,
        float dynamicMaxValue
    ) const {
        const float rawBase = EvaluateBase(level);
        const float base = std::isfinite(rawBase) ? rawBase : 0.0f;
        float flatSum = 0.0f;
        float percentMult = 1.0f;

        for (const auto& mod : modifiers) {
            if (!std::isfinite(mod.Value)) continue;
            if (mod.Type == AttributeModifier::ModifierType::FlatAdd) {
                flatSum += mod.Value;
            } else if (mod.Type == AttributeModifier::ModifierType::PercentMultiply) {
                percentMult += mod.Value;
            }
        }

        float current = (base + flatSum) * percentMult;

        // Apply dynamic clamp (e.g. Health <= MaxHealth)
        if (dynamicMaxValue >= 0.0f) {
            current = std::min(current, dynamicMaxValue);
        } else if (HasMaxClamp) {
            current = std::min(current, MaxValue);
        }

        if (HasMinClamp) {
            current = std::max(current, MinValue);
        }

        return current;
    }

}
