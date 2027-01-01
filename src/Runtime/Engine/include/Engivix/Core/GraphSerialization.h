#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/VFS.h"

#include <nlohmann/json.hpp>
#include <memory>
#include <string>
#include <fstream>
#include <iomanip>
#include <functional>

namespace Engivix::UI { class Graph; class GraphNode; }

namespace Engivix {
namespace GraphSerialization {

    inline void WriteJSON(const std::string& path, const nlohmann::json& j) {
        std::string resolved = path;
        if (!VFS::Resolve(path).empty() && path.find(':') == std::string::npos) {
            resolved = VFS::Resolve(path);
        }
        std::ofstream out(resolved);
        if (out.is_open()) {
            out << std::setw(4) << j << std::endl;
        }
    }

    inline bool ReadJSON(const std::string& path, nlohmann::json& out) {
        std::ifstream in(path);
        if (in.is_open()) {
            try {
                in >> out;
                return true;
            } catch (...) {
                return false;
            }
        }
        const std::string resolved = VFS::Resolve(path);
        if (!resolved.empty() && resolved != path) {
            std::ifstream rin(resolved);
            if (rin.is_open()) {
                try {
                    rin >> out;
                    return true;
                } catch (...) {
                    return false;
                }
            }
        }
        if (VFS::Exists(path)) {
            std::vector<uint8_t> bytes = VFS::ReadFile(path);
            if (!bytes.empty()) {
                try {
                    out = nlohmann::json::parse(bytes.begin(), bytes.end());
                    return true;
                } catch (...) {
                    return false;
                }
            }
        }
        return false;
    }

    ENGIVIX_API void SerializeGraph(nlohmann::json& j, const Engivix::UI::Graph* graph);

    ENGIVIX_API bool DeserializeGraph(const nlohmann::json& j, Engivix::UI::Graph* graph,
                          const std::function<Ref<Engivix::UI::GraphNode>(const std::string&)>& nodeFactory);

}}
