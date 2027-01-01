#include "Engivix/Core/Archive.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include <glm/gtc/type_ptr.hpp>
#include <charconv>
#include <filesystem>

namespace Engivix {

    std::unique_ptr<Archive> Archive::OpenRead(const std::string& path) {
        auto ar = std::unique_ptr<Archive>(new Archive());
        ar->m_Path = path;
        ar->m_IsWriting = false;
        if (!ar->Load()) return nullptr;
        ar->Read("Version", ar->m_Version);
        return ar;
    }

    std::unique_ptr<Archive> Archive::OpenWrite(const std::string& path) {
        auto ar = std::unique_ptr<Archive>(new Archive());
        ar->m_Path = path;
        ar->m_IsWriting = true;
        ar->m_Version = 1;
        ar->m_Node["Version"] = ar->m_Version;
        return ar;
    }

    std::unique_ptr<Archive> Archive::CreateRead(const nlohmann::json& node) {
        auto ar = std::unique_ptr<Archive>(new Archive());
        ar->m_Node = node;
        ar->m_IsWriting = false;
        ar->Read("Version", ar->m_Version);
        return ar;
    }

    std::unique_ptr<Archive> Archive::CreateWrite() {
        auto ar = std::unique_ptr<Archive>(new Archive());
        ar->m_IsWriting = true;
        ar->m_Version = 1;
        ar->m_Node["Version"] = ar->m_Version;
        return ar;
    }

    bool Archive::Load() {
        if (m_Path.empty()) return false;
        std::ifstream in(m_Path);
        if (in.is_open()) {
            try {
                in >> m_Node;
                return true;
            } catch (const nlohmann::json::parse_error& e) {
                ENG_CORE_ERROR("Archive: Failed to parse {}: {}", m_Path, e.what());
                return false;
            }
        }

        if (VFS::Exists(m_Path)) {
            std::vector<uint8_t> bytes = VFS::ReadFile(m_Path);
            if (!bytes.empty()) {
                try {
                    m_Node = nlohmann::json::parse(bytes.begin(), bytes.end());
                    return true;
                } catch (const nlohmann::json::parse_error& e) {
                    ENG_CORE_ERROR("Archive: Failed to parse VFS {}: {}", m_Path, e.what());
                    return false;
                }
            }
        }
        return false;
    }

    bool Archive::Save() {
        if (m_Path.empty()) return false;
        std::filesystem::path p(m_Path);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        m_Node["Version"] = m_Version;
        std::ofstream out(m_Path);
        if (!out.is_open()) return false;
        out << std::setw(4) << m_Node << std::endl;
        return true;
    }

    void Archive::SetVersion(uint32_t version) {
        m_Version = version;
        if (m_IsWriting) m_Node["Version"] = version;
    }

    // --- Native Math & Core Type Implementations ---

    static float ReadFloatOr(const nlohmann::json& elem, float fallback) {
        return elem.is_number() ? elem.get<float>() : fallback;
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::vec2& val) {
        if (node.is_array() && node.size() >= 2) {
            val.x = ReadFloatOr(node[0], val.x);
            val.y = ReadFloatOr(node[1], val.y);
        } else if (node.is_object()) {
            if (auto it = node.find("x"); it != node.end()) val.x = ReadFloatOr(*it, val.x);
            if (auto it = node.find("y"); it != node.end()) val.y = ReadFloatOr(*it, val.y);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::vec2& val) {
        node = { val.x, val.y };
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::vec3& val) {
        if (node.is_array() && node.size() >= 3) {
            val.x = ReadFloatOr(node[0], val.x);
            val.y = ReadFloatOr(node[1], val.y);
            val.z = ReadFloatOr(node[2], val.z);
        } else if (node.is_object()) {
            if (auto it = node.find("x"); it != node.end()) val.x = ReadFloatOr(*it, val.x);
            if (auto it = node.find("y"); it != node.end()) val.y = ReadFloatOr(*it, val.y);
            if (auto it = node.find("z"); it != node.end()) val.z = ReadFloatOr(*it, val.z);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::vec3& val) {
        node = { val.x, val.y, val.z };
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::vec4& val) {
        if (node.is_array() && node.size() >= 4) {
            val.x = ReadFloatOr(node[0], val.x);
            val.y = ReadFloatOr(node[1], val.y);
            val.z = ReadFloatOr(node[2], val.z);
            val.w = ReadFloatOr(node[3], val.w);
        } else if (node.is_object()) {
            if (auto it = node.find("x"); it != node.end()) val.x = ReadFloatOr(*it, val.x);
            if (auto it = node.find("y"); it != node.end()) val.y = ReadFloatOr(*it, val.y);
            if (auto it = node.find("z"); it != node.end()) val.z = ReadFloatOr(*it, val.z);
            if (auto it = node.find("w"); it != node.end()) val.w = ReadFloatOr(*it, val.w);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::vec4& val) {
        node = { val.x, val.y, val.z, val.w };
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::quat& val) {
        if (node.is_array() && node.size() >= 4) {
            val.w = ReadFloatOr(node[0], val.w);
            val.x = ReadFloatOr(node[1], val.x);
            val.y = ReadFloatOr(node[2], val.y);
            val.z = ReadFloatOr(node[3], val.z);
        } else if (node.is_object()) {
            if (auto it = node.find("w"); it != node.end()) val.w = ReadFloatOr(*it, val.w);
            if (auto it = node.find("x"); it != node.end()) val.x = ReadFloatOr(*it, val.x);
            if (auto it = node.find("y"); it != node.end()) val.y = ReadFloatOr(*it, val.y);
            if (auto it = node.find("z"); it != node.end()) val.z = ReadFloatOr(*it, val.z);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::quat& val) {
        node = { val.w, val.x, val.y, val.z };
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::mat4& val) {
        if (node.is_array() && node.size() >= 16) {
            float* ptr = glm::value_ptr(val);
            for (int i = 0; i < 16; ++i) ptr[i] = ReadFloatOr(node[i], ptr[i]);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::mat4& val) {
        const float* ptr = glm::value_ptr(val);
        node = nlohmann::json::array();
        for (int i = 0; i < 16; ++i) node.push_back(ptr[i]);
    }

    void Archive::ReadValue(const nlohmann::json& node, UUID& val) {
        if (node.is_number_integer() || node.is_number_unsigned()) {
            val = UUID(node.get<uint64_t>());
        } else if (node.is_string()) {
            const std::string& s = node.get_ref<const std::string&>();
            uint64_t parsed = 0;
            auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), parsed);
            val = (ec == std::errc{} && ptr == s.data() + s.size()) ? UUID(parsed) : UUID(0);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const UUID& val) {
        node = static_cast<uint64_t>(val);
    }

}
