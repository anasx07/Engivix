#pragma once

#include "Engivix/Core.h"
#include "Engivix/GAS/CurveTable.h"
#include <string>
#include <vector>
#include <memory>
#include <algorithm>

namespace Engivix {

    struct AttributeModifier;

    // -------------------------------------------------------------------------
    // AttributeAggregator: Evaluates level-based curve tables, modifiers, and clamps
    // -------------------------------------------------------------------------
    struct ENGIVIX_API AttributeAggregator {
        std::string AttributeName;
        std::string CurveName;
        std::shared_ptr<CurveTable> BoundCurveTable;

        float ManualBaseValue = 0.0f;
        bool UseCurveTable = false;

        float MinValue = 0.0f;
        float MaxValue = 100000.0f;
        bool HasMinClamp = false;
        bool HasMaxClamp = false;
        std::string DynamicMaxAttribute; // e.g. "MaxHealth" for clamping "Health"

        AttributeAggregator() = default;
        explicit AttributeAggregator(std::string name) : AttributeName(std::move(name)) {}

        void BindCurve(std::string curveName, std::shared_ptr<CurveTable> curveTable) {
            CurveName = std::move(curveName);
            BoundCurveTable = std::move(curveTable);
            UseCurveTable = (BoundCurveTable != nullptr && !CurveName.empty());
        }

        void SetClamp(float minVal, float maxVal) {
            MinValue = minVal;
            MaxValue = maxVal;
            HasMinClamp = true;
            HasMaxClamp = true;
        }

        void SetDynamicMaxClamp(std::string maxAttributeName, float minVal = 0.0f) {
            DynamicMaxAttribute = std::move(maxAttributeName);
            MinValue = minVal;
            HasMinClamp = true;
        }

        [[nodiscard]] float EvaluateBase(uint32_t level) const {
            if (UseCurveTable && BoundCurveTable) {
                return BoundCurveTable->Evaluate(CurveName, static_cast<float>(level), ManualBaseValue);
            }
            return ManualBaseValue;
        }

        [[nodiscard]] float CalculateCurrent(
            uint32_t level,
            const std::vector<AttributeModifier>& modifiers,
            float dynamicMaxValue = -1.0f
        ) const;
    };

}
