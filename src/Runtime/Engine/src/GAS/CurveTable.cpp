#include "Engivix/GAS/CurveTable.h"
#include <cmath>
#include <sstream>
#include <iomanip>

namespace Engivix {

    float RuntimeCurve::Evaluate(float time, float defaultValue) const {
        if (Keys.empty() || !std::isfinite(time)) return defaultValue;
        if (Keys.size() == 1 || time <= Keys.front().Time) return Keys.front().Value;
        if (time >= Keys.back().Time) return Keys.back().Value;

        // Binary search for interval
        auto it = std::upper_bound(Keys.begin(), Keys.end(), CurveKey(time, 0.0f));
        const size_t idx1 = static_cast<size_t>(std::distance(Keys.begin(), it));
        if (idx1 == 0) return Keys.front().Value;
        if (idx1 >= Keys.size()) return Keys.back().Value;
        const size_t idx0 = idx1 - 1;

        const auto& k0 = Keys[idx0];
        const auto& k1 = Keys[idx1];

        float dt = k1.Time - k0.Time;
        if (dt <= 1e-6f) return k0.Value;

        float t = (time - k0.Time) / dt;

        switch (InterpMode) {
            case ECurveInterpMode::Step:
                return k0.Value;

            case ECurveInterpMode::Cubic: {
                // Smooth Hermite S-curve
                float s = t * t * (3.0f - 2.0f * t);
                return k0.Value + s * (k1.Value - k0.Value);
            }

            case ECurveInterpMode::Linear:
            default:
                return k0.Value + t * (k1.Value - k0.Value);
        }
    }

    void CurveTable::SetCurve(const std::string& name, const std::vector<CurveKey>& keys, ECurveInterpMode mode) {
        m_Curves[name] = RuntimeCurve(keys, mode);
    }

    void CurveTable::AddKey(const std::string& name, float time, float value) {
        m_Curves[name].AddKey(time, value);
    }

    float CurveTable::Evaluate(const std::string& name, float time, float defaultValue) const {
        auto it = m_Curves.find(name);
        if (it != m_Curves.end()) {
            return it->second.Evaluate(time, defaultValue);
        }
        return defaultValue;
    }

    bool CurveTable::HasCurve(const std::string& name) const {
        return m_Curves.find(name) != m_Curves.end();
    }

    const RuntimeCurve* CurveTable::GetCurve(const std::string& name) const {
        auto it = m_Curves.find(name);
        return (it != m_Curves.end()) ? &it->second : nullptr;
    }

    bool CurveTable::LoadFromCSV(const std::string& csvData) {
        if (csvData.empty()) return false;

        std::istringstream stream(csvData);
        std::string line;

        while (std::getline(stream, line)) {
            // Trim carriage return
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;

            std::stringstream lineStream(line);
            std::string curveName, timeStr, valStr, modeStr;

            if (std::getline(lineStream, curveName, ',') &&
                std::getline(lineStream, timeStr, ',') &&
                std::getline(lineStream, valStr, ',')) {

                // Skip header line if detected
                if (curveName == "Name" || curveName == "Curve" || curveName == "CurveName") continue;

                try {
                    float time = std::stof(timeStr);
                    float val = std::stof(valStr);
                    if (!std::isfinite(time) || !std::isfinite(val)) continue;

                    ECurveInterpMode mode = ECurveInterpMode::Linear;
                    if (std::getline(lineStream, modeStr, ',')) {
                        if (modeStr == "Cubic") mode = ECurveInterpMode::Cubic;
                        else if (modeStr == "Step") mode = ECurveInterpMode::Step;
                    }

                    auto& curve = m_Curves[curveName];
                    curve.InterpMode = mode;
                    curve.AddKey(time, val);
                } catch (...) {
                    continue;
                }
            }
        }

        return !m_Curves.empty();
    }

    std::string CurveTable::ExportToCSV() const {
        std::ostringstream ss;
        ss << "CurveName,Time,Value,InterpMode\n";

        for (const auto& [name, curve] : m_Curves) {
            std::string modeStr = "Linear";
            if (curve.InterpMode == ECurveInterpMode::Cubic) modeStr = "Cubic";
            else if (curve.InterpMode == ECurveInterpMode::Step) modeStr = "Step";

            for (const auto& key : curve.Keys) {
                ss << name << "," << key.Time << "," << key.Value << "," << modeStr << "\n";
            }
        }

        return ss.str();
    }

}
