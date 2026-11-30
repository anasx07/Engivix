#include "Engivix/Core/Archive.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include <glm/gtc/type_ptr.hpp>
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

    void Archive::ReadValue(const nlohmann::json& node, glm::vec2& val) {
        if (node.is_array() && node.size() >= 2) {
            val.x = node[0].get<float>();
            val.y = node[1].get<float>();
        } else if (node.is_object()) {
            val.x = node.value("x", val.x);
            val.y = node.value("y", val.y);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::vec2& val) {
        node = { val.x, val.y };
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::vec3& val) {
        if (node.is_array() && node.size() >= 3) {
            val.x = node[0].get<float>();
            val.y = node[1].get<float>();
            val.z = node[2].get<float>();
        } else if (node.is_object()) {
            val.x = node.value("x", val.x);
            val.y = node.value("y", val.y);
            val.z = node.value("z", val.z);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::vec3& val) {
        node = { val.x, val.y, val.z };
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::vec4& val) {
        if (node.is_array() && node.size() >= 4) {
            val.x = node[0].get<float>();
            val.y = node[1].get<float>();
            val.z = node[2].get<float>();
            val.w = node[3].get<float>();
        } else if (node.is_object()) {
            val.x = node.value("x", val.x);
            val.y = node.value("y", val.y);
            val.z = node.value("z", val.z);
            val.w = node.value("w", val.w);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::vec4& val) {
        node = { val.x, val.y, val.z, val.w };
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::quat& val) {
        if (node.is_array() && node.size() >= 4) {
            val.w = node[0].get<float>();
            val.x = node[1].get<float>();
            val.y = node[2].get<float>();
            val.z = node[3].get<float>();
        } else if (node.is_object()) {
            val.w = node.value("w", val.w);
            val.x = node.value("x", val.x);
            val.y = node.value("y", val.y);
            val.z = node.value("z", val.z);
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const glm::quat& val) {
        node = { val.w, val.x, val.y, val.z };
    }

    void Archive::ReadValue(const nlohmann::json& node, glm::mat4& val) {
        if (node.is_array() && node.size() >= 16) {
            float* ptr = glm::value_ptr(val);
            for (int i = 0; i < 16; ++i) ptr[i] = node[i].get<float>();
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
            try {
                val = UUID(std::stoull(node.get<std::string>()));
            } catch (...) {
                val = 0;
            }
        }
    }

    void Archive::WriteValue(nlohmann::json& node, const UUID& val) {
        node = static_cast<uint64_t>(val);
    }

}
