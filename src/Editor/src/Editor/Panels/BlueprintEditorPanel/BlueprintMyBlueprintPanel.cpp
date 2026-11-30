// Force Recompile BlueprintMyBlueprintPanel.cpp
#include "BlueprintEditorPanel.h"
#include <chrono>
#include <algorithm>

#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/STabView.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"

#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "EngivixUI/Editor/GraphNodes/Commands/GraphCommands.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphBuilder.h"

#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"

namespace Engivix {

// ============================================================================
// Sidebar Undoable Commands and Find References Helpers
// ============================================================================
class RenameVariableCommand : public Engivix::ICommand {
public:
    RenameVariableCommand(std::weak_ptr<BlueprintEditorPanel::State> state, const std::string& oldName, const std::string& newName)
        : m_state(state), m_oldName(oldName), m_newName(newName) {}
        
    virtual void Execute() override {
        Rename(m_oldName, m_newName);
    }
    
    virtual void Undo() override {
        Rename(m_newName, m_oldName);
    }
    
    virtual std::string GetDescription() const override { return "Rename Variable"; }
    
private:
    void Rename(const std::string& from, const std::string& to) {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        
        // 1. Rename in asset variables list
        std::string varId;
        for (auto& v : state->CurrentBlueprint->Variables) {
            if (v.Name == from) {
                v.Name = to;
                varId = std::to_string((uint64_t)v.Id);
                break;
            }
        }
        if (varId.empty()) {
            for (auto& v : state->CurrentBlueprint->Variables) {
                if (v.Name == to) {
                    varId = std::to_string((uint64_t)v.Id);
                    break;
                }
            }
        }
        
        // 2. Cascade rename nodes in all graphs
        auto renameInGraph = [&](Engivix::UI::Graph* graph) {
            if (!graph) return;
            std::lock_guard<std::recursive_mutex> lock(graph->getMutex());
            for (auto& node : graph->getNodes()) {
                if (!node) continue;
                bool isVarNode = (node->nodeType == "get_var" || node->nodeType == "set_var");
                if (isVarNode) {
                    bool match = false;
                    if (!node->variableId.empty() && !varId.empty() && node->variableId == varId) {
                        match = true;
                    } else if (node->variableId == from) {
                        match = true;
                    } else if (node->title == from) {
                        match = true;
                    } else if (node->properties.count("VarName") && node->properties.at("VarName") == from) {
                        match = true;
                    }
                    if (match) {
                        node->title = to;
                        node->properties["VarName"] = to;
                        if (node->variableId == from) {
                            node->variableId = !varId.empty() ? varId : to;
                        } else if (!varId.empty() && node->variableId.empty()) {
                            node->variableId = varId;
                        }
                        if (node->nodeType == "get_var") {
                            auto* p = node->findOutputPin("Value");
                            if (p) p->defaultValue = to;
                        }
                    }
                }
            }
        };
        
        if (state->BlueprintGraph) renameInGraph(state->BlueprintGraph.get());
        if (state->ConstructionGraph) renameInGraph(state->ConstructionGraph.get());
        for (auto& [name, funcGraph] : state->FunctionGraphs) {
            renameInGraph(funcGraph.get());
        }
        if (state->CurrentBlueprint) {
            for (const auto& f : state->CurrentBlueprint->Functions) {
                if (state->FunctionGraphs.find(f.Name) != state->FunctionGraphs.end()) {
                    renameInGraph(state->FunctionGraphs[f.Name].get());
                }
            }
        }

        if (state->SelectedVariableName == from) {
            state->SelectedVariableName = to;
        }
        
        // 3. Refresh UI
        if (state->VariablesContainer) {
            state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        }
        if (auto pGraphPanel = state->GraphPanel.lock()) {
            pGraphPanel->syncNodeWidgets();
        }
        if (auto pEvtPanel = state->EventGraphPanel.lock()) {
            pEvtPanel->syncNodeWidgets();
        }
        if (auto pConstPanel = state->ConstructionGraphPanel.lock()) {
            pConstPanel->syncNodeWidgets();
        }
        for (auto& [fname, weakPanel] : state->FunctionGraphPanels) {
            if (auto pFuncPanel = weakPanel.lock()) {
                pFuncPanel->syncNodeWidgets();
            }
        }
        BlueprintEditorPanel::RunCompilation(state);
    }
    
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    std::string m_oldName;
    std::string m_newName;
};

class DeleteVariableCommand : public Engivix::ICommand {
public:
    DeleteVariableCommand(std::weak_ptr<BlueprintEditorPanel::State> state, BlueprintVariable var)
        : m_state(state), m_var(var) {
        FindReferencingNodes();
    }
    
    virtual void Execute() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        auto& vars = state->CurrentBlueprint->Variables;
        auto it = std::find_if(vars.begin(), vars.end(), [&](const auto& v) { return v.Id == m_var.Id; });
        if (it != vars.end()) {
            m_varIndex = std::distance(vars.begin(), it);
            vars.erase(it);
        }
        
        // Delete referencing nodes in graphs
        for (auto& cmd : m_deleteCmds) {
            cmd->Execute();
        }
        
        RefreshUI(state);
    }
    
    virtual void Undo() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        auto& vars = state->CurrentBlueprint->Variables;
        if (m_varIndex >= 0 && m_varIndex <= (int)vars.size()) {
            vars.insert(vars.begin() + m_varIndex, m_var);
        } else {
            vars.push_back(m_var);
        }
        
        // Restore referencing nodes in reverse order
        for (auto it = m_deleteCmds.rbegin(); it != m_deleteCmds.rend(); ++it) {
            (*it)->Undo();
        }
        
        RefreshUI(state);
    }
    
    virtual std::string GetDescription() const override { return "Delete Variable"; }
    
private:
    void FindReferencingNodes() {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        std::string varId = std::to_string((uint64_t)m_var.Id);
        auto findInGraph = [&](Engivix::UI::Graph* graph) {
            if (!graph) return;
            std::vector<Engivix::UI::GraphNode*> nodesToDelete;
            std::lock_guard<std::recursive_mutex> lock(graph->getMutex());
            for (const auto& node : graph->getNodes()) {
                if (!node) continue;
                bool isVarNode = (node->nodeType == "get_var" || node->nodeType == "set_var");
                if (isVarNode) {
                    bool match = false;
                    if (!node->variableId.empty() && !varId.empty() && node->variableId == varId) {
                        match = true;
                    } else if (node->variableId == m_var.Name) {
                        match = true;
                    } else if (node->title == m_var.Name) {
                        match = true;
                    } else if (node->properties.count("VarName") && node->properties.at("VarName") == m_var.Name) {
                        match = true;
                    }
                    if (match) {
                        nodesToDelete.push_back(node.get());
                    }
                }
            }
            if (!nodesToDelete.empty()) {
                m_deleteCmds.push_back(std::make_unique<Engivix::UI::DeleteNodesCommand>(graph, nodesToDelete));
            }
        };
        
        if (state->BlueprintGraph) findInGraph(state->BlueprintGraph.get());
        if (state->ConstructionGraph) findInGraph(state->ConstructionGraph.get());
        for (auto& [name, funcGraph] : state->FunctionGraphs) {
            findInGraph(funcGraph.get());
        }
        if (state->CurrentBlueprint) {
            for (const auto& f : state->CurrentBlueprint->Functions) {
                if (state->FunctionGraphs.find(f.Name) != state->FunctionGraphs.end()) {
                    findInGraph(state->FunctionGraphs[f.Name].get());
                }
            }
        }
    }
    
    void RefreshUI(const std::shared_ptr<BlueprintEditorPanel::State>& state) {
        if (!state) return;
        if (state->VariablesContainer) {
            state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        }
        if (auto pGraphPanel = state->GraphPanel.lock()) {
            pGraphPanel->syncNodeWidgets();
        }
        if (auto pEvtPanel = state->EventGraphPanel.lock()) {
            pEvtPanel->syncNodeWidgets();
        }
        if (auto pConstPanel = state->ConstructionGraphPanel.lock()) {
            pConstPanel->syncNodeWidgets();
        }
        for (auto& [fname, weakPanel] : state->FunctionGraphPanels) {
            if (auto pFuncPanel = weakPanel.lock()) {
                pFuncPanel->syncNodeWidgets();
            }
        }
        BlueprintEditorPanel::RunCompilation(state);
    }
    
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    BlueprintVariable m_var;
    int m_varIndex = -1;
    std::vector<std::unique_ptr<Engivix::UI::DeleteNodesCommand>> m_deleteCmds;
};

