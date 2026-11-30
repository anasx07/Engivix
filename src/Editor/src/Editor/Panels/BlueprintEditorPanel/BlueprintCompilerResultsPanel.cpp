#include "BlueprintEditorPanel.h"
#include <algorithm>
#include "Editor/UI/Widgets/EditorCommonWidgets.h"

#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/STabView.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"

#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"

namespace Engivix {

// ============================================================================
// Compiler Results Panel & Trigger Helpers
// ============================================================================
Ref<Engivix::UI::SWidget> BlueprintEditorPanel::BuildCompilerResultsPanel(const std::shared_ptr<State>& state) {
    using namespace Engivix::UI;
    auto panel = SNew(SVerticalBox).spacing(4).p(6);

    // Header
    auto header = SNew(SHorizontalBox).spacing(8);
    *header << hSlot().fill().vCenter()[
        SNew(STextBlock).text("COMPILER RESULTS").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
    ];
    
    int errors = 0;
    int warnings = 0;
    for (const auto& msg : state->CompileMessages) {
        if (msg.Severity == CompileMessage::Level::Error) errors++;
        else if (msg.Severity == CompileMessage::Level::Warning) warnings++;
    }
    
    std::string statusText = "Ready";
    glm::vec4 statusColor = {0.6f, 0.6f, 0.6f, 1.0f};
    if (!state->CompileMessages.empty()) {
        if (errors > 0) {
            statusText = "Failed - " + std::to_string(errors) + " Error(s), " + std::to_string(warnings) + " Warning(s)";
            statusColor = {0.9f, 0.1f, 0.1f, 1.0f};
        } else if (warnings > 0) {
            statusText = "Passed with Warnings - " + std::to_string(warnings) + " Warning(s)";
            statusColor = {0.9f, 0.5f, 0.0f, 1.0f};
        } else {
            statusText = "Passed";
            statusColor = {0.08f, 0.90f, 0.08f, 1.0f};
        }
    }
    
    *header << hSlot().autoWidth().vCenter()[
        SNew(STextBlock).text(statusText).bold().fontSize(11).color(statusColor)
    ];
    
    // Filter toggles
    *header << hSlot().fill().vCenter()[SNew(SSpacer)];
    
    auto errorsToggle = SNew(SButton).text("Errors").padding(4, 2)
        .backgroundColor(state->ShowCompilerErrors ? glm::vec4(0.3f, 0.1f, 0.1f, 1.0f) : glm::vec4(0.1f, 0.1f, 0.1f, 1.0f))
        .onClicked([state]() {
            state->ShowCompilerErrors = !state->ShowCompilerErrors;
            if (state->CompilerResultsTabContentWrapper) {
                state->CompilerResultsTabContentWrapper->setContent(BuildCompilerResultsPanel(state));
            }
        });
    *header << hSlot().autoWidth().vCenter()[errorsToggle];

    auto warningsToggle = SNew(SButton).text("Warnings").padding(4, 2)
        .backgroundColor(state->ShowCompilerWarnings ? glm::vec4(0.3f, 0.2f, 0.0f, 1.0f) : glm::vec4(0.1f, 0.1f, 0.1f, 1.0f))
        .onClicked([state]() {
            state->ShowCompilerWarnings = !state->ShowCompilerWarnings;
            if (state->CompilerResultsTabContentWrapper) {
                state->CompilerResultsTabContentWrapper->setContent(BuildCompilerResultsPanel(state));
            }
        });
    *header << hSlot().autoWidth().vCenter()[warningsToggle];

    auto infoToggle = SNew(SButton).text("Info").padding(4, 2)
        .backgroundColor(state->ShowCompilerInfos ? glm::vec4(0.1f, 0.3f, 0.1f, 1.0f) : glm::vec4(0.1f, 0.1f, 0.1f, 1.0f))
        .onClicked([state]() {
            state->ShowCompilerInfos = !state->ShowCompilerInfos;
            if (state->CompilerResultsTabContentWrapper) {
                state->CompilerResultsTabContentWrapper->setContent(BuildCompilerResultsPanel(state));
            }
        });
    *header << hSlot().autoWidth().vCenter()[infoToggle];
    
    *panel << vSlot().autoHeight()[header];

    // Separator
    *panel << vSlot().autoHeight()[
        SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f)).heightOverride(1.0f)[SNew(SSpacer).height(1)]
    ];

    auto listScroll = SNew(SScrollBox);
    auto listBox = SNew(SVerticalBox).spacing(2);
    
    if (state->CompileMessages.empty()) {
        *listBox << vSlot().autoHeight()[
            SNew(STextBlock).text("No compiler messages. Graph is clean.").fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)).italic()
        ];
    } else {
        for (const auto& msg : state->CompileMessages) {
            bool shouldShow = false;
            if (msg.Severity == CompileMessage::Level::Error && state->ShowCompilerErrors) shouldShow = true;
            else if (msg.Severity == CompileMessage::Level::Warning && state->ShowCompilerWarnings) shouldShow = true;
            else if (msg.Severity == CompileMessage::Level::Info && state->ShowCompilerInfos) shouldShow = true;
            
            if (!shouldShow) continue;

            glm::vec4 iconColor = {0.6f, 0.6f, 0.6f, 1.0f};
            std::string prefix = "[INFO] ";
            if (msg.Severity == CompileMessage::Level::Error) {
                iconColor = {0.9f, 0.1f, 0.1f, 1.0f};
                prefix = "[ERROR] ";
            } else if (msg.Severity == CompileMessage::Level::Warning) {
                iconColor = {0.9f, 0.5f, 0.0f, 1.0f};
                prefix = "[WARNING] ";
            }
            
            auto row = SNew(SHorizontalBox).spacing(6).padding(4, 2);
            *row << hSlot().autoWidth().vCenter()[
                SNew(STextBlock).text(prefix).bold().fontSize(10).color(iconColor)
            ];
            *row << hSlot().fill().vCenter()[
                SNew(STextBlock).text(msg.Message).fontSize(11).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
            ];
            
            if (!msg.NodeId.empty()) {
                *row << hSlot().autoWidth().vCenter()[
                    SNew(STextBlock).text("(Go to node)").fontSize(9).color(glm::vec4(0.3f, 0.6f, 0.9f, 0.8f))
                ];
            }
            
            auto btn = SNew(SButton)
                [row]
                .color(glm::vec4(0, 0, 0, 0))
                .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
                .cornerRadius(3.0f)
                .padding(FMargin(0))
                .onClicked([state, msg]() {
                    if (msg.NodeId.empty()) return;
                    
                    Engivix::UI::GraphNode* node = nullptr;
                    if (state->BlueprintGraph) {
                        node = state->BlueprintGraph->findNodeById(msg.NodeId);
                    }
                    if (!node && state->ConstructionGraph) {
                        node = state->ConstructionGraph->findNodeById(msg.NodeId);
                    }
                    if (!node && state->CurrentBlueprint) {
                        for (auto& f : state->CurrentBlueprint->Functions) {
                            auto it = state->FunctionGraphs.find(f.Name);
                            if (it != state->FunctionGraphs.end() && it->second) {
                                node = it->second->findNodeById(msg.NodeId);
                                if (node) break;
                            }
                        }
                    }
                    
                    if (node) {
                        if (auto tv = state->TabView.lock()) {
                            if (state->BlueprintGraph && state->BlueprintGraph->findNodeById(msg.NodeId)) {
                                tv->activeTab(0);
                            } else if (state->ConstructionGraph && state->ConstructionGraph->findNodeById(msg.NodeId)) {
                                tv->activeTab(1);
                            } else if (state->CurrentBlueprint) {
                                for (size_t i = 0; i < state->CurrentBlueprint->Functions.size(); ++i) {
                                    auto& f = state->CurrentBlueprint->Functions[i];
                                    auto itGraph = state->FunctionGraphs.find(f.Name);
                                    if (itGraph != state->FunctionGraphs.end() && itGraph->second && itGraph->second->findNodeById(msg.NodeId)) {
                                        BlueprintEditorPanel::OpenFunctionTab(state, f.Name);
                                        break;
                                    }
                                }
                            }
                        }
                        
                        if (auto pGraphPanel = state->GraphPanel.lock()) {
                            for (auto& nw : pGraphPanel->getNodeWidgets()) {
                                if (nw->getNode().get() == node) {
                                    pGraphPanel->selectNode(nw, false);
                                    glm::vec2 size = pGraphPanel->getAllottedGeometry().size();
                                    if (size.x > 1.0f && size.y > 1.0f) {
                                        float zoom = pGraphPanel->getZoom();
                                        glm::vec2 panOffset = (size / (2.0f * zoom)) - node->position;
                                        pGraphPanel->setPanOffset(panOffset);
                                    }
                                    break;
                                }
                            }
                        }
                    }
                });
            *listBox << vSlot().autoHeight()[btn];
        }
    }
    
    listScroll->setContent(listBox);
    *panel << vSlot().fill()[listScroll];

    return SNew(SBorder)
        .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 1.0f))
        .borderColor(glm::vec4(0.18f, 0.18f, 0.20f, 1.0f))
        .borderThickness(1.0f)
        .cornerRadius(4.0f)
        [panel];
}

