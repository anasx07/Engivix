#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Asset.h"
#include <nlohmann/json.hpp>
#include <string>

namespace Engivix {

    class ENGIVIX_API ScriptableAsset : public Asset {
    public:
        ScriptableAsset() = default;
        virtual ~ScriptableAsset() = default;

        template<typename T>
        T Get(const std::string& key, const T& defaultValue = T()) const {
            auto it = m_Data.find(key);
            if (it != m_Data.end()) {
                return it->get<T>();
            }
            return defaultValue;
        }

        template<typename T>
        void Set(const std::string& key, const T& value) {
            m_Data[key] = value;
        }

        bool Has(const std::string& key) const {
            return m_Data.find(key) != m_Data.end();
        }

        const nlohmann::json& GetData() const { return m_Data; }
        nlohmann::json& GetData() { return m_Data; }

        void SetData(const nlohmann::json& data) { m_Data = data; }
        void SetData(nlohmann::json&& data) { m_Data = std::move(data); }

        virtual size_t GetMemoryUsage() const override {
            return sizeof(ScriptableAsset) + m_Data.dump().size();
        }

    private:
        nlohmann::json m_Data;
    };

}