class RenameFunctionCommand : public Engivix::ICommand {
public:
    RenameFunctionCommand(std::weak_ptr<BlueprintEditorPanel::State> state, const std::string& oldName, const std::string& newName)
        : m_state(state), m_oldName(oldName), m_newName(newName) {}
        
    virtual void Execute() override {
        Rename(m_oldName, m_newName);
    }
    
    virtual void Undo() override {
        Rename(m_newName, m_oldName);
    }
    
    virtual std::string GetDescription() const override { return "Rename Function"; }
    
private:
    void Rename(const std::string& from, const std::string& to) {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        
        // 1. Rename in asset functions list
        for (auto& f : state->CurrentBlueprint->Functions) {
            if (f.Name == from) {
                f.Name = to;
                break;
            }
        }

        // Re-key in FunctionGraphs map if present
        if (state->FunctionGraphs.find(from) != state->FunctionGraphs.end()) {
            state->FunctionGraphs[to] = state->FunctionGraphs[from];
            state->FunctionGraphs.erase(from);
        }
        if (state->FunctionGraphPanels.find(from) != state->FunctionGraphPanels.end()) {
            state->FunctionGraphPanels[to] = state->FunctionGraphPanels[from];
            state->FunctionGraphPanels.erase(from);
        }

        if (state->FunctionGraphs[to]) {
            std::lock_guard<std::recursive_mutex> lock(state->FunctionGraphs[to]->getMutex());
            for (auto& node : state->FunctionGraphs[to]->getNodes()) {
                if (node->nodeType == from + "_entry" || node->nodeType == to + "_entry") {
                    node->nodeType = to + "_entry";
                    node->title = to;
                }
            }
        }
        
        if (state->SelectedFunctionName == from) {
            state->SelectedFunctionName = to;
        }
        
        // 2. Cascade rename nodes in all graphs
        auto renameInGraph = [&](Engivix::UI::Graph* graph) {
            if (!graph) return;
            std::lock_guard<std::recursive_mutex> lock(graph->getMutex());
            for (auto& node : graph->getNodes()) {
                if (!node) continue;
                if (node->nodeType == "function_call") {
                    std::string nodeFuncName;
                    auto it = node->properties.find("FunctionName");
                    if (it != node->properties.end() && !it->second.empty()) {
                        nodeFuncName = it->second;
                    } else if (node->title.rfind("Call ", 0) == 0) {
                        nodeFuncName = node->title.substr(5);
                    } else {
                        nodeFuncName = node->title;
                    }
                    if (nodeFuncName == from) {
                        node->properties["FunctionName"] = to;
                        node->title = "Call " + to;
                    }
                }
            }
        };
        
        if (state->BlueprintGraph) renameInGraph(state->BlueprintGraph.get());
        if (state->ConstructionGraph) renameInGraph(state->ConstructionGraph.get());
        for (auto& [name, funcGraph] : state->FunctionGraphs) {
            renameInGraph(funcGraph.get());
        }
        
        // 3. Update function tab in place
        BlueprintEditorPanel::RenameFunctionTab(state, from, to);
        
        // 4. Refresh UI
        if (state->VariablesContainer) {
            state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        }
        if (state->PropertiesContainer) {
            state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
        }
        if (auto pGraphPanel = state->GraphPanel.lock()) {
            pGraphPanel->syncNodeWidgets();
        }
        if (auto pEvtPanel = state->EventGraphPanel.lock()) {
            pEvtPanel->syncNodeWidgets();
        }
        if (auto pConstPanel = state->ConstructionGraphPanel.lock()) {
            pConstPanel->syncNodeWidgets();
        }
        for (auto& [fname, weakPanel] : state->FunctionGraphPanels) {
            if (auto pFuncPanel = weakPanel.lock()) {
                pFuncPanel->syncNodeWidgets();
            }
        }
        BlueprintEditorPanel::RunCompilation(state);
    }
    
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    std::string m_oldName;
    std::string m_newName;
};

class DeleteFunctionCommand : public Engivix::ICommand {
public:
    DeleteFunctionCommand(std::weak_ptr<BlueprintEditorPanel::State> state, BlueprintFunction func)
        : m_state(state), m_func(func) {
        FindReferencingNodes();
    }
    
    virtual void Execute() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        auto& funcs = state->CurrentBlueprint->Functions;
        auto it = std::find_if(funcs.begin(), funcs.end(), [&](const auto& f) { return f.Name == m_func.Name; });
        if (it != funcs.end()) {
            m_funcIndex = std::distance(funcs.begin(), it);
            funcs.erase(it);
        }
        
        // Save and remove function graph from state->FunctionGraphs
        auto gIt = state->FunctionGraphs.find(m_func.Name);
        if (gIt != state->FunctionGraphs.end()) {
            m_savedGraph = gIt->second;
            state->FunctionGraphs.erase(gIt);
        }
        state->FunctionGraphPanels.erase(m_func.Name);

        if (state->SelectedFunctionName == m_func.Name) {
            state->SelectedFunctionName.clear();
        }

        // Close tab if open
        auto openIt = std::find(state->OpenFunctionNames.begin(), state->OpenFunctionNames.end(), m_func.Name);
        if (openIt != state->OpenFunctionNames.end()) {
            m_wasOpenIndex = (int)std::distance(state->OpenFunctionNames.begin(), openIt);
        } else {
            m_wasOpenIndex = -1;
        }
        
        // Delete referencing nodes in other graphs
        for (auto& cmd : m_deleteCmds) {
            cmd->Execute();
        }
        
        // Close function tab in place
        BlueprintEditorPanel::CloseFunctionTab(state, m_func.Name);
        
        RefreshUI(state);
    }
    
    virtual void Undo() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        auto& funcs = state->CurrentBlueprint->Functions;
        if (m_funcIndex >= 0 && m_funcIndex <= (int)funcs.size()) {
            funcs.insert(funcs.begin() + m_funcIndex, m_func);
        } else {
            funcs.push_back(m_func);
        }
        
        // Restore function graph
        if (m_savedGraph) {
            state->FunctionGraphs[m_func.Name] = m_savedGraph;
        }
        state->SelectedFunctionName = m_func.Name;

        // Restore referencing nodes
        for (auto it = m_deleteCmds.rbegin(); it != m_deleteCmds.rend(); ++it) {
            (*it)->Undo();
        }
        
        // Restore function tab in place if it was open
        if (m_wasOpenIndex >= 0) {
            BlueprintEditorPanel::OpenFunctionTab(state, m_func.Name);
        }
        
        RefreshUI(state);
    }
    
    virtual std::string GetDescription() const override { return "Delete Function"; }
    
private:
    void FindReferencingNodes() {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        auto findInGraph = [&](Engivix::UI::Graph* graph) {
            if (!graph) return;
            std::vector<Engivix::UI::GraphNode*> nodesToDelete;
            std::lock_guard<std::recursive_mutex> lock(graph->getMutex());
            for (const auto& node : graph->getNodes()) {
                if (!node) continue;
                if (node->nodeType == "function_call") {
                    std::string nodeFuncName;
                    auto it = node->properties.find("FunctionName");
                    if (it != node->properties.end() && !it->second.empty()) {
                        nodeFuncName = it->second;
                    } else if (node->title.rfind("Call ", 0) == 0) {
                        nodeFuncName = node->title.substr(5);
                    } else {
                        nodeFuncName = node->title;
                    }
                    if (nodeFuncName == m_func.Name) {
                        nodesToDelete.push_back(node.get());
                    }
                }
            }
            if (!nodesToDelete.empty()) {
                m_deleteCmds.push_back(std::make_unique<Engivix::UI::DeleteNodesCommand>(graph, nodesToDelete));
            }
        };
        
        if (state->BlueprintGraph) findInGraph(state->BlueprintGraph.get());
        if (state->ConstructionGraph) findInGraph(state->ConstructionGraph.get());
        if (state->CurrentBlueprint) {
            for (const auto& f : state->CurrentBlueprint->Functions) {
                if (f.Name != m_func.Name && state->FunctionGraphs.find(f.Name) != state->FunctionGraphs.end()) {
                    findInGraph(state->FunctionGraphs[f.Name].get());
                }
            }
        }
    }
    
    void RefreshUI(const std::shared_ptr<BlueprintEditorPanel::State>& state) {
        if (!state) return;
        if (state->VariablesContainer) {
            state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        }
        if (state->PropertiesContainer) {
            state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
        }
        if (auto pGraphPanel = state->GraphPanel.lock()) {
            pGraphPanel->syncNodeWidgets();
        }
        BlueprintEditorPanel::RunCompilation(state);
    }
    
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    BlueprintFunction m_func;
    Ref<Engivix::UI::Graph> m_savedGraph;
    int m_funcIndex = -1;
    int m_wasOpenIndex = -1;
    std::vector<std::unique_ptr<Engivix::UI::DeleteNodesCommand>> m_deleteCmds;
};

