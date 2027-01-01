#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/Core/GraphSerialization.h"
#include "Engivix/Core/BlueprintRuntime.h"
#include "Engivix/Core/BlueprintIR.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/Archive.h"
#include "Engivix/Core/Log.h"
#include <charconv>

namespace Engivix {

    void BlueprintSerializer::SerializeRuntimeGraph(nlohmann::json& j, const RuntimeGraph* graph) {
        if (!graph) return;
        j["nodes"] = nlohmann::json::array();
        for (const auto& [id, node] : graph->Nodes) {
            nlohmann::json nj;
            nj["id"] = node.Id;
            nj["type"] = node.NodeType;
            nj["title"] = node.Title;
            nj["varId"] = node.VariableId;
            nj["pure"] = node.IsPure;

            nj["inputs"] = nlohmann::json::array();
            for (const auto& pin : node.InputPins) {
                nlohmann::json pj;
                pj["id"] = pin.Id;
                pj["name"] = pin.Name;
                pj["type"] = pin.Type;
                pj["default"] = pin.DefaultValue;
                pj["split"] = pin.IsSplit;
                pj["sub"] = pin.IsSubPin;
                pj["parent"] = pin.ParentPinId;
                pj["links"] = nlohmann::json::array();
                for (const auto& link : pin.Links) {
                    pj["links"].push_back({{"n", link.first}, {"p", link.second}});
                }
                nj["inputs"].push_back(pj);
            }

            nj["outputs"] = nlohmann::json::array();
            for (const auto& pin : node.OutputPins) {
                nlohmann::json pj;
                pj["id"] = pin.Id;
                pj["name"] = pin.Name;
                pj["type"] = pin.Type;
                pj["default"] = pin.DefaultValue;
                pj["split"] = pin.IsSplit;
                pj["sub"] = pin.IsSubPin;
                pj["parent"] = pin.ParentPinId;
                pj["links"] = nlohmann::json::array();
                for (const auto& link : pin.Links) {
                    pj["links"].push_back({{"n", link.first}, {"p", link.second}});
                }
                nj["outputs"].push_back(pj);
            }

            j["nodes"].push_back(nj);
        }
    }

    void BlueprintSerializer::DeserializeRuntimeGraph(const nlohmann::json& j, RuntimeGraph* graph) {
        if (!graph) return;
        graph->Nodes.clear();
        if (!j.contains("nodes") || !j["nodes"].is_array()) return;
        
        try {
            for (const auto& nj : j["nodes"]) {
                if (!nj.is_object()) continue;
                RuntimeNode node;
                node.Id = nj.value("id", "");
                node.NodeType = nj.value("type", "");
                node.Title = nj.value("title", "");
                node.VariableId = nj.value("varId", "");
                node.IsPure = nj.value("pure", false);

                if (nj.contains("inputs") && nj["inputs"].is_array()) {
                    for (const auto& pj : nj["inputs"]) {
                        if (!pj.is_object()) continue;
                        RuntimePin pin;
                        pin.Id = pj.value("id", "");
                        pin.Name = pj.value("name", "");
                        if (pj.contains("type")) {
                            if (pj["type"].is_string()) pin.Type = pj["type"].get<std::string>();
                            else if (pj["type"].is_number()) pin.Type = std::to_string(pj["type"].get<int>());
                        }
                        pin.DefaultValue = pj.value("default", "");
                        pin.IsSplit = pj.value("split", false);
                        pin.IsSubPin = pj.value("sub", false);
                        pin.ParentPinId = pj.value("parent", "");
                        pin.Direction = RuntimePinDirection::Input;
                        if (pj.contains("links") && pj["links"].is_array()) {
                            for (const auto& lj : pj["links"]) {
                                if (!lj.is_object()) continue;
                                pin.Links.push_back({lj.value("n", ""), lj.value("p", "")});
                            }
                        }
                        node.InputPins.push_back(pin);
                    }
                }

                if (nj.contains("outputs") && nj["outputs"].is_array()) {
                    for (const auto& pj : nj["outputs"]) {
                        if (!pj.is_object()) continue;
                        RuntimePin pin;
                        pin.Id = pj.value("id", "");
                        pin.Name = pj.value("name", "");
                        if (pj.contains("type")) {
                            if (pj["type"].is_string()) pin.Type = pj["type"].get<std::string>();
                            else if (pj["type"].is_number()) pin.Type = std::to_string(pj["type"].get<int>());
                        }
                        pin.DefaultValue = pj.value("default", "");
                        pin.IsSplit = pj.value("split", false);
                        pin.IsSubPin = pj.value("sub", false);
                        pin.ParentPinId = pj.value("parent", "");
                        pin.Direction = RuntimePinDirection::Output;
                        if (pj.contains("links") && pj["links"].is_array()) {
                            for (const auto& lj : pj["links"]) {
                                if (!lj.is_object()) continue;
                                pin.Links.push_back({lj.value("n", ""), lj.value("p", "")});
                            }
                        }
                        node.OutputPins.push_back(pin);
                    }
                }

                graph->Nodes[node.Id] = node;
            }
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("BlueprintSerializer: Exception in DeserializeRuntimeGraph: {}", e.what());
        }
    }