void BlueprintEditorPanel::RunCompilation(const std::shared_ptr<State>& state) {
    if (!state) return;
    
    std::vector<CompileMessage> allMessages;
    
    if (state->BlueprintGraph) {
        auto msgs = BlueprintCompiler::Compile(state->BlueprintGraph);
        allMessages.insert(allMessages.end(), msgs.begin(), msgs.end());
    }
    
    if (state->ConstructionGraph) {
        auto msgs = BlueprintCompiler::Compile(state->ConstructionGraph);
        allMessages.insert(allMessages.end(), msgs.begin(), msgs.end());
    }
    
    if (state->CurrentBlueprint) {
        for (auto& f : state->CurrentBlueprint->Functions) {
            auto it = state->FunctionGraphs.find(f.Name);
            if (it != state->FunctionGraphs.end() && it->second) {
                auto msgs = BlueprintCompiler::Compile(it->second);
                allMessages.insert(allMessages.end(), msgs.begin(), msgs.end());
            }
        }
    }
    
    state->CompileMessages = allMessages;
    
    if (state->CompilerResultsTabContentWrapper) {
        state->CompilerResultsTabContentWrapper->setContent(BuildCompilerResultsPanel(state));
    }
    if (state->CompilerResultsContainer) {
        state->CompilerResultsContainer->setContent(BuildCompilerResultsPanel(state));
    }
    
    if (auto pGraphPanel = state->GraphPanel.lock()) {
        pGraphPanel->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        for (auto& nw : pGraphPanel->getNodeWidgets()) {
            nw->markDirty(Engivix::UI::ENodeDirtyFlags::Appearance);
            nw->refresh();
        }
    }
    if (auto pEventGraph = state->EventGraphPanel.lock()) {
        pEventGraph->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        for (auto& nw : pEventGraph->getNodeWidgets()) {
            nw->markDirty(Engivix::UI::ENodeDirtyFlags::Appearance);
            nw->refresh();
        }
    }
    if (auto pConstGraph = state->ConstructionGraphPanel.lock()) {
        pConstGraph->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        for (auto& nw : pConstGraph->getNodeWidgets()) {
            nw->markDirty(Engivix::UI::ENodeDirtyFlags::Appearance);
            nw->refresh();
        }
    }
}

