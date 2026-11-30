#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <utility>
#include <algorithm>
#include <cmath>

namespace Engivix {

    // -------------------------------------------------------------------------
    // ECurveInterpMode: Interpolation method between keyframe points
    // -------------------------------------------------------------------------
    enum class ECurveInterpMode : uint8_t {
        Linear = 0,   // Piecewise linear interpolation
        Cubic = 1,    // Catmull-Rom / Hermite smooth cubic spline
        Step = 2      // Constant value until next keyframe
    };

    // -------------------------------------------------------------------------
    // CurveKey: Single keyframe point (e.g. Level -> Attribute Value)
    // -------------------------------------------------------------------------
    struct CurveKey {
        float Time = 1.0f;    // e.g. Character Level (1.0 .. 100.0)
        float Value = 100.0f; // e.g. Max HP (100.0 .. 5000.0)

        CurveKey() = default;
        CurveKey(float time, float value) : Time(time), Value(value) {}

        bool operator<(const CurveKey& other) const noexcept {
            return Time < other.Time;
        }
    };

    // -------------------------------------------------------------------------
    // RuntimeCurve: High-speed curve evaluator
    // -------------------------------------------------------------------------
    struct ENGIVIX_API RuntimeCurve {
        std::vector<CurveKey> Keys;
        ECurveInterpMode InterpMode = ECurveInterpMode::Linear;

        RuntimeCurve() = default;
        RuntimeCurve(std::vector<CurveKey> keys, ECurveInterpMode mode = ECurveInterpMode::Linear)
            : Keys(std::move(keys)), InterpMode(mode) {
            SortKeys();
        }

        void AddKey(float time, float value) {
            Keys.emplace_back(time, value);
            SortKeys();
        }

        void SortKeys() {
            std::sort(Keys.begin(), Keys.end());
        }

        [[nodiscard]] float Evaluate(float time, float defaultValue = 0.0f) const;
    };

    // -------------------------------------------------------------------------
    // CurveTable: Data-driven progression table (HP, Mana, Stamina, AttackPower)
    // -------------------------------------------------------------------------
    class ENGIVIX_API CurveTable {
    public:
        CurveTable() = default;
        ~CurveTable() = default;

        /// Adds or replaces a named curve with a list of keys and interpolation mode
        void SetCurve(const std::string& name, const std::vector<CurveKey>& keys, ECurveInterpMode mode = ECurveInterpMode::Linear);

        /// Adds a single key to an existing or new curve
        void AddKey(const std::string& name, float time, float value);

        /// Evaluates a named curve at a given time/level
        [[nodiscard]] float Evaluate(const std::string& name, float time, float defaultValue = 0.0f) const;

        /// Checks if a curve exists in this table
        [[nodiscard]] bool HasCurve(const std::string& name) const;

        /// Retrieves a pointer to the curve if it exists
        [[nodiscard]] const RuntimeCurve* GetCurve(const std::string& name) const;

        /// Parses a CurveTable from CSV string (format: CurveName,Level1,Level2,... or Name,Time,Value)
        bool LoadFromCSV(const std::string& csvData);

        /// Exports all curves to standard CSV format
        [[nodiscard]] std::string ExportToCSV() const;

        /// Clears all curves
        void Clear() { m_Curves.clear(); }

        [[nodiscard]] size_t GetCurveCount() const noexcept { return m_Curves.size(); }

    private:
        std::unordered_map<std::string, RuntimeCurve> m_Curves;
    };

}