    void BlueprintSerializer::Serialize(const std::string& filePath, const Ref<BlueprintAsset>& blueprint) {
        if (!blueprint) return;
        nlohmann::json j;
        j["type"] = "Blueprint";
        j["version"] = 2;
        
        if (blueprint->Handle == 0) {
            AssetMetadata metadata;
            if (AssetRegistry::GetAssetData(filePath, metadata) && metadata.Handle != 0) {
                blueprint->Handle = metadata.Handle;
            } else {
                blueprint->Handle = AssetHandle();
            }
        }
        
        j["Handle"] = static_cast<uint64_t>(blueprint->Handle);
        j["name"] = blueprint->BlueprintName;
        j["Name"] = blueprint->BlueprintName;
        j["parent_path"] = blueprint->ParentBlueprintPath;
        j["blueprint_version"] = blueprint->Version;
        
        if (!blueprint->EditorData.empty()) {
            try {
                j["editor_data"] = nlohmann::json::parse(blueprint->EditorData);
            } catch (...) {
                // If it fails to parse, store as string
                j["editor_data"] = blueprint->EditorData;
            }
        }

        j["event_dispatchers"] = nlohmann::json::array();
        for (const auto& ed : blueprint->EventDispatchers) {
            j["event_dispatchers"].push_back(ed);
        }

        j["components"] = nlohmann::json::array();
        for (const auto& comp : blueprint->Components) {
            nlohmann::json cj;
            cj["id"] = (uint64_t)comp.Id;
            cj["name"] = comp.Name;
            cj["type"] = static_cast<uint8_t>(comp.Type);
            cj["asset_path"] = comp.AssetPath;
            cj["material_path"] = comp.MaterialPath;
            Archive::WriteNode(cj["pos"], comp.Position);
            Archive::WriteNode(cj["rot"], comp.Rotation);
            Archive::WriteNode(cj["scale"], comp.Scale);
            cj["parent_id"] = (uint64_t)comp.ParentId;
            j["components"].push_back(cj);
        }

        // Variables
        j["variables"] = nlohmann::json::array();
        for (auto& v : blueprint->Variables) {
            nlohmann::json vj;
            vj["id"] = (uint64_t)v.Id;
            vj["name"] = v.Name;
            vj["type"] = (int)v.Type;
            vj["default"] = v.DefaultValue;
            vj["category"] = v.Category;
            vj["tooltip"] = v.Tooltip;
            vj["instance_editable"] = v.IsInstanceEditable;
            j["variables"].push_back(vj);
        }

        if (blueprint->GeneratedClass) {
            // Main Graph
            nlohmann::json mgJ;
            SerializeRuntimeGraph(mgJ, blueprint->GeneratedClass->MainGraph.get());
            j["main_graph"] = mgJ;

            // Construction Graph
            if (blueprint->GeneratedClass->ConstructionGraph) {
                nlohmann::json cgJ;
                SerializeRuntimeGraph(cgJ, blueprint->GeneratedClass->ConstructionGraph.get());
                j["construction_graph"] = cgJ;
            }
        }

        // Functions
        j["functions"] = nlohmann::json::array();
        for (auto& func : blueprint->Functions) {
            nlohmann::json fj;
            fj["name"] = func.Name;
            fj["inputs"] = nlohmann::json::array();
            for (auto& inVar : func.Inputs) {
                nlohmann::json iv;
                iv["id"] = (uint64_t)inVar.Id;
                iv["name"] = inVar.Name;
                iv["type"] = (int)inVar.Type;
                iv["default"] = inVar.DefaultValue;
                fj["inputs"].push_back(iv);
            }
            fj["outputs"] = nlohmann::json::array();
            for (auto& outVar : func.Outputs) {
                nlohmann::json ov;
                ov["id"] = (uint64_t)outVar.Id;
                ov["name"] = outVar.Name;
                ov["type"] = (int)outVar.Type;
                ov["default"] = outVar.DefaultValue;
                fj["outputs"].push_back(ov);
            }
            fj["local_variables"] = nlohmann::json::array();
            for (auto& lv : func.LocalVariables) {
                nlohmann::json lvj;
                lvj["id"] = (uint64_t)lv.Id;
                lvj["name"] = lv.Name;
                lvj["type"] = (int)lv.Type;
                lvj["default"] = lv.DefaultValue;
                lvj["instance_editable"] = lv.IsInstanceEditable;
                fj["local_variables"].push_back(lvj);
            }
            if (func.Graph) {
                nlohmann::json fg;
                SerializeRuntimeGraph(fg, func.Graph.get());
                fj["graph"] = fg;
            }
            j["functions"].push_back(fj);
        }

        GraphSerialization::WriteJSON(filePath, j);
    }