Ref<Engivix::UI::SWidget> BlueprintEditorPanel::BuildFindResultsPanel(const std::shared_ptr<State>& state) {
    using namespace Engivix::UI;
    auto panel = SNew(SVerticalBox).spacing(4).p(6);

    // Header
    auto header = SNew(SHorizontalBox).spacing(8);
    std::string titleText = "FIND RESULTS";
    if (!state->LastSearchQuery.empty()) {
        titleText += " - " + std::to_string(state->FindResults.size()) + " match(es) found for '" + state->LastSearchQuery + "'";
    }
    *header << hSlot().fill().vCenter()[
        SNew(STextBlock).text(titleText).bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
    ];
    
    *panel << vSlot().autoHeight()[header];

    // Separator
    *panel << vSlot().autoHeight()[
        SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f)).heightOverride(1.0f)[SNew(SSpacer).height(1)]
    ];

    auto listScroll = SNew(SScrollBox);
    auto listBox = SNew(SVerticalBox).spacing(2);

    if (state->LastSearchQuery.empty()) {
        *listBox << vSlot().autoHeight()[
            SNew(STextBlock).text("No search performed. Right-click a variable or function in the sidebar and select 'Find References'.").fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)).italic()
        ];
    } else if (state->FindResults.empty()) {
        *listBox << vSlot().autoHeight()[
            SNew(STextBlock).text("No references found.").fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)).italic()
        ];
    } else {
        for (const auto& res : state->FindResults) {
            auto row = SNew(SHorizontalBox).spacing(6).padding(4, 2);
            *row << hSlot().autoWidth().vCenter()[
                SNew(STextBlock).text("[Search] ").bold().fontSize(10).color(glm::vec4(0.3f, 0.7f, 0.9f, 1.0f))
            ];
            
            std::string labelText = "[Graph: " + res.GraphName + "] Node: " + res.NodeTitle + " (" + res.MatchType + ")";
            *row << hSlot().fill().vCenter()[
                SNew(STextBlock).text(labelText).fontSize(11).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
            ];
            
            *row << hSlot().autoWidth().vCenter()[
                SNew(STextBlock).text("(Go to node)").fontSize(9).color(glm::vec4(0.3f, 0.6f, 0.9f, 0.8f))
            ];

            auto btn = SNew(SButton)
                [row]
                .color(glm::vec4(0, 0, 0, 0))
                .hovered(Set::Color(glm::vec4(0.18f, 0.18f, 0.20f, 0.4f)))
                .cornerRadius(3.0f)
                .padding(FMargin(0))
                .onClicked([state, res]() {
                    if (auto tv = state->TabView.lock()) {
                        if (res.GraphName == "EventGraph" || res.GraphName == "Event Graph" || res.GraphName == "BLUEPRINT" || res.GraphName == "EVENT GRAPH") {
                            tv->activeTab(0);
                        } else if (res.GraphName == "ConstructionScript" || res.GraphName == "Construction Script" || res.GraphName == "CONSTRUCTION SCRIPT") {
                            tv->activeTab(1);
                        } else {
                            BlueprintEditorPanel::OpenFunctionTab(state, res.GraphName);
                        }
                    }
                    
                    if (auto pGraphPanel = state->GraphPanel.lock()) {
                        for (auto& nw : pGraphPanel->getNodeWidgets()) {
                            if (nw->getNode() && nw->getNode()->id == res.NodeId) {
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
            *listBox << vSlot().autoHeight()[btn];
        }
    }

    listScroll->setContent(listBox);
    *panel << vSlot().fill()[listScroll];

    return SNew(SBorder)
        .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 1.0f))
        .borderColor(glm::vec4(0.18f, 0.18f, 0.20f, 1.0f))
        .borderThickness(1.0f)
        .cornerRadius(4.0f)
        [panel];
}

Ref<Engivix::UI::SWidget> BlueprintEditorPanel::BuildBottomResultsPanel(const std::shared_ptr<State>& state) {
    using namespace Engivix::UI;
    
    if (!state->CompilerResultsContainer) {
        state->CompilerResultsContainer = SNew(SBox);
    }
    state->CompilerResultsContainer->setContent(BuildCompilerResultsPanel(state));

    if (!state->FindResultsContainer) {
        state->FindResultsContainer = SNew(SBox);
    }
    state->FindResultsContainer->setContent(BuildFindResultsPanel(state));

    auto tabView = SNew(STabView).style(Theme::tabViewStyle());
    state->BottomResultsTabView = tabView.widget;

    tabView->addTab("Compiler Results", "terminal", state->CompilerResultsContainer);
    tabView->addTab("Find Results",     "search",   state->FindResultsContainer);

    return tabView.widget;
}

}