class RenameLocalVariableCommand : public Engivix::ICommand {
public:
    RenameLocalVariableCommand(std::weak_ptr<BlueprintEditorPanel::State> state, const std::string& funcName, const std::string& oldName, const std::string& newName)
        : m_state(state), m_funcName(funcName), m_oldName(oldName), m_newName(newName) {}
        
    virtual void Execute() override {
        Rename(m_oldName, m_newName);
    }
    
    virtual void Undo() override {
        Rename(m_newName, m_oldName);
    }
    
    virtual std::string GetDescription() const override { return "Rename Local Variable"; }
    
private:
    void Rename(const std::string& from, const std::string& to) {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        
        // 1. Rename in function's local variables list
        std::string varId;
        for (auto& f : state->CurrentBlueprint->Functions) {
            if (f.Name == m_funcName) {
                for (auto& lv : f.LocalVariables) {
                    if (lv.Name == from) {
                        lv.Name = to;
                        varId = std::to_string((uint64_t)lv.Id);
                        break;
                    }
                }
                if (varId.empty()) {
                    for (auto& lv : f.LocalVariables) {
                        if (lv.Name == to) {
                            varId = std::to_string((uint64_t)lv.Id);
                            break;
                        }
                    }
                }
                
                // 2. Cascade rename nodes in function's graph
                if (state->FunctionGraphs[f.Name]) {
                    std::lock_guard<std::recursive_mutex> lock(state->FunctionGraphs[f.Name]->getMutex());
                    for (auto& node : state->FunctionGraphs[f.Name]->getNodes()) {
                        if (!node) continue;
                        bool isLocalVarNode = (node->nodeType == "get_local_var" || node->nodeType == "set_local_var");
                        if (isLocalVarNode) {
                            bool match = false;
                            if (!node->variableId.empty() && !varId.empty() && node->variableId == varId) {
                                match = true;
                            } else if (node->variableId == from) {
                                match = true;
                            } else if (node->title == from) {
                                match = true;
                            } else if (node->properties.count("VarName") && node->properties.at("VarName") == from) {
                                match = true;
                            }
                            if (match) {
                                node->title = to;
                                node->properties["VarName"] = to;
                                if (node->variableId == from) {
                                    node->variableId = !varId.empty() ? varId : to;
                                } else if (!varId.empty() && node->variableId.empty()) {
                                    node->variableId = varId;
                                }
                                if (node->nodeType == "get_local_var") {
                                    auto* p = node->findOutputPin("Value");
                                    if (p) p->defaultValue = to;
                                }
                            }
                        }
                    }
                }
                break;
            }
        }

        if (state->SelectedLocalVariableName == from) {
            state->SelectedLocalVariableName = to;
        }
        
        // 3. Refresh UI
        if (state->VariablesContainer) {
            state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        }
        if (auto pGraphPanel = state->GraphPanel.lock()) {
            pGraphPanel->syncNodeWidgets();
        }
        if (auto pEvtPanel = state->EventGraphPanel.lock()) {
            pEvtPanel->syncNodeWidgets();
        }
        if (auto pConstPanel = state->ConstructionGraphPanel.lock()) {
            pConstPanel->syncNodeWidgets();
        }
        for (auto& [fname, weakPanel] : state->FunctionGraphPanels) {
            if (auto pFuncPanel = weakPanel.lock()) {
                pFuncPanel->syncNodeWidgets();
            }
        }
        BlueprintEditorPanel::RunCompilation(state);
    }
    
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    std::string m_funcName;
    std::string m_oldName;
    std::string m_newName;
};

class DeleteLocalVariableCommand : public Engivix::ICommand {
public:
    DeleteLocalVariableCommand(std::weak_ptr<BlueprintEditorPanel::State> state, const std::string& funcName, BlueprintVariable var)
        : m_state(state), m_funcName(funcName), m_var(var) {
        FindReferencingNodes();
    }
    
    virtual void Execute() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        for (auto& f : state->CurrentBlueprint->Functions) {
            if (f.Name == m_funcName) {
                auto& lvs = f.LocalVariables;
                auto it = std::find_if(lvs.begin(), lvs.end(), [&](const auto& v) { return v.Id == m_var.Id; });
                if (it != lvs.end()) {
                    m_varIndex = std::distance(lvs.begin(), it);
                    lvs.erase(it);
                }
                break;
            }
        }
        
        // Delete referencing nodes in graph
        for (auto& cmd : m_deleteCmds) {
            cmd->Execute();
        }
        
        RefreshUI(state);
    }
    
    virtual void Undo() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        for (auto& f : state->CurrentBlueprint->Functions) {
            if (f.Name == m_funcName) {
                auto& lvs = f.LocalVariables;
                if (m_varIndex >= 0 && m_varIndex <= (int)lvs.size()) {
                    lvs.insert(lvs.begin() + m_varIndex, m_var);
                } else {
                    lvs.push_back(m_var);
                }
                break;
            }
        }
        
        // Restore referencing nodes
        for (auto it = m_deleteCmds.rbegin(); it != m_deleteCmds.rend(); ++it) {
            (*it)->Undo();
        }
        
        RefreshUI(state);
    }
    
    virtual std::string GetDescription() const override { return "Delete Local Variable"; }
    
private:
    void FindReferencingNodes() {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        std::string varId = std::to_string((uint64_t)m_var.Id);
        for (const auto& f : state->CurrentBlueprint->Functions) {
            if (f.Name == m_funcName) {
                if (state->FunctionGraphs[f.Name]) {
                    std::vector<Engivix::UI::GraphNode*> nodesToDelete;
                    std::lock_guard<std::recursive_mutex> lock(state->FunctionGraphs[f.Name]->getMutex());
                    for (const auto& node : state->FunctionGraphs[f.Name]->getNodes()) {
                        if (!node) continue;
                        bool isLocalVarNode = (node->nodeType == "get_local_var" || node->nodeType == "set_local_var");
                        if (isLocalVarNode) {
                            bool match = false;
                            if (!node->variableId.empty() && !varId.empty() && node->variableId == varId) {
                                match = true;
                            } else if (node->variableId == m_var.Name) {
                                match = true;
                            } else if (node->title == m_var.Name) {
                                match = true;
                            } else if (node->properties.count("VarName") && node->properties.at("VarName") == m_var.Name) {
                                match = true;
                            }
                            if (match) {
                                nodesToDelete.push_back(node.get());
                            }
                        }
                    }
                    if (!nodesToDelete.empty()) {
                        m_deleteCmds.push_back(std::make_unique<Engivix::UI::DeleteNodesCommand>(state->FunctionGraphs[f.Name].get(), nodesToDelete));
                    }
                }
                break;
            }
        }
    }
    
    void RefreshUI(const std::shared_ptr<BlueprintEditorPanel::State>& state) {
        if (!state) return;
        if (state->VariablesContainer) {
            state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        }
        if (auto pGraphPanel = state->GraphPanel.lock()) {
            pGraphPanel->syncNodeWidgets();
        }
        if (auto pEvtPanel = state->EventGraphPanel.lock()) {
            pEvtPanel->syncNodeWidgets();
        }
        if (auto pConstPanel = state->ConstructionGraphPanel.lock()) {
            pConstPanel->syncNodeWidgets();
        }
        for (auto& [fname, weakPanel] : state->FunctionGraphPanels) {
            if (auto pFuncPanel = weakPanel.lock()) {
                pFuncPanel->syncNodeWidgets();
            }
        }
        BlueprintEditorPanel::RunCompilation(state);
    }
    
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    std::string m_funcName;
    BlueprintVariable m_var;
    int m_varIndex = -1;
    std::vector<std::unique_ptr<Engivix::UI::DeleteNodesCommand>> m_deleteCmds;
};

