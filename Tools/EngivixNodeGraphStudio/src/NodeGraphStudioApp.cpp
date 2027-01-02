#include "NodeGraphStudioApp.h"

#include <Engivix/Core/Log.h>
#include <Engivix/Renderer/NVRHI/NVRHIDeviceManager.h>

#include "EngivixUI/Editor/GraphNodes/Commands/GraphCommands.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphActionMenu.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphMinimap.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Renderer/UIBackend.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SToast.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Visual/SBadge.h"
#include "EngivixUI/Runtime/Widgets/Visual/SStatusBar.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace Engivix::Tools {

    using namespace Engivix::UI;

    namespace {
        Ref<SButton> Pill(const std::string& label, const glm::vec4& bg, std::function<void()> onClick) {
            return SNew(SButton).text(label).pill(bg).onClicked(std::move(onClick)).widget;
        }
    }

    NodeGraphStudioApp::NodeGraphStudioApp(int maxFrames, Engivix::CommandLineArgs args)
        : Engivix::Application(Engivix::EngineMode::Mode2D, args, false)
        , m_MaxFrames(maxFrames)
    {
        GetWindowManager().SetTitle("Engivix Node Graph Studio (Blueprints / Shader / Audio Flow) — Powered by EXUI");
        BuildUI();

        RegisterShortcut(KeyCode::Z, InputMod::Control, [this]() {
            Engivix::CommandHistory::Undo();
            if (m_GraphPanel) m_GraphPanel->syncNodeWidgets();
            RefreshInspector();
            RefreshStatusBar();
            if (m_ToastHost) m_ToastHost->info("Undo");
        });

        RegisterShortcut(KeyCode::Y, InputMod::Control, [this]() {
            Engivix::CommandHistory::Redo();
            if (m_GraphPanel) m_GraphPanel->syncNodeWidgets();
            RefreshInspector();
            RefreshStatusBar();
            if (m_ToastHost) m_ToastHost->info("Redo");
        });

        RegisterShortcut(KeyCode::F, InputMod::None, [this]() {
            if (m_GraphPanel) m_GraphPanel->zoomToFit();
        });

        RegisterShortcut(KeyCode::E, InputMod::Control, [this]() {
            ExportGraphJSON();
        });

        LoadMode(GraphMode::Blueprint);
    }

    NodeGraphStudioApp::~NodeGraphStudioApp() {
        m_Graph.Reset();
        m_GraphPanel.Reset();
        m_Minimap.Reset();
        m_MinimapHost.Reset();
        m_ActionMenu.Reset();
        m_BtnBlueprint.Reset();
        m_BtnShader.Reset();
        m_BtnAudio.Reset();
        m_FpsBadge.Reset();
        m_InspectorTitle.Reset();
        m_InspectorMeta.Reset();
        m_InspectorPins.Reset();
        m_StatusBar.Reset();
        m_ToastHost.Reset();

        if (auto* uiBackend = GetUIBackend()) {
            uiBackend->setRootWidget(nullptr);
            uiBackend->shutdown();
        }
        if (NVRHIDeviceManager::Get().IsInitialized()) {
            NVRHIDeviceManager::Get().Shutdown();
        }
    }

    void NodeGraphStudioApp::OnWindowClose(const Engivix::WindowCloseEvent& e) {
        Application::OnWindowClose(e);
    }

    void NodeGraphStudioApp::OnKeyPressed(const Engivix::KeyPressedEvent& e) {
        Application::OnKeyPressed(e);
    }

    void NodeGraphStudioApp::OnUpdate(float deltaTime) {
        if (m_MaxFrames > 0) {
            ++m_FrameCount;
            if (m_FrameCount >= m_MaxFrames) {
                Close();
                return;
            }
        }

        m_FpsTimer += deltaTime;
        ++m_FpsFrames;
        if (m_FpsTimer >= 0.35f) {
            m_CurrentFps = static_cast<float>(m_FpsFrames) / m_FpsTimer;
            m_FpsTimer = 0.0f;
            m_FpsFrames = 0;

            if (m_FpsBadge) {
                std::ostringstream ss;
                ss << std::fixed << std::setprecision(0) << m_CurrentFps << " FPS";
                m_FpsBadge->text(ss.str());
                if (m_CurrentFps >= 100.0f) m_FpsBadge->colorGreen();
                else if (m_CurrentFps >= 55.0f) m_FpsBadge->colorOrange();
                else m_FpsBadge->colorRed();
            }
            RefreshStatusBar();
        }
    }

    void NodeGraphStudioApp::BuildUI() {
        const auto& palette = Theme::get().getPalette();

        m_BtnBlueprint = Pill("Blueprint",    { 0.20f, 0.48f, 0.84f, 1.0f }, [this]() { LoadMode(GraphMode::Blueprint); });
        m_BtnShader    = Pill("Shader / PBR", { 0.20f, 0.21f, 0.26f, 1.0f }, [this]() { LoadMode(GraphMode::Shader); });
        m_BtnAudio     = Pill("Audio DSP",    { 0.20f, 0.21f, 0.26f, 1.0f }, [this]() { LoadMode(GraphMode::AudioFlow); });

        auto undoBtn = Pill("Undo", { 0.24f, 0.25f, 0.30f, 1.0f }, [this]() {
            Engivix::CommandHistory::Undo();
            if (m_GraphPanel) m_GraphPanel->syncNodeWidgets();
            RefreshInspector();
            RefreshStatusBar();
        });
        auto redoBtn = Pill("Redo", { 0.24f, 0.25f, 0.30f, 1.0f }, [this]() {
            Engivix::CommandHistory::Redo();
            if (m_GraphPanel) m_GraphPanel->syncNodeWidgets();
            RefreshInspector();
            RefreshStatusBar();
        });
        auto fitBtn = Pill("Fit (F)", { 0.24f, 0.25f, 0.30f, 1.0f }, [this]() {
            if (m_GraphPanel) m_GraphPanel->zoomToFit();
        });
        auto arrangeBtn = Pill("Auto-Layout", { 0.22f, 0.38f, 0.56f, 1.0f }, [this]() {
            if (m_GraphPanel) m_GraphPanel->autoArrangeNodes();
            if (m_ToastHost) m_ToastHost->success("Auto-arranged graph");
        });
        auto stressBtn = Pill("Stress +64", { 0.55f, 0.32f, 0.16f, 1.0f }, [this]() {
            if (!m_Graph || !m_GraphPanel) return;
            GraphTemplateBuilder::AppendStressGrid(m_Graph, 8, 8);
            m_GraphPanel->syncNodeWidgets();
            m_GraphPanel->zoomToFit();
            RefreshStatusBar();
            if (m_ToastHost) m_ToastHost->warning("Added 64 stress-test nodes");
        });
        auto exportBtn = Pill("Export JSON", { 0.16f, 0.54f, 0.34f, 1.0f }, [this]() {
            ExportGraphJSON();
        });

        auto snapCheck = CreateRef<SCheckbox>();
        snapCheck->label("Snap").isChecked(m_SnapToGrid).onCheckStateChanged([this](bool v) {
            m_SnapToGrid = v;
            if (m_GraphPanel) m_GraphPanel->snapToGrid(v);
        });

        auto mapCheck = CreateRef<SCheckbox>();
        mapCheck->label("Minimap").isChecked(m_ShowMinimap).onCheckStateChanged([this](bool v) {
            m_ShowMinimap = v;
            if (m_MinimapHost) {
                m_MinimapHost->visibility(v ? EVisibility::Visible : EVisibility::Collapsed);
            }
        });

        m_FpsBadge = CreateRef<SBadge>();
        m_FpsBadge->text("-- FPS").colorGreen();

        auto toolbar = CreateRef<SBorder>();
        toolbar->color({ 0.11f, 0.115f, 0.135f, 1.0f })
            .borderColor({ 0.22f, 0.23f, 0.27f, 1.0f })
            .borderThickness(1.0f)
            .padding(FMargin(10.0f, 7.0f));
        toolbar->setContent(
            HStack().spacing(6.0f).vCenter()
            + hSlot().autoWidth().vCenter()[ Label("NODE GRAPH STUDIO").bold().color({ 0.35f, 0.72f, 1.0f, 1.0f }) ]
            + hSlot().autoWidth().vCenter()[ m_BtnBlueprint ]
            + hSlot().autoWidth().vCenter()[ m_BtnShader ]
            + hSlot().autoWidth().vCenter()[ m_BtnAudio ]
            + hSlot().fill(1.0f)[ SNew(SSpacer) ]
            + hSlot().autoWidth().vCenter()[ snapCheck ]
            + hSlot().autoWidth().vCenter()[ mapCheck ]
            + hSlot().autoWidth().vCenter()[ undoBtn ]
            + hSlot().autoWidth().vCenter()[ redoBtn ]
            + hSlot().autoWidth().vCenter()[ fitBtn ]
            + hSlot().autoWidth().vCenter()[ arrangeBtn ]
            + hSlot().autoWidth().vCenter()[ stressBtn ]
            + hSlot().autoWidth().vCenter()[ exportBtn ]
            + hSlot().autoWidth().vCenter()[ m_FpsBadge ]
        );

        // ── Main Graph Canvas (SGraphPanel + SGraphMinimap Overlay) ──────────
        m_GraphPanel = CreateRef<SGraphPanel>();
        m_GraphPanel->showGrid(true)
            .snapToGrid(m_SnapToGrid)
            .showZoomIndicator(true)
            .nodePasteFactory([](const std::string& type, const glm::vec2& pos) {
                return GraphTemplateBuilder::CreateNodeByType(type, pos);
            })
            .onContextMenu([this](const glm::vec2& graphPos) {
                ShowActionMenuAt(graphPos, { 420.0f, 240.0f });
            })
            .onSelectionChanged([this](const std::vector<Ref<SGraphNode>>&) {
                RefreshInspector();
            })
            .onGraphChanged([this]() {
                RefreshInspector();
                RefreshStatusBar();
            })
            .onDeleteRequested([this](const std::vector<Ref<SGraphNode>>& nodes) {
                if (!m_Graph || nodes.empty()) return;
                std::vector<GraphNode*> raw;
                raw.reserve(nodes.size());
                for (const auto& wn : nodes) {
                    if (wn && wn->getNode()) raw.push_back(wn->getNode().get());
                }
                if (!raw.empty()) {
                    Engivix::CommandHistory::ExecuteCommand(std::make_shared<DeleteNodesCommand>(m_Graph.get(), raw));
                    m_GraphPanel->syncNodeWidgets();
                    RefreshInspector();
                    RefreshStatusBar();
                }
            });

        m_Minimap = CreateRef<SGraphMinimap>();
        m_Minimap->setPanel(m_GraphPanel);
        auto minimapBorder = CreateRef<SBorder>();
        minimapBorder->color({ 0.08f, 0.085f, 0.105f, 0.90f })
            .borderColor({ 0.28f, 0.30f, 0.38f, 1.0f })
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .padding(FMargin(4.0f));
        minimapBorder->setContent(m_Minimap);
        m_MinimapHost = Box().w(200.0f).h(130.0f).content(minimapBorder);

        auto canvasOverlay = SNew(SOverlay)
            + oSlot().hFill().vFill()[ m_GraphPanel ]
            + oSlot().hRight().vBottom().padding(FMargin(0.0f, 0.0f, 14.0f, 14.0f))[ m_MinimapHost ];

        // ── Right Inspector Pane ─────────────────────────────────────────────
        m_InspectorTitle = Label("No node selected").bold().color(palette.OnSurface).widget;
        m_InspectorMeta  = Label("Right-click canvas to spawn nodes.\nDrag pins to connect wires.\nScroll to zoom, Middle-drag to pan.").color(palette.OnSurfaceVariant).widget;
        m_InspectorPins  = VStack().spacing(4.0f);

        auto addSampleBtn = Pill("+ Add Multiply Node", { 0.18f, 0.44f, 0.30f, 1.0f }, [this]() {
            if (!m_Graph || !m_GraphPanel) return;
            const glm::vec2 pos = { 260.0f + static_cast<float>((m_Graph->getNodeCount() % 5) * 40), 220.0f + static_cast<float>((m_Graph->getNodeCount() % 4) * 35) };
            auto node = GraphTemplateBuilder::CreateNodeByType("Math.Multiply", pos);
            Engivix::CommandHistory::ExecuteCommand(std::make_shared<CreateNodeCommand>(m_Graph.get(), node));
            m_GraphPanel->syncNodeWidgets();
            RefreshStatusBar();
            if (m_ToastHost) m_ToastHost->success("Spawned Math.Multiply");
        });

        auto inspectorScroll = SNew(SScrollBox)[
            VStack().spacing(10.0f)
            + vSlot().autoHeight()[ Label("NODE INSPECTOR").bold().color({ 0.35f, 0.72f, 1.0f, 1.0f }) ]
            + vSlot().autoHeight()[ m_InspectorTitle ]
            + vSlot().autoHeight()[ m_InspectorMeta ]
            + vSlot().autoHeight()[ addSampleBtn ]
            + vSlot().autoHeight()[ Label("PINS").bold().color(palette.OnSurfaceVariant) ]
            + vSlot().autoHeight()[ m_InspectorPins ]
        ].widget;

        auto inspectorPane = CreateRef<SBorder>();
        inspectorPane->color({ 0.095f, 0.10f, 0.118f, 1.0f })
            .borderColor({ 0.20f, 0.22f, 0.27f, 1.0f })
            .borderThickness(1.0f)
            .padding(FMargin(10.0f));
        inspectorPane->setContent(inspectorScroll);

        auto splitter = CreateRef<SSplitter>();
        splitter->orientation(ESplitDirection::Horizontal);
        splitter->fill();
        splitter->addSlot(canvasOverlay.widget).fill(0.78f).minWidth(540.0f);
        splitter->addSlot(inspectorPane).fill(0.22f).minWidth(230.0f);

        m_StatusBar = CreateRef<SStatusBar>();
        m_StatusBar->backgroundColor({ 0.08f, 0.085f, 0.105f, 1.0f })
            .leftText("Mode: Blueprint")
            .centerText("Zoom: 100%")
            .rightText("Right-Click Spawn  |  Ctrl+Z/Y Undo/Redo  |  F Fit  |  Ctrl+E Export");

        m_ToastHost = CreateRef<SToastHost>();
        m_ToastHost->maxVisible(3).defaultDuration(2.8f);

        m_ActionMenu = CreateRef<SGraphActionMenu>();
        m_ActionMenu->construct();

        auto mainCol = VStack().spacing(0.0f)
            + vSlot().autoHeight()[ toolbar ]
            + vSlot().fill(1.0f)[ splitter ]
            + vSlot().autoHeight()[ m_StatusBar ];

        auto rootOverlay = SNew(SOverlay)
            + oSlot().hFill().vFill()[ mainCol ]
            + oSlot().hRight().vBottom().padding(FMargin(0.0f, 0.0f, 16.0f, 36.0f))[ m_ToastHost ];

        if (auto* uiBackend = GetUIBackend()) {
            uiBackend->setRootWidget(rootOverlay.widget);
        }
    }

    void NodeGraphStudioApp::LoadMode(GraphMode mode) {
        m_Mode = mode;
        Engivix::CommandHistory::Clear();

        auto setBtnActive = [](Ref<SButton>& b, bool active) {
            if (!b) return;
            b->pill(active ? glm::vec4(0.20f, 0.48f, 0.84f, 1.0f) : glm::vec4(0.20f, 0.21f, 0.26f, 1.0f));
        };
        setBtnActive(m_BtnBlueprint, mode == GraphMode::Blueprint);
        setBtnActive(m_BtnShader,    mode == GraphMode::Shader);
        setBtnActive(m_BtnAudio,     mode == GraphMode::AudioFlow);

        m_Graph = GraphTemplateBuilder::BuildTemplate(mode);
        m_Graph->setOnStructureChanged([this]() {
            RefreshStatusBar();
        });

        if (m_GraphPanel) {
            m_GraphPanel->watermarkText(GraphTemplateBuilder::GetWatermarkText(mode))
                .watermarkColor(GraphTemplateBuilder::GetWatermarkColor(mode));
            m_GraphPanel->setGraph(m_Graph);
            m_GraphPanel->zoomToFit();
        }

        RefreshInspector();
        RefreshStatusBar();
        if (m_ToastHost) {
            m_ToastHost->info(std::string("Loaded ") + GraphTemplateBuilder::GetModeName(mode) + " template");
        }
    }

    void NodeGraphStudioApp::ShowActionMenuAt(const glm::vec2& graphPos, const glm::vec2& screenPos) {
        if (!m_ActionMenu || !m_Graph || !m_GraphPanel) return;
        m_ActionMenu->setTitle(std::string("Spawn ") + GraphTemplateBuilder::GetModeName(m_Mode) + " Node");
        m_ActionMenu->setActions(
            GraphTemplateBuilder::GetAvailableActions(m_Mode),
            [this, graphPos](const FGraphAction& action) {
                auto node = GraphTemplateBuilder::CreateNodeByType(action.id, graphPos);
                Engivix::CommandHistory::ExecuteCommand(std::make_shared<CreateNodeCommand>(m_Graph.get(), node));
                m_GraphPanel->syncNodeWidgets();
                RefreshStatusBar();
                if (m_ToastHost) m_ToastHost->success("Spawned " + action.label);
            }
        );
        m_ActionMenu->show(screenPos);
    }

    void NodeGraphStudioApp::RefreshInspector() {
        if (!m_InspectorTitle || !m_InspectorMeta || !m_InspectorPins || !m_GraphPanel) return;

        for (auto& child : m_InspectorPins->getChildren()) {
            m_InspectorPins->removeChild(child);
        }
        const auto& selected = m_GraphPanel->getSelectedNodes();
        if (selected.empty() || !selected.front() || !selected.front()->getNode()) {
            m_InspectorTitle->text("No node selected");
            m_InspectorMeta->text("Right-click canvas to spawn nodes.\nDrag pins to connect wires.\nScroll to zoom, Middle-drag to pan.");
            return;
        }

        const auto node = selected.front()->getNode();
        m_InspectorTitle->text(node->title);
        std::ostringstream meta;
        meta << "Type: " << node->nodeType
             << "\nID: " << node->id
             << "\nPos: (" << static_cast<int>(node->position.x) << ", " << static_cast<int>(node->position.y) << ")"
             << "\nSelected: " << selected.size();
        m_InspectorMeta->text(meta.str());

        for (const auto& p : node->inputPins) {
            m_InspectorPins->addSlot().autoHeight()[
                Label("IN  " + p->name + " (" + std::to_string(p->links.size()) + " links)").color({ 0.72f, 0.80f, 0.92f, 1.0f })
            ];
        }
        for (const auto& p : node->outputPins) {
            m_InspectorPins->addSlot().autoHeight()[
                Label("OUT " + p->name + " (" + std::to_string(p->links.size()) + " links)").color({ 0.62f, 0.88f, 0.72f, 1.0f })
            ];
        }
    }

    void NodeGraphStudioApp::RefreshStatusBar() {
        if (!m_StatusBar) return;
        const size_t nodes = m_Graph ? m_Graph->getNodeCount() : 0;
        const size_t links = m_Graph ? m_Graph->getLinkCount() : 0;
        const int zoomPct = m_GraphPanel ? static_cast<int>(m_GraphPanel->getZoom() * 100.0f) : 100;

        m_StatusBar
            ->leftText(std::string("Mode: ") + GraphTemplateBuilder::GetModeName(m_Mode) +
                       "  |  " + std::to_string(nodes) + " nodes, " + std::to_string(links) + " wires")
            .centerText("Zoom: " + std::to_string(zoomPct) + "%  |  Undo: " +
                         std::to_string(Engivix::CommandHistory::GetUndoCount()) +
                         " / Redo: " + std::to_string(Engivix::CommandHistory::GetRedoCount()));
    }

    void NodeGraphStudioApp::ExportGraphJSON() {
        if (!m_Graph) return;
        const std::string outPath = (std::filesystem::current_path() / "node_graph_export.json").string();
        std::ofstream out(outPath);
        if (!out) {
            if (m_ToastHost) m_ToastHost->error("Export failed: " + outPath);
            return;
        }
        nlohmann::json doc;
        doc["nodes"] = nlohmann::json::array();
        for (const auto& n : m_Graph->getNodes()) doc["nodes"].push_back(n->toJson());
        doc["links"] = nlohmann::json::array();
        for (const auto& l : m_Graph->getLinks()) {
            if (!l || !l->startPin || !l->endPin) continue;
            doc["links"].push_back({ {"id", l->id}, {"start", l->startPin->id}, {"end", l->endPin->id} });
        }
        out << doc.dump(2);
        if (m_ToastHost) m_ToastHost->success("Saved " + outPath);
    }

} // namespace Engivix::Tools