    bool BlueprintSerializer::Deserialize(const std::string& filePath, Ref<BlueprintAsset>& blueprint) {
        nlohmann::json j;
        if (!GraphSerialization::ReadJSON(filePath, j)) return false;

        if (!blueprint) blueprint = CreateRef<BlueprintAsset>();
        
        try {
            if (j.contains("Handle")) {
                if (j["Handle"].is_number()) {
                    blueprint->Handle = AssetHandle(j["Handle"].get<uint64_t>());
                } else if (j["Handle"].is_string()) {
                    const auto& handleStr = j["Handle"].get_ref<const std::string&>();
                    uint64_t parsed = 0;
                    auto [ptr, ec] = std::from_chars(handleStr.data(), handleStr.data() + handleStr.size(), parsed);
                    if (ec == std::errc{} && ptr == handleStr.data() + handleStr.size()) {
                        blueprint->Handle = AssetHandle(parsed);
                    } else {
                        blueprint->Handle = AssetHandle();
                    }
                }
            } else {
                AssetMetadata metadata;
                if (AssetRegistry::GetAssetData(filePath, metadata)) {
                    blueprint->Handle = metadata.Handle;
                } else {
                    blueprint->Handle = AssetHandle();
                }
            }
            
            if (j.contains("name") && j["name"].is_string() && !j["name"].get<std::string>().empty()) {
                blueprint->BlueprintName = j["name"].get<std::string>();
            } else if (j.contains("Name") && j["Name"].is_string() && !j["Name"].get<std::string>().empty()) {
                blueprint->BlueprintName = j["Name"].get<std::string>();
            } else {
                blueprint->BlueprintName = std::filesystem::path(filePath).stem().string();
            }
            blueprint->ParentBlueprintPath = j.value("parent_path", "");
            blueprint->Version = j.value("blueprint_version", 1u);
            
            if (j.contains("editor_data")) {
                if (j["editor_data"].is_string()) {
                    blueprint->EditorData = j["editor_data"].get<std::string>();
                } else {
                    blueprint->EditorData = j["editor_data"].dump();
                }
            } else {
                // BACKWARD COMPATIBILITY: If editor_data is missing, maybe it's an old file where the UI graph was serialized flat
                if (j.contains("nodes")) {
                    blueprint->EditorData = j.dump(); // Treat the whole old file as EditorData so Editor can recover it!
                }
            }

            blueprint->EventDispatchers.clear();
            if (j.contains("event_dispatchers") && j["event_dispatchers"].is_array()) {
                for (auto& ed : j["event_dispatchers"]) {
                    if (ed.is_string()) {
                        blueprint->EventDispatchers.push_back(ed.get<std::string>());
                    }
                }
            }

            blueprint->ComponentTypes.clear();
            blueprint->Components.clear();
            
            if (j.contains("components") && j["components"].is_array()) {
                if (j["components"].size() > 0 && j["components"][0].is_string()) {
                    for (auto& comp : j["components"]) {
                        if (comp.is_string()) {
                            blueprint->ComponentTypes.push_back(comp.get<std::string>());
                        }
                    }
                } else {
                    for (auto& cj : j["components"]) {
                        if (!cj.is_object()) continue;
                        BlueprintAsset::BlueprintComponentNode comp;
                        comp.Id = cj.value("id", (uint64_t)UUID());
                        comp.Name = cj.value("name", "");
                        comp.Type = static_cast<ComponentType>(cj.value("type", static_cast<uint8_t>(ComponentType::StaticMesh)));
                        comp.AssetPath = cj.value("asset_path", "");
                        comp.MaterialPath = cj.value("material_path", "");
                        if (cj.contains("pos")) Archive::ReadNode(cj["pos"], comp.Position);
                        if (cj.contains("rot")) Archive::ReadNode(cj["rot"], comp.Rotation);
                        if (cj.contains("scale")) Archive::ReadNode(cj["scale"], comp.Scale);
                        comp.ParentId = cj.value("parent_id", 0ull);
                        blueprint->Components.push_back(comp);
                    }
                }
            }

            if (blueprint->Components.empty() && !blueprint->ComponentTypes.empty()) {
                for (size_t i = 0; i < blueprint->ComponentTypes.size(); ++i) {
                    BlueprintAsset::BlueprintComponentNode comp;
                    comp.Id = UUID();
                    comp.Name = "Component_" + std::to_string(i);
                    comp.AssetPath = blueprint->ComponentTypes[i];
                    comp.ParentId = 0;
                    blueprint->Components.push_back(comp);
                }
                blueprint->ComponentTypes.clear();
            }

            blueprint->Variables.clear();
            if (j.contains("variables") && j["variables"].is_array()) {
                for (auto& vj : j["variables"]) {
                    if (!vj.is_object()) continue;
                    BlueprintVariable v;
                    if (vj.contains("id") && vj["id"].is_number()) {
                        v.Id = vj["id"].get<uint64_t>();
                    } else {
                        v.Id = UUID();
                    }
                    v.Name = vj.value("name", "");
                    v.Type = (BlueprintVariableType)vj.value("type", 0);
                    v.DefaultValue = vj.value("default", "");
                    v.Category = vj.value("category", "Default");
                    v.Tooltip = vj.value("tooltip", "");
                    v.IsInstanceEditable = vj.value("instance_editable", false);
                    blueprint->Variables.push_back(v);
                }
            }

            if (!blueprint->GeneratedClass) {
                blueprint->GeneratedClass = std::make_shared<BlueprintGeneratedClass>();
            }
            if (!blueprint->GeneratedClass->MainGraph) {
                blueprint->GeneratedClass->MainGraph = std::make_shared<RuntimeGraph>();
            }
            if (!blueprint->GeneratedClass->ConstructionGraph) {
                blueprint->GeneratedClass->ConstructionGraph = std::make_shared<RuntimeGraph>();
            }

            if (j.contains("main_graph")) {
                DeserializeRuntimeGraph(j["main_graph"], blueprint->GeneratedClass->MainGraph.get());
            }

            if (j.contains("construction_graph")) {
                DeserializeRuntimeGraph(j["construction_graph"], blueprint->GeneratedClass->ConstructionGraph.get());
            }

            blueprint->Functions.clear();
            if (j.contains("functions") && j["functions"].is_array()) {
                for (auto& fj : j["functions"]) {
                    if (!fj.is_object()) continue;
                    BlueprintFunction func;
                    func.Name = fj.value("name", "");
                    if (fj.contains("inputs") && fj["inputs"].is_array()) {
                        for (auto& iv : fj["inputs"]) {
                            if (!iv.is_object()) continue;
                            BlueprintVariable v;
                            if (iv.contains("id") && iv["id"].is_number()) v.Id = iv["id"].get<uint64_t>();
                            else v.Id = UUID();
                            v.Name = iv.value("name", "");
                            v.Type = (BlueprintVariableType)iv.value("type", 0);
                            v.DefaultValue = iv.value("default", "");
                            v.Category = iv.value("category", "Default");
                            v.Tooltip = iv.value("tooltip", "");
                            func.Inputs.push_back(v);
                        }
                    }
                    if (fj.contains("outputs") && fj["outputs"].is_array()) {
                        for (auto& ov : fj["outputs"]) {
                            if (!ov.is_object()) continue;
                            BlueprintVariable v;
                            if (ov.contains("id") && ov["id"].is_number()) v.Id = ov["id"].get<uint64_t>();
                            else v.Id = UUID();
                            v.Name = ov.value("name", "");
                            v.Type = (BlueprintVariableType)ov.value("type", 0);
                            v.DefaultValue = ov.value("default", "");
                            v.Category = ov.value("category", "Default");
                            v.Tooltip = ov.value("tooltip", "");
                            func.Outputs.push_back(v);
                        }
                    }
                    if (fj.contains("local_variables") && fj["local_variables"].is_array()) {
                        for (auto& lvj : fj["local_variables"]) {
                            if (!lvj.is_object()) continue;
                            BlueprintVariable v;
                            if (lvj.contains("id") && lvj["id"].is_number()) v.Id = lvj["id"].get<uint64_t>();
                            else v.Id = UUID();
                            v.Name = lvj.value("name", "");
                            v.Type = (BlueprintVariableType)lvj.value("type", 0);
                            v.DefaultValue = lvj.value("default", "");
                            v.Category = lvj.value("category", "Local");
                            v.Tooltip = lvj.value("tooltip", "");
                            v.IsInstanceEditable = lvj.value("instance_editable", false);
                            func.LocalVariables.push_back(v);
                        }
                    }
                    if (fj.contains("graph")) {
                        func.Graph = std::make_shared<RuntimeGraph>();
                        DeserializeRuntimeGraph(fj["graph"], func.Graph.get());
                    }
                    blueprint->Functions.push_back(func);
                }
            }

            BlueprintIRBuilder::EnsureCompiledIR(blueprint->GeneratedClass, blueprint->Variables);
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("BlueprintSerializer: Exception deserializing blueprint from '{}': {}", filePath, e.what());
            return false;
        }

        return true;
    }

}