static void PerformFindReferences(std::shared_ptr<BlueprintEditorPanel::State> state, const std::string& query, bool isVariable) {
    if (!state) return;
    state->FindResults.clear();
    state->LastSearchQuery = query;

    auto searchGraph = [&](const std::string& graphName, const Ref<Engivix::UI::Graph>& graph) {
        if (!graph) return;
        std::lock_guard<std::recursive_mutex> lock(graph->getMutex());
        for (const auto& node : graph->getNodes()) {
            if (!node) continue;
            if (isVariable) {
                bool match = (node->title == query);
                if (!match && node->properties.count("VarName")) {
                    match = (node->properties.at("VarName") == query);
                }
                if ((node->nodeType == "get_var" || node->nodeType == "set_var" || node->nodeType == "get_local_var" || node->nodeType == "set_local_var") && match) {
                    std::string matchType = "Variable Read (Get)";
                    if (node->nodeType == "set_var" || node->nodeType == "set_local_var") {
                        matchType = "Variable Write (Set)";
                    }
                    state->FindResults.push_back({ graphName, node->id, node->title, matchType });
                }
            } else {
                bool match = (node->title == query);
                if (!match && node->properties.count("FunctionName")) {
                    match = (node->properties.at("FunctionName") == query);
                }
                if (!match && node->title.rfind("Call ", 0) == 0) {
                    match = (node->title.substr(5) == query);
                }
                if (node->nodeType == "function_call" && match) {
                    state->FindResults.push_back({ graphName, node->id, node->title, "Function Call" });
                }
            }
        }
    };

    if (state->BlueprintGraph) {
        searchGraph("EventGraph", state->BlueprintGraph);
    }
    if (state->ConstructionGraph) {
        searchGraph("ConstructionScript", state->ConstructionGraph);
    }
    if (state->CurrentBlueprint) {
        for (const auto& f : state->CurrentBlueprint->Functions) {
            searchGraph(f.Name, state->FunctionGraphs[f.Name]);
        }
    }

    // Update bottom results panel tab
    if (state->FindResultsContainer) {
        state->FindResultsContainer->setContent(BlueprintEditorPanel::BuildFindResultsPanel(state));
    }
    if (auto tv = state->BottomResultsTabView.lock()) {
        tv->activeTab(1); // Select "Find Results" tab
    }
}

// ============================================================================
// Add Variable Dialog Helper
// ============================================================================
static void ShowAddVariableDialog(std::shared_ptr<BlueprintEditorPanel::State> state) {
    using namespace Engivix::UI;
    auto namePtr = std::make_shared<std::string>("NewVar");
    auto typePtr = std::make_shared<std::string>("Float");
    Ref<SFormDialog> dialog;
    SAssignNew(dialog, SFormDialog);
    dialog->construct();
    dialog->title("Add Variable").size({340, 230});
    auto name = SNew(SEditableText).text("NewVar").onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
    auto type = SNew(SComboBox);
    type->addItem("Float"); type->addItem("Int"); type->addItem("Bool"); type->addItem("String"); type->addItem("Vector3"); type->addItem("Component"); type->addItem("Actor"); type->addItem("Asset");
    type->selectIndex(0);
    type->onSelectionChanged([typePtr](int, const FComboBoxItem& i){ *typePtr = i.label; });
    dialog->addInputSection("Name:", name);
    dialog->addInputSection("Type:", type);
    WeakRef<SFormDialog> weakDialog = dialog;
    dialog->addAction("Cancel", [weakDialog]() {
        if (auto d = weakDialog.lock()) d->close(false);
    });
    dialog->addAction("Add", [weakDialog, weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), namePtr, typePtr]() {
        auto state = weakState.lock();
        if (state && state->CurrentBlueprint) {
            BlueprintVariable v;
            v.Name = namePtr->empty() ? "NewVar" : *namePtr;
            if (*typePtr == "Float") v.Type = BlueprintVariableType::Float;
            else if (*typePtr == "Int") v.Type = BlueprintVariableType::Int;
            else if (*typePtr == "Bool") v.Type = BlueprintVariableType::Bool;
            else if (*typePtr == "String") v.Type = BlueprintVariableType::String;
            else if (*typePtr == "Vector3") v.Type = BlueprintVariableType::Vector3;
            else if (*typePtr == "Component") v.Type = BlueprintVariableType::Component;
            else if (*typePtr == "Actor") v.Type = BlueprintVariableType::Actor;
            else v.Type = BlueprintVariableType::Asset;
            state->CurrentBlueprint->Variables.push_back(v);

            // Refresh variables panel immediately
            if (state->VariablesContainer) {
                state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
            }
        }
        if (auto d = weakDialog.lock()) d->close(true);
    });
    dialog->show();
}

// ============================================================================
// Add Local Variable Dialog Helper
// ============================================================================
static void ShowAddLocalVariableDialog(std::shared_ptr<BlueprintEditorPanel::State> state, const std::string& funcName) {
    using namespace Engivix::UI;
    auto namePtr = std::make_shared<std::string>("NewLocalVar");
    auto typePtr = std::make_shared<std::string>("Float");
    Ref<SFormDialog> dialog;
    SAssignNew(dialog, SFormDialog);
    dialog->construct();
    dialog->title("Add Local Variable").size({340, 230});
    auto name = SNew(SEditableText).text("NewLocalVar").onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
    auto type = SNew(SComboBox);
    type->addItem("Float"); type->addItem("Int"); type->addItem("Bool"); type->addItem("String"); type->addItem("Vector3"); type->addItem("Component"); type->addItem("Actor"); type->addItem("Asset");
    type->selectIndex(0);
    type->onSelectionChanged([typePtr](int, const FComboBoxItem& i){ *typePtr = i.label; });
    dialog->addInputSection("Name:", name);
    dialog->addInputSection("Type:", type);
    WeakRef<SFormDialog> weakDialog = dialog;
    dialog->addAction("Cancel", [weakDialog]() {
        if (auto d = weakDialog.lock()) d->close(false);
    });
    dialog->addAction("Add", [weakDialog, weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), funcName, namePtr, typePtr]() {
        auto state = weakState.lock();
        if (state && state->CurrentBlueprint) {
            for (auto& f : state->CurrentBlueprint->Functions) {
                if (f.Name == funcName) {
                    BlueprintVariable v;
                    v.Name = namePtr->empty() ? "NewLocalVar" : *namePtr;
                    if (*typePtr == "Float") v.Type = BlueprintVariableType::Float;
                    else if (*typePtr == "Int") v.Type = BlueprintVariableType::Int;
                    else if (*typePtr == "Bool") v.Type = BlueprintVariableType::Bool;
                    else if (*typePtr == "String") v.Type = BlueprintVariableType::String;
                    else if (*typePtr == "Vector3") v.Type = BlueprintVariableType::Vector3;
                    else if (*typePtr == "Component") v.Type = BlueprintVariableType::Component;
                    else if (*typePtr == "Actor") v.Type = BlueprintVariableType::Actor;
                    else v.Type = BlueprintVariableType::Asset;
                    f.LocalVariables.push_back(v);
                    break;
                }
            }

            // Refresh variables panel immediately
            if (state->VariablesContainer) {
                state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
            }
        }
        if (auto d = weakDialog.lock()) d->close(true);
    });
    dialog->show();
}

// ============================================================================
// Add Function Dialog Helper
// ============================================================================
static void ShowAddFunctionDialog(std::shared_ptr<BlueprintEditorPanel::State> state) {
    using namespace Engivix::UI;
    auto namePtr = std::make_shared<std::string>("NewFunction");
    Ref<SFormDialog> dialog;
    SAssignNew(dialog, SFormDialog);
    dialog->construct();
    dialog->title("Add Function").size({300, 130});
    auto name = SNew(SEditableText).text("NewFunction").onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
    dialog->addInputSection("Name:", name);
    WeakRef<SFormDialog> weakDialog = dialog;
    dialog->addAction("Cancel", [weakDialog]() {
        if (auto d = weakDialog.lock()) d->close(false);
    });
    dialog->addAction("Add", [weakDialog, weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), namePtr]() {
        auto state = weakState.lock();
        if (state && state->CurrentBlueprint) {
            BlueprintFunction f;
            f.Name = namePtr->empty() ? "NewFunction" : *namePtr;
            
            // Create graph with entry node
            state->FunctionGraphs[f.Name] = CreateRef<Engivix::UI::Graph>();
            auto entryNodeBuilder = BuildNodeGraph(state->FunctionGraphs[f.Name])
                .SpawnNode(f.Name, { 100.0f, 100.0f });
            entryNodeBuilder.getNode()->id = f.Name + "_entry";
            entryNodeBuilder.getNode()->withColor(glm::vec4(0.2f, 0.45f, 0.55f, 1.0f)); // Teal title bar
            entryNodeBuilder.Output("Then", PinType::Execution);
            
            state->CurrentBlueprint->Functions.push_back(f);
            
            // Automatically open/focus the new function in-place
            BlueprintEditorPanel::OpenFunctionTab(state, f.Name);
            if (state->VariablesContainer) {
                state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
            }
        }
        if (auto d = weakDialog.lock()) d->close(true);
    });
    dialog->show();
}

