#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/UUID.h"
#include "Engivix/Core/Asset.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include <memory>
#include <fstream>
#include <iomanip>

namespace Engivix {

    enum class ArchiveMode { Read, Write };

    class ENG_VFS_API IArchive {
    public:
        virtual ~IArchive() = default;

        virtual ArchiveMode GetMode() const = 0;
        virtual bool IsReading() const { return GetMode() == ArchiveMode::Read; }
        virtual bool IsWriting() const { return GetMode() == ArchiveMode::Write; }

        virtual bool HasKey(const char* key) const = 0;
        virtual void SetVersion(uint32_t version) = 0;
        virtual uint32_t GetVersion() const = 0;

        // Native primitive serializers
        virtual void Serialize(const char* key, bool& val) = 0;
        virtual void Serialize(const char* key, int32_t& val) = 0;
        virtual void Serialize(const char* key, uint32_t& val) = 0;
        virtual void Serialize(const char* key, int64_t& val) = 0;
        virtual void Serialize(const char* key, uint64_t& val) = 0;
        virtual void Serialize(const char* key, float& val) = 0;
        virtual void Serialize(const char* key, double& val) = 0;
        virtual void Serialize(const char* key, std::string& val) = 0;

        // Native math type serializers
        virtual void Serialize(const char* key, glm::vec2& val) = 0;
        virtual void Serialize(const char* key, glm::vec3& val) = 0;
        virtual void Serialize(const char* key, glm::vec4& val) = 0;
        virtual void Serialize(const char* key, glm::quat& val) = 0;
        virtual void Serialize(const char* key, glm::mat4& val) = 0;

        // Core engine type serializers
        virtual void Serialize(const char* key, UUID& val) = 0;
    };

    class ENG_VFS_API Archive : public IArchive {
    public:
        static std::unique_ptr<Archive> OpenRead(const std::string& path);
        static std::unique_ptr<Archive> OpenWrite(const std::string& path = "");

        static std::unique_ptr<Archive> CreateRead(const nlohmann::json& node);
        static std::unique_ptr<Archive> CreateWrite();

        bool Load();
        bool Save();
        bool IsValid() const { return !m_Path.empty() || !m_Node.is_null(); }

        virtual ArchiveMode GetMode() const override { return m_IsWriting ? ArchiveMode::Write : ArchiveMode::Read; }

        virtual void SetVersion(uint32_t version) override;
        virtual uint32_t GetVersion() const override { return m_Version; }

        nlohmann::json& Raw() { return m_Node; }
        const nlohmann::json& Raw() const { return m_Node; }

        virtual bool HasKey(const char* key) const override { return m_Node.contains(key); }
        std::string GetPath() const { return m_Path; }

        // --- IArchive Virtual Overrides ---
        virtual void Serialize(const char* key, bool& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, int32_t& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, uint32_t& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, int64_t& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, uint64_t& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, float& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, double& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, std::string& val) override { ReadOrWrite(key, val); }

        virtual void Serialize(const char* key, glm::vec2& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, glm::vec3& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, glm::vec4& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, glm::quat& val) override { ReadOrWrite(key, val); }
        virtual void Serialize(const char* key, glm::mat4& val) override { ReadOrWrite(key, val); }

        virtual void Serialize(const char* key, UUID& val) override { ReadOrWrite(key, val); }

        // --- Template Read, Write, and ReadOrWrite Methods ---
        template<typename T>
        void Read(const char* key, T& value) {
            if (m_Node.contains(key)) ReadValue(m_Node[key], value);
        }

        template<typename T>
        void Write(const char* key, const T& value) {
            WriteValue(m_Node[key], value);
        }

        template<typename T>
        void ReadOrWrite(const char* key, T& value) {
            if (m_IsWriting) {
                Write(key, value);
            } else {
                Read(key, value);
            }
        }

        template<typename T>
        void ReadArray(const char* key, std::vector<T>& out) {
            out.clear();
            if (m_Node.contains(key) && m_Node[key].is_array()) {
                for (auto& item : m_Node[key]) {
                    T val{};
                    ReadValue(item, val);
                    out.push_back(val);
                }
            }
        }

        template<typename T>
        void WriteArray(const char* key, const std::vector<T>& values) {
            m_Node[key] = nlohmann::json::array();
            for (auto& v : values) {
                nlohmann::json item;
                WriteValue(item, v);
                m_Node[key].push_back(item);
            }
        }

        // Static Type Translators (for direct JSON node conversions)
        template<typename T>
        static void ReadNode(const nlohmann::json& node, T& val) {
            ReadValue(node, val);
        }

        template<typename T>
        static void WriteNode(nlohmann::json& node, const T& val) {
            WriteValue(node, val);
        }

    private:
        Archive() = default;

        template<typename T>
        static void ReadValue(const nlohmann::json& node, T& val) {
            if constexpr (std::is_enum_v<T>) {
                if (node.is_number_integer() || node.is_number_unsigned()) {
                    val = static_cast<T>(node.get<int>());
                }
            } else {
                node.get_to(val);
            }
        }

        template<typename T>
        static void WriteValue(nlohmann::json& node, const T& val) {
            if constexpr (std::is_enum_v<T>) {
                node = static_cast<int>(val);
            } else {
                node = val;
            }
        }

        static void ReadValue(const nlohmann::json& node, glm::vec2& val);
        static void WriteValue(nlohmann::json& node, const glm::vec2& val);

        static void ReadValue(const nlohmann::json& node, glm::vec3& val);
        static void WriteValue(nlohmann::json& node, const glm::vec3& val);

        static void ReadValue(const nlohmann::json& node, glm::vec4& val);
        static void WriteValue(nlohmann::json& node, const glm::vec4& val);

        static void ReadValue(const nlohmann::json& node, glm::quat& val);
        static void WriteValue(nlohmann::json& node, const glm::quat& val);

        static void ReadValue(const nlohmann::json& node, glm::mat4& val);
        static void WriteValue(nlohmann::json& node, const glm::mat4& val);

        static void ReadValue(const nlohmann::json& node, UUID& val);
        static void WriteValue(nlohmann::json& node, const UUID& val);

        nlohmann::json m_Node;
        std::string m_Path;
        bool m_IsWriting = true;
        uint32_t m_Version = 1;
    };

}