// ============================================================================
// Build My Blueprint Panel (sidebar)
// ============================================================================
Ref<Engivix::UI::SWidget> BlueprintEditorPanel::BuildMyBlueprintPanel(const std::shared_ptr<State>& state) {
    using namespace Engivix::UI;
    auto panel = SNew(SVerticalBox).spacing(6).p(6);

    // Header "My Blueprint"
    *panel << vSlot().autoHeight()[
        SNew(STextBlock).text("MY BLUEPRINT").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
    ];

    // Separator
    *panel << vSlot().autoHeight()[
        SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f)).heightOverride(1.0f)[SNew(SSpacer).height(1)]
    ];

    // Search Box
    auto searchBox = SNew(SEditableText)
        .placeholder("Search My Blueprint...")
        .text(state->MyBlueprintSearchQuery)
        .onTextChanged([state](const std::string& txt) {
            state->MyBlueprintSearchQuery = txt;
            if (state->VariablesContainer) {
                state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
            }
        });
    *panel << vSlot().autoHeight().p(0, 4, 0, 4)[searchBox];

    auto matchesQuery = [](const std::string& name, const std::string& query) {
        if (query.empty()) return true;
        auto it = std::search(
            name.begin(), name.end(),
            query.begin(), query.end(),
            [](char ch1, char ch2) { return std::tolower(ch1) == std::tolower(ch2); }
        );
        return (it != name.end());
    };

    // --- GRAPHS SECTION ---
    *panel << vSlot().autoHeight()[
        SNew(STextBlock).text("GRAPHS").bold().fontSize(9).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
    ];
    if (matchesQuery("EventGraph", state->MyBlueprintSearchQuery)) {
        auto eventGraphRow = SNew(SHorizontalBox).spacing(6).padding(8, 2);
        auto eventGraphIcon = SNew(SIcon).iconName("git-graph").size(11.0f).color(glm::vec4(0.7f, 0.7f, 0.72f, 1.0f));
        auto eventGraphLabel = SNew(STextBlock).text("EventGraph").fontSize(11).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f));
        *eventGraphRow << hSlot().autoWidth().vCenter()[eventGraphIcon];
        *eventGraphRow << hSlot().fill().vCenter()[eventGraphLabel];

        auto eventGraphBtn = SNew(SButton)
            [eventGraphRow]
            .color(glm::vec4(0, 0, 0, 0))
            .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
            .cornerRadius(3.0f)
            .padding(FMargin(0))
            .onClicked([state]() {
                state->SelectedVariableName.clear();
                state->SelectedFunctionName.clear();
                state->SelectedNode.reset();
                if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                if (auto tv = state->TabView.lock()) {
                    tv->activeTab(0); // Focus Event Graph (Tab 0)
                }
            });
        *panel << vSlot().autoHeight()[eventGraphBtn];
    }

    // --- FUNCTIONS SECTION ---
    auto functionsHeader = SNew(SHorizontalBox).spacing(8);
    *functionsHeader << hSlot().fill().vCenter()[
        SNew(STextBlock).text("FUNCTIONS").bold().fontSize(9).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
    ];
    auto addFuncBtn = SNew(SButton).text("+").padding(4, 1).onClicked([state]() {
        ShowAddFunctionDialog(state);
    });
    *functionsHeader << hSlot().autoWidth().vCenter()[addFuncBtn];
    *panel << vSlot().autoHeight()[functionsHeader];

    // ConstructionScript Row
    if (matchesQuery("ConstructionScript", state->MyBlueprintSearchQuery)) {
        auto constScriptRow = SNew(SHorizontalBox).spacing(6).padding(8, 2);
        auto constScriptIcon = SNew(SIcon).iconName("hammer").size(11.0f).color(glm::vec4(0.55f, 0.35f, 0.65f, 1.0f));
        auto constScriptLabel = SNew(STextBlock).text("ConstructionScript").fontSize(11).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f));
        *constScriptRow << hSlot().autoWidth().vCenter()[constScriptIcon];
        *constScriptRow << hSlot().fill().vCenter()[constScriptLabel];

        auto constScriptBtn = SNew(SButton)
            [constScriptRow]
            .color(glm::vec4(0, 0, 0, 0))
            .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
            .cornerRadius(3.0f)
            .padding(FMargin(0))
            .onClicked([state]() {
                state->SelectedVariableName.clear();
                state->SelectedFunctionName.clear();
                state->SelectedNode.reset();
                if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                if (auto tv = state->TabView.lock()) {
                    tv->activeTab(1); // Focus Construction Script
                }
            });
        *panel << vSlot().autoHeight()[constScriptBtn];
    }

    // Custom Functions List
    if (state && state->CurrentBlueprint) {
        for (auto& func : state->CurrentBlueprint->Functions) {
            if (!matchesQuery(func.Name, state->MyBlueprintSearchQuery)) continue;
            auto funcRow = SNew(SHorizontalBox).spacing(6).padding(8, 2);
            auto funcIcon = SNew(SIcon).iconName("git-commit").size(11.0f).color(glm::vec4(0.2f, 0.7f, 0.6f, 1.0f));
            auto funcLabel = SNew(STextBlock).text(func.Name).fontSize(11).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f));
            *funcRow << hSlot().autoWidth().vCenter()[funcIcon];
            *funcRow << hSlot().fill().vCenter()[funcLabel];

            auto funcBtn = SNew(SButton)
                [funcRow]
                .color(glm::vec4(0, 0, 0, 0))
                .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
                .cornerRadius(3.0f)
                .padding(FMargin(0))
                .onClicked([state, funcName = func.Name]() {
                    state->SelectedFunctionName = funcName;
                    state->SelectedVariableName.clear();
                    state->SelectedNode.reset();
                    if (state->PropertiesContainer) {
                        state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                    }
                    
                    static auto lastClickTime = std::chrono::steady_clock::now();
                    static std::string lastClickedFunc = "";
                    auto now = std::chrono::steady_clock::now();
                    auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastClickTime).count();
                    lastClickTime = now;
                    
                    if (diff < 300 && lastClickedFunc == funcName) {
                         // Double click: open function tab
                         BlueprintEditorPanel::OpenFunctionTab(state, funcName);
                    }
                    lastClickedFunc = funcName;
                })
                .onRightClicked([state, function = func]() {
                    glm::vec2 screenPos = Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition();
                    auto menuBox = SNew(SVerticalBox).spacing(4).padding(4);
                    
                    // A. Find References
                    *menuBox << vSlot().autoHeight()[
                        SNew(SButton).text("Find References").onClicked([state, funcName = function.Name]() {
                            PerformFindReferences(state, funcName, false);
                            Engivix::UI::PopupManager::get().dismissOpenPopups();
                        })
                    ];
                    
                    // B. Rename
                    *menuBox << vSlot().autoHeight()[
                        SNew(SButton).text("Rename").onClicked([weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), funcName = function.Name]() {
                            auto namePtr = std::make_shared<std::string>(funcName);
                            Ref<SFormDialog> dialog;
                            SAssignNew(dialog, SFormDialog);
                            dialog->construct();
                            dialog->title("Rename Function").size({300, 130});
                            auto name = SNew(SEditableText).text(funcName).onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
                            dialog->addInputSection("New Name:", name);
                            WeakRef<SFormDialog> weakDialog = dialog;
                            dialog->addAction("Cancel", [weakDialog]() {
                                if (auto d = weakDialog.lock()) d->close(false);
                            });
                            dialog->addAction("Rename", [weakDialog, weakState, oldName = funcName, namePtr]() {
                                std::string newName = *namePtr;
                                auto state = weakState.lock();
                                if (state && !newName.empty() && newName != oldName) {
                                    BlueprintEditorPanel::ExecuteRenameFunction(state, oldName, newName);
                                }
                                if (auto d = weakDialog.lock()) d->close(true);
                            });
                            dialog->show();
                            Engivix::UI::PopupManager::get().dismissOpenPopups();
                        })
                    ];
                    
                    // C. Delete
                    *menuBox << vSlot().autoHeight()[
                        SNew(SButton).text("Delete").onClicked([state, function]() {
                            BlueprintEditorPanel::ExecuteDeleteFunction(state, function);
                            Engivix::UI::PopupManager::get().dismissOpenPopups();
                        })
                    ];
                    
                    auto popupBorder = SNew(SBorder)
                        .backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f))
                        .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 1.0f))
                        .borderThickness(1.0f)
                        .cornerRadius(4.0f)
                        .padding(4)
                        [menuBox];
                        
                    auto popup = SNew(Engivix::UI::SPopup)[popupBorder];
                    popup->show(screenPos);
                    Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
                });
            *panel << vSlot().autoHeight()[funcBtn];
        }
    }

    // --- VARIABLES SECTION ---
    auto variablesHeader = SNew(SHorizontalBox).spacing(8);
    *variablesHeader << hSlot().fill().vCenter()[
        SNew(STextBlock).text("VARIABLES").bold().fontSize(9).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
    ];
    auto addVarBtn = SNew(SButton).text("+").padding(4, 1).onClicked([state]() {
        ShowAddVariableDialog(state);
    });
    *variablesHeader << hSlot().autoWidth().vCenter()[addVarBtn];
    *panel << vSlot().autoHeight()[variablesHeader];

    // Variables list
    if (state && state->CurrentBlueprint) {
        for (auto& v : state->CurrentBlueprint->Variables) {
            if (!matchesQuery(v.Name, state->MyBlueprintSearchQuery)) continue;
            glm::vec4 typeColor = {0.3f, 0.7f, 0.3f, 1.0f};
            BPVariant defaultVal = 0.0f;
            switch (v.Type) {
                case BlueprintVariableType::Float: typeColor = {0.65f, 0.9f, 0.2f, 1.0f}; defaultVal = 0.0f; break;
                case BlueprintVariableType::Int: typeColor = {0.1f, 0.8f, 0.6f, 1.0f}; defaultVal = 0; break;
                case BlueprintVariableType::Bool: typeColor = {0.9f, 0.1f, 0.1f, 1.0f}; defaultVal = false; break;
                case BlueprintVariableType::String: typeColor = {1.0f, 0.0f, 1.0f, 1.0f}; defaultVal = std::string(""); break;
                case BlueprintVariableType::Vector3: typeColor = {1.0f, 0.8f, 0.1f, 1.0f}; defaultVal = 0.0f; break;
                case BlueprintVariableType::Component: typeColor = {0.2f, 0.65f, 0.95f, 1.0f}; defaultVal = 0.0f; break;
            }
            std::string displayName = v.Name;
            if (state->FiberContext && state->DebugIR) {
                BPVariant val = BlueprintFiberVM::GetVariable(*state->FiberContext, *state->DebugIR, std::to_string((uint64_t)v.Id), defaultVal);
                displayName += " = " + BPVariantToDisplayString(val);
            }
            
            auto varRow = SNew(SHorizontalBox).spacing(6).padding(8, 2);
            auto varIcon = SNew(SIcon).iconName("circle-filled").size(8.0f).color(typeColor);
            auto varLabel = SNew(STextBlock).text(displayName).fontSize(11).color(glm::vec4(0.8f, 0.8f, 0.9f, 1.0f));
            *varRow << hSlot().autoWidth().vCenter()[varIcon];
            *varRow << hSlot().fill().vCenter()[varLabel];
            
            auto varBtn = SNew(SButton)
                [varRow]
                .color(glm::vec4(0, 0, 0, 0))
                .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
                .cornerRadius(3.0f)
                .padding(FMargin(0))
                .onClicked([state, varId = v.Id]() {
                    state->SelectedVariableName = std::to_string((uint64_t)varId);
                    state->SelectedFunctionName.clear();
                    state->SelectedNode.reset();
                    if (state->PropertiesContainer) {
                        state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                    }
                })
                .onDragDetected([state, varId = v.Id, varName = v.Name, typeColor](const Engivix::UI::FDragDropEvent& event) {
                    auto op = std::make_shared<Engivix::UI::FDragDropOperation>();
                    op->setTag("BlueprintVariable");
                    op->setPayload(std::to_string((uint64_t)varId));
                    
                    auto preview = SNew(SBorder)
                        .padding(10, 6)
                        .backgroundColor(glm::vec4(0.11f, 0.11f, 0.13f, 0.95f))
                        .borderColor(glm::vec4(0.25f, 0.25f, 0.27f, 1.0f))
                        .borderThickness(1.0f)
                        .cornerRadius(4.0f)
                        [
                            SNew(SHorizontalBox)
                            + hSlot().autoWidth().vCenter()[
                                SNew(SIcon).iconName("circle-filled").size(10.0f).color(typeColor)
                            ]
                            + hSlot().autoWidth().vCenter().p(8, 0, 0, 0)[
                                SNew(STextBlock).text("Variable: " + varName).fontSize(12).bold().color(glm::vec4(0.9f, 0.9f, 0.92f, 1.0f))
                            ]
                            + hSlot().autoWidth().vCenter().p(12, 0, 0, 0)[
                                SNew(STextBlock).text("(Release to Get/Set)").fontSize(10).color(glm::vec4(0.5f, 0.5f, 0.52f, 1.0f))
                            ]
                        ];
                    op->setVisualPreview(preview);
                    return op;
                })
                .onRightClicked([state, variable = v]() {
                    glm::vec2 screenPos = Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition();
                    auto menuBox = SNew(SVerticalBox).spacing(4).padding(4);
                    
                    // A. Find References
                    *menuBox << vSlot().autoHeight()[
                        SNew(SButton).text("Find References").onClicked([state, varName = variable.Name]() {
                            PerformFindReferences(state, varName, true);
                            Engivix::UI::PopupManager::get().dismissOpenPopups();
                        })
                    ];
                    
                    // B. Rename
                    if (variable.Type != BlueprintVariableType::Component) {
                        *menuBox << vSlot().autoHeight()[
                            SNew(SButton).text("Rename").onClicked([weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), varName = variable.Name]() {
                                auto namePtr = std::make_shared<std::string>(varName);
                                Ref<SFormDialog> dialog;
                                SAssignNew(dialog, SFormDialog);
                                dialog->construct();
                                dialog->title("Rename Variable").size({300, 130});
                                auto name = SNew(SEditableText).text(varName).onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
                                dialog->addInputSection("New Name:", name);
                                WeakRef<SFormDialog> weakDialog = dialog;
                                dialog->addAction("Cancel", [weakDialog]() {
                                    if (auto d = weakDialog.lock()) d->close(false);
                                });
                                dialog->addAction("Rename", [weakDialog, weakState, oldName = varName, namePtr]() {
                                    std::string newName = *namePtr;
                                    auto state = weakState.lock();
                                    if (state && !newName.empty() && newName != oldName) {
                                        auto cmd = std::make_shared<RenameVariableCommand>(state, oldName, newName);
                                        Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
                                    }
                                    if (auto d = weakDialog.lock()) d->close(true);
                                });
                                dialog->show();
                                Engivix::UI::PopupManager::get().dismissOpenPopups();
                            })
                        ];
                    }
                    
                    // C. Delete
                    if (variable.Type != BlueprintVariableType::Component) {
                        *menuBox << vSlot().autoHeight()[
                            SNew(SButton).text("Delete").onClicked([state, variable]() {
                                auto cmd = std::make_shared<DeleteVariableCommand>(state, variable);
                                Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
                                Engivix::UI::PopupManager::get().dismissOpenPopups();
                            })
                        ];
                    }
                    auto popupBorder = SNew(SBorder)
                        .backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f))
                        .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 1.0f))
                        .borderThickness(1.0f)
                        .cornerRadius(4.0f)
                        .padding(4)
                        [menuBox];
                        
                    auto popup = SNew(Engivix::UI::SPopup)[popupBorder];
                    popup->show(screenPos);
                    Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
                });
            *panel << vSlot().autoHeight()[varBtn];
        }
    }

    // --- LOCAL VARIABLES SECTION ---
    if (state && state->CurrentBlueprint && !state->SelectedFunctionName.empty()) {
        std::string activeFunc = state->SelectedFunctionName;
        for (auto& f : state->CurrentBlueprint->Functions) {
            if (f.Name == activeFunc) {
                *panel << vSlot().autoHeight()[
                    SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f)).heightOverride(1.0f)[SNew(SSpacer).height(1)]
                ];
                
                auto localVariablesHeader = SNew(SHorizontalBox).spacing(8).padding(8, 4);
                *localVariablesHeader << hSlot().fill().vCenter()[
                    SNew(STextBlock).text("LOCAL VARIABLES (" + activeFunc + ")").bold().fontSize(9).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
                ];
                auto addLocalVarBtn = SNew(SButton).text("+").padding(4, 1).onClicked([state, activeFunc]() {
                    ShowAddLocalVariableDialog(state, activeFunc);
                });
                *localVariablesHeader << hSlot().autoWidth().vCenter()[addLocalVarBtn];
                *panel << vSlot().autoHeight()[localVariablesHeader];

                for (auto& lv : f.LocalVariables) {
                    if (!matchesQuery(lv.Name, state->MyBlueprintSearchQuery)) continue;
                    glm::vec4 typeColor = {0.3f, 0.7f, 0.3f, 1.0f};
                    BPVariant defaultVal = 0.0f;
                    switch (lv.Type) {
                        case BlueprintVariableType::Float: typeColor = {0.65f, 0.9f, 0.2f, 1.0f}; defaultVal = 0.0f; break;
                        case BlueprintVariableType::Int: typeColor = {0.1f, 0.8f, 0.6f, 1.0f}; defaultVal = 0; break;
                        case BlueprintVariableType::Bool: typeColor = {0.9f, 0.1f, 0.1f, 1.0f}; defaultVal = false; break;
                        case BlueprintVariableType::String: typeColor = {1.0f, 0.0f, 1.0f, 1.0f}; defaultVal = std::string(""); break;
                        case BlueprintVariableType::Vector3: typeColor = {1.0f, 0.8f, 0.1f, 1.0f}; defaultVal = 0.0f; break;
                    }
                    std::string displayName = lv.Name;
                    if (state->FiberContext && state->DebugIR) {
                        BPVariant val = defaultVal;
                        auto fnIt = state->DebugIR->Functions.find(activeFunc);
                        if (fnIt != state->DebugIR->Functions.end()) {
                            auto slotIt = fnIt->second.LocalVarSlots.find(lv.Name);
                            if (slotIt != fnIt->second.LocalVarSlots.end()) {
                                uint16_t s = slotIt->second;
                                if (!state->FiberContext->CallStack.empty() &&
                                    state->FiberContext->CallStack.back().FunctionName == activeFunc &&
                                    s < state->FiberContext->LocalVarSlots.size()) {
                                    val = state->FiberContext->LocalVarSlots[s];
                                } else if (s < fnIt->second.DefaultLocalValues.size()) {
                                    val = fnIt->second.DefaultLocalValues[s];
                                }
                            }
                        }
                        displayName += " = " + BPVariantToDisplayString(val);
                    }

                    auto lvRow = SNew(SHorizontalBox).spacing(6).padding(8, 2);
                    auto lvIcon = SNew(SIcon).iconName("circle-filled").size(8.0f).color(typeColor);
                    auto lvLabel = SNew(STextBlock).text(displayName).fontSize(11).color(glm::vec4(0.8f, 0.8f, 0.9f, 1.0f));
                    *lvRow << hSlot().autoWidth().vCenter()[lvIcon];
                    *lvRow << hSlot().fill().vCenter()[lvLabel];

                    auto lvBtn = SNew(SButton)
                        [lvRow]
                        .color(glm::vec4(0, 0, 0, 0))
                        .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
                        .cornerRadius(3.0f)
                        .padding(FMargin(0))
                        .onClicked([state, varId = lv.Id]() {
                            state->SelectedLocalVariableName = std::to_string((uint64_t)varId);
                            state->SelectedVariableName.clear();
                            state->SelectedNode.reset();
                            if (state->PropertiesContainer) {
                                state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                            }
                        })
                        .onDragDetected([state, varId = lv.Id, varName = lv.Name, typeColor](const Engivix::UI::FDragDropEvent& event) {
                            auto op = std::make_shared<Engivix::UI::FDragDropOperation>();
                            op->setTag("BlueprintLocalVariable");
                            op->setPayload(std::to_string((uint64_t)varId));

                            auto preview = SNew(SBorder)
                                .padding(10, 6)
                                .backgroundColor(glm::vec4(0.11f, 0.11f, 0.13f, 0.95f))
                                .borderColor(glm::vec4(0.25f, 0.25f, 0.27f, 1.0f))
                                .borderThickness(1.0f)
                                .cornerRadius(4.0f)
                                [
                                    SNew(SHorizontalBox)
                                    + hSlot().autoWidth().vCenter()[
                                        SNew(SIcon).iconName("circle-filled").size(10.0f).color(typeColor)
                                    ]
                                    + hSlot().autoWidth().vCenter().p(8, 0, 0, 0)[
                                        SNew(STextBlock).text("Local Var: " + varName).fontSize(12).bold().color(glm::vec4(0.9f, 0.9f, 0.92f, 1.0f))
                                    ]
                                    + hSlot().autoWidth().vCenter().p(12, 0, 0, 0)[
                                        SNew(STextBlock).text("(Release to Get/Set)").fontSize(10).color(glm::vec4(0.5f, 0.5f, 0.52f, 1.0f))
                                    ]
                                ];
                            op->setVisualPreview(preview);
                            return op;
                        })
                        .onRightClicked([state, activeFunc, variable = lv]() {
                            glm::vec2 screenPos = Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition();
                            auto menuBox = SNew(SVerticalBox).spacing(4).padding(4);

                            // A. Find References
                            *menuBox << vSlot().autoHeight()[
                                SNew(SButton).text("Find References").onClicked([state, varName = variable.Name]() {
                                    PerformFindReferences(state, varName, true);
                                    Engivix::UI::PopupManager::get().dismissOpenPopups();
                                })
                            ];

                            // B. Rename
                            *menuBox << vSlot().autoHeight()[
                                SNew(SButton).text("Rename").onClicked([weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), activeFunc, varName = variable.Name]() {
                                    auto namePtr = std::make_shared<std::string>(varName);
                                    Ref<SFormDialog> dialog;
                                    SAssignNew(dialog, SFormDialog);
                                    dialog->construct();
                                    dialog->title("Rename Local Variable").size({300, 130});
                                    auto name = SNew(SEditableText).text(varName).onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
                                    dialog->addInputSection("New Name:", name);
                                    WeakRef<SFormDialog> weakDialog = dialog;
                                    dialog->addAction("Cancel", [weakDialog]() {
                                        if (auto d = weakDialog.lock()) d->close(false);
                                    });
                                    dialog->addAction("Rename", [weakDialog, weakState, activeFunc, oldName = varName, namePtr]() {
                                        std::string newName = *namePtr;
                                        auto state = weakState.lock();
                                        if (state && !newName.empty() && newName != oldName) {
                                            auto cmd = std::make_shared<RenameLocalVariableCommand>(state, activeFunc, oldName, newName);
                                            Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
                                        }
                                        if (auto d = weakDialog.lock()) d->close(true);
                                    });
                                    dialog->show();
                                    Engivix::UI::PopupManager::get().dismissOpenPopups();
                                })
                            ];

                            // C. Delete
                            *menuBox << vSlot().autoHeight()[
                                SNew(SButton).text("Delete").onClicked([state, activeFunc, variable]() {
                                    auto cmd = std::make_shared<DeleteLocalVariableCommand>(state, activeFunc, variable);
                                    Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
                                    Engivix::UI::PopupManager::get().dismissOpenPopups();
                                })
                            ];

                            auto popupBorder = SNew(SBorder)
                                .backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f))
                                .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 1.0f))
                                .borderThickness(1.0f)
                                .cornerRadius(4.0f)
                                .padding(4)
                                [menuBox];

                            auto popup = SNew(Engivix::UI::SPopup)[popupBorder];
                            popup->show(screenPos);
                            Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
                        });
                    *panel << vSlot().autoHeight()[lvBtn];
                }
                break;
            }
        }
    }

    // --- BREAKPOINTS SECTION ---
    std::vector<Ref<Engivix::UI::GraphNode>> bpNodes;
    if (state->BlueprintGraph) {
        for (const auto& node : state->BlueprintGraph->getNodes()) {
            if (node && node->hasBreakpoint) bpNodes.push_back(node);
        }
    }
    if (state->ConstructionGraph) {
        for (const auto& node : state->ConstructionGraph->getNodes()) {
            if (node && node->hasBreakpoint) bpNodes.push_back(node);
        }
    }
    if (state->CurrentBlueprint) {
        for (auto& f : state->CurrentBlueprint->Functions) {
            if (state->FunctionGraphs[f.Name]) {
                for (const auto& node : state->FunctionGraphs[f.Name]->getNodes()) {
                    if (node && node->hasBreakpoint) bpNodes.push_back(node);
                }
            }
        }
    }
    
    if (!bpNodes.empty()) {
        *panel << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f)).heightOverride(1.0f)[SNew(SSpacer).height(1)]
        ];
        *panel << vSlot().autoHeight()[
            SNew(STextBlock).text("BREAKPOINTS").bold().fontSize(9).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
        ];
        
        for (const auto& node : bpNodes) {
            auto row = SNew(SHorizontalBox).spacing(6).padding(8, 2);
            *row << hSlot().autoWidth().vCenter()[
                SNew(SIcon).iconName("circle-filled").size(8.0f).color(glm::vec4(0.9f, 0.1f, 0.1f, 1.0f))
            ];
            *row << hSlot().fill().vCenter()[
                SNew(STextBlock).text(node->title).fontSize(11).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
            ];
            
            auto btn = SNew(SButton)
                [row]
                .color(glm::vec4(0, 0, 0, 0))
                .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
                .cornerRadius(3.0f)
                .padding(FMargin(0))
                .onClicked([state, nodeId = node->id]() {
                    if (auto tv = state->TabView.lock()) {
                        if (state->BlueprintGraph && state->BlueprintGraph->findNodeById(nodeId)) {
                            tv->activeTab(0);
                        } else if (state->ConstructionGraph && state->ConstructionGraph->findNodeById(nodeId)) {
                            tv->activeTab(1);
                        } else if (state->CurrentBlueprint) {
                            for (size_t i = 0; i < state->CurrentBlueprint->Functions.size(); ++i) {
                                auto& f = state->CurrentBlueprint->Functions[i];
                                if (state->FunctionGraphs[f.Name] && state->FunctionGraphs[f.Name]->findNodeById(nodeId)) {
                                    BlueprintEditorPanel::OpenFunctionTab(state, f.Name);
                                    break;
                                }
                            }
                        }
                    }
                    if (auto pGraphPanel = state->GraphPanel.lock()) {
                        for (auto& nw : pGraphPanel->getNodeWidgets()) {
                            if (nw->getNode() && nw->getNode()->id == nodeId) {
                                pGraphPanel->selectNode(nw, false);
                                glm::vec2 size = pGraphPanel->getAllottedGeometry().size();
                                if (size.x > 1.0f && size.y > 1.0f) {
                                    float zoom = pGraphPanel->getZoom();
                                    glm::vec2 panOffset = (size / (2.0f * zoom)) - nw->getNode()->position;
                                    pGraphPanel->setPanOffset(panOffset);
                                }
                                break;
                            }
                        }
                    }
                });
            *panel << vSlot().autoHeight()[btn];
        }
    }

    // --- CALL STACK SECTION ---
    if (state->FiberContext && (state->FiberContext->IsExecuting || state->FiberContext->IsPaused)) {
        const auto& stack = state->FiberContext->CallStack;
        
        *panel << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f)).heightOverride(1.0f)[SNew(SSpacer).height(1)]
        ];
        *panel << vSlot().autoHeight()[
            SNew(STextBlock).text("CALL STACK").bold().fontSize(9).color(glm::vec4(0.08f, 0.90f, 0.08f, 1.0f))
        ];
        
        std::string pausedNodeTitle = "";
        std::string pausedNodeId = "";
        if (state->DebugIR) {
            uint32_t nodeIdx = (state->FiberContext->PausedNodeIdx != kInvalidIRIndex)
                ? state->FiberContext->PausedNodeIdx
                : state->FiberContext->ActiveNodeIdx;
            if (const auto* pNode = state->DebugIR->GetNode(nodeIdx)) {
                pausedNodeTitle = pNode->Title;
                pausedNodeId = pNode->OriginalNodeId;
            }
        }
        if (pausedNodeTitle.empty() && !pausedNodeId.empty() && state->BlueprintGraph) {
            if (auto pNode = state->BlueprintGraph->findNodeById(pausedNodeId)) pausedNodeTitle = pNode->title;
        }
        
        if (!pausedNodeId.empty()) {
            auto row = SNew(SHorizontalBox).spacing(6).padding(8, 2);
            *row << hSlot().autoWidth().vCenter()[
                SNew(SIcon).iconName("play").size(10.0f).color(glm::vec4(0.08f, 0.90f, 0.08f, 1.0f))
            ];
            *row << hSlot().fill().vCenter()[
                SNew(STextBlock).text("-> " + (pausedNodeTitle.empty() ? pausedNodeId : pausedNodeTitle)).fontSize(11).bold().color(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f))
            ];
            
            auto btn = SNew(SButton)
                [row]
                .color(glm::vec4(0, 0, 0, 0))
                .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
                .cornerRadius(3.0f)
                .padding(FMargin(0))
                .onClicked([state, pausedNodeId]() {
                    if (auto tv = state->TabView.lock()) {
                        if (state->BlueprintGraph && state->BlueprintGraph->findNodeById(pausedNodeId)) {
                            tv->activeTab(0);
                        } else if (state->ConstructionGraph && state->ConstructionGraph->findNodeById(pausedNodeId)) {
                            tv->activeTab(1);
                        } else if (state->CurrentBlueprint) {
                            for (size_t i = 0; i < state->CurrentBlueprint->Functions.size(); ++i) {
                                auto& f = state->CurrentBlueprint->Functions[i];
                                if (state->FunctionGraphs[f.Name] && state->FunctionGraphs[f.Name]->findNodeById(pausedNodeId)) {
                                    BlueprintEditorPanel::OpenFunctionTab(state, f.Name);
                                    break;
                                }
                            }
                        }
                    }
                    if (auto pGraphPanel = state->GraphPanel.lock()) {
                        for (auto& nw : pGraphPanel->getNodeWidgets()) {
                            if (nw->getNode() && nw->getNode()->id == pausedNodeId) {
                                pGraphPanel->selectNode(nw, false);
                                glm::vec2 size = pGraphPanel->getAllottedGeometry().size();
                                if (size.x > 1.0f && size.y > 1.0f) {
                                    float zoom = pGraphPanel->getZoom();
                                    glm::vec2 panOffset = (size / (2.0f * zoom)) - nw->getNode()->position;
                                    pGraphPanel->setPanOffset(panOffset);
                                }
                                break;
                            }
                        }
                    }
                });
            *panel << vSlot().autoHeight()[btn];
        }
        
        for (int i = (int)stack.size() - 1; i >= 0; --i) {
            auto& frame = stack[i];
            auto row = SNew(SHorizontalBox).spacing(6).padding(8, 2);
            *row << hSlot().autoWidth().vCenter()[
                SNew(SIcon).iconName("git-commit").size(9.0f).color(glm::vec4(0.2f, 0.7f, 0.6f, 1.0f))
            ];
            *row << hSlot().fill().vCenter()[
                SNew(STextBlock).text(frame.FunctionName + "()").fontSize(11).color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))
            ];
            *panel << vSlot().autoHeight()[row];
        }
    }

    return SNew(SBorder)
        .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 1.0f))
        .borderColor(glm::vec4(0.18f, 0.18f, 0.20f, 1.0f))
        .borderThickness(1.0f)
        .cornerRadius(4.0f)
        [SNew(SScrollBox)[panel]];
}

    void BlueprintEditorPanel::ExecuteRenameVariable(std::shared_ptr<State> state, const std::string& oldName, const std::string& newName) {
        auto cmd = std::make_shared<RenameVariableCommand>(state, oldName, newName);
        Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
    }

    void BlueprintEditorPanel::ExecuteDeleteVariable(std::shared_ptr<State> state, const BlueprintVariable& var) {
        auto cmd = std::make_shared<DeleteVariableCommand>(state, var);
        Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
    }

    void BlueprintEditorPanel::ExecuteRenameLocalVariable(std::shared_ptr<State> state, const std::string& funcName, const std::string& oldName, const std::string& newName) {
        auto cmd = std::make_shared<RenameLocalVariableCommand>(state, funcName, oldName, newName);
        Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
    }

    void BlueprintEditorPanel::ExecuteDeleteLocalVariable(std::shared_ptr<State> state, const std::string& funcName, const BlueprintVariable& var) {
        auto cmd = std::make_shared<DeleteLocalVariableCommand>(state, funcName, var);
        Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
    }

    void BlueprintEditorPanel::ExecuteRenameFunction(std::shared_ptr<State> state, const std::string& oldName, const std::string& newName) {
        auto cmd = std::make_shared<RenameFunctionCommand>(state, oldName, newName);
        Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
    }

    void BlueprintEditorPanel::ExecuteDeleteFunction(std::shared_ptr<State> state, const BlueprintFunction& func) {
        auto cmd = std::make_shared<DeleteFunctionCommand>(state, func);
        Engivix::CommandHistory::ExecuteCommand(std::move(cmd));
    }

}

