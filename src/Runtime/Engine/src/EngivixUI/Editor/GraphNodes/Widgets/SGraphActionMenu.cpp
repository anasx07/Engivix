#include "SGraphActionMenu.h"
#include "GraphNodes/Core/GraphStyles.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include <algorithm>

namespace Engivix::UI {

    SGraphActionMenu::SGraphActionMenu() {
        construct();
    }

    void SGraphActionMenu::construct() {
        m_titleLabel = Engivix::UI::Label("All Actions").color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f));
        
        m_searchBox = SNew(SSearchBox)
            .placeholder("Search Actions...")
            .onTextChanged([this](const std::string& text) {
                filterActions(text);
            })
            .onSearch([this](const std::string& text) {
                auto selected = m_treeView->getSelectedNode();
                if (selected && selected->userData != nullptr && m_onActionSelected) {
                    for (const auto& action : m_actionsSource) {
                        if (action.id == selected->id) {
                            auto cb = m_onActionSelected;
                            FGraphAction act = action;
                            hide();
                            cb(act);
                            break;
                        }
                    }
                }
            });

        m_treeView = SNew(STreeView);
        m_treeView->onSelectionChanged([this](Ref<FTreeNode> node, Engivix::UI::EInputMods mods) {
            // Selection highlighting
        });

        m_treeView->onNodeClicked([this](Ref<FTreeNode> node) {
            if (node->userData != nullptr && m_onActionSelected) {
                for (const auto& action : m_actionsSource) {
                    if (action.id == node->id) {
                        auto cb = m_onActionSelected;
                        FGraphAction act = action;
                        hide();
                        cb(act);
                        return;
                    }
                }
            }
        });

        m_treeView->onNodeDoubleClick([this](Ref<FTreeNode> node) {
            if (node->userData != nullptr && m_onActionSelected) {
                for (const auto& action : m_actionsSource) {
                    if (action.id == node->id) {
                        auto cb = m_onActionSelected;
                        FGraphAction act = action;
                        hide();
                        cb(act);
                        return;
                    }
                }
            } else if (node->hasChildren()) {
                node->toggle();
            }
        });

        m_root = Engivix::UI::VStack().Children(
            // 1. Header Area
            Engivix::UI::HStack().autoHeight().Children(
                Engivix::UI::TDeclarativeBuilder(m_titleLabel).vCenter().p(FMargin(8, 4)).grow(1.0f)
            ),
            
            // 2. Search Box
            Engivix::UI::Box().h(32.0f).p(FMargin(8, 2)).Children(m_searchBox),

            // 3. Action Tree
            Engivix::UI::Box().grow(1.0f).p(FMargin(2)).Children(m_treeView)
        );
        
        setContent(
            Engivix::UI::Box()
                .widthOverride(400.0f)
                .heightOverride(450.0f)
                .Children(m_root)
        );
    }

    void SGraphActionMenu::setActions(const std::vector<FGraphAction>& actions, 
                                     const std::function<void(const FGraphAction&)>& onActionSelected) {
        m_actionsSource = actions;
        m_onActionSelected = onActionSelected;
        buildTree();
    }

    void SGraphActionMenu::setTitle(const std::string& title) {
        if (m_titleLabel) m_titleLabel->text(title);
    }

    void SGraphActionMenu::buildTree() {
        std::vector<Ref<FTreeNode>> roots;
        
        for (const auto& action : m_actionsSource) {
            Ref<FTreeNode> category = getOrCreateCategory(action.category, roots);
            std::string displayText = action.displayName.empty() ? action.label : action.displayName;
            auto leaf = category->addChild(action.id, displayText);
            leaf->icon = action.icon;
            leaf->userData = (void*)1; // Mark as actionable
        }
        
        m_allRoots = roots;
        m_treeView->setRoots(m_allRoots);
        m_treeView->expandAll();
    }

    Ref<FTreeNode> SGraphActionMenu::getOrCreateCategory(const std::string& path, std::vector<Ref<FTreeNode>>& roots) {
        if (path.empty()) {
            // Default "Uncategorized"
            for (auto& r : roots) if (r->label == "General") return r;
            auto node = CreateRef<FTreeNode>("cat_general", "General");
            roots.push_back(node);
            return node;
        }

        // Simple single-level category for now
        for (auto& r : roots) {
            if (r->label == path) return r;
        }
        
        auto node = CreateRef<FTreeNode>("cat_" + path, path);
        roots.push_back(node);
        return node;
    }

    void SGraphActionMenu::filterActions(const std::string& query) {
        if (query.empty()) {
            m_treeView->setRoots(m_allRoots);
            m_treeView->expandAll();
            return;
        }
        
        std::vector<Ref<FTreeNode>> filteredRoots;
        std::string lowerQuery = query;
        std::transform(lowerQuery.begin(), lowerQuery.end(), lowerQuery.begin(), ::tolower);
        
        std::vector<std::string> queries;
        queries.push_back(lowerQuery);
        if (lowerQuery == "+") { queries.push_back("add"); }
        else if (lowerQuery == "-") { queries.push_back("subtract"); queries.push_back("sub"); }
        else if (lowerQuery == "*") { queries.push_back("multiply"); queries.push_back("mul"); }
        else if (lowerQuery == "/") { queries.push_back("divide"); queries.push_back("div"); }
        else if (lowerQuery == "branch") { queries.push_back("if"); }
        else if (lowerQuery == "if") { queries.push_back("branch"); }
        else if (lowerQuery == "==") { queries.push_back("equal"); }
        else if (lowerQuery == "!=") { queries.push_back("not equal"); }
        else if (lowerQuery == ">") { queries.push_back("greater"); }
        else if (lowerQuery == "<") { queries.push_back("less"); }
        else if (lowerQuery == ">=") { queries.push_back("greater or equal"); }
        else if (lowerQuery == "<=") { queries.push_back("less or equal"); }
        else if (lowerQuery == "&&") { queries.push_back("and"); }
        else if (lowerQuery == "||") { queries.push_back("or"); }
        else if (lowerQuery == "!") { queries.push_back("not"); }
        
        std::function<Ref<FTreeNode>(Ref<FTreeNode>)> filterNode;
        filterNode = [&](Ref<FTreeNode> node) -> Ref<FTreeNode> {
            
            std::string lowerLabel = node->label;
            std::transform(lowerLabel.begin(), lowerLabel.end(), lowerLabel.begin(), ::tolower);
            
            bool match = false;
            for (const auto& q : queries) {
                if (lowerLabel.find(q) != std::string::npos) {
                    match = true;
                    break;
                }
            }
            
            auto newNode = CreateRef<FTreeNode>(node->id, node->label);
            newNode->icon = node->icon;
            newNode->userData = node->userData;
            newNode->expanded = true;
            
            bool childMatch = false;
            for(auto& child : node->children) {
                auto filteredChild = filterNode(child);
                if (filteredChild) {
                    newNode->addChild(filteredChild);
                    childMatch = true;
                }
            }
            
            if (match || childMatch) return newNode;
            return nullptr;
        };
        
        for(auto& r : m_allRoots) {
            auto filtered = filterNode(r);
            if (filtered) filteredRoots.push_back(filtered);
        }
        
        m_treeView->setRoots(filteredRoots);
        m_treeView->expandAll();
        
        // Auto-select first leaf result
        if (!filteredRoots.empty()) {
            std::function<Ref<FTreeNode>(Ref<FTreeNode>)> findFirstLeaf;
            findFirstLeaf = [&](Ref<FTreeNode> node) -> Ref<FTreeNode> {
                if (node->userData != nullptr) return node;
                for (auto& child : node->children) {
                    auto leaf = findFirstLeaf(child);
                    if (leaf) return leaf;
                }
                return nullptr;
            };
            
            for (auto& r : filteredRoots) {
                auto first = findFirstLeaf(r);
                if (first) {
                    m_treeView->selectNode(first);
                    break;
                }
            }
        }
    }

    void SGraphActionMenu::show(const glm::vec2& screenPos) {
        m_isOpen = true;
        setVisibility(EVisibility::Visible);
        
        PopupManager::get().addPopup(shared_from_this())
            .anchorPoint(screenPos)
            .orientation(EPopupOrientation::Below)
            .autoFlip(true);

        // Focus the search box so user can type immediately
        if (m_searchBox) {
            UIApplication::get().getInputRouter()->setFocus(m_searchBox, EFocusCause::Mouse);
        }
    }

    void SGraphActionMenu::hide() {
        auto keepAlive = shared_from_this(); // Prevent destruction during this function
        
        m_isOpen = false;
        setVisibility(EVisibility::Collapsed);

        // Always release mouse capture when closing action menu
        if (UIApplication::isSet() && UIApplication::get().getInputRouter()) {
            UIApplication::get().getInputRouter()->releaseMouse();
        }
        
        if (m_searchBox) m_searchBox->searchText("");
        filterActions("");
        
        PopupManager::get().removePopup(keepAlive);
    }
    
    void SGraphActionMenu::onPaint(const PaintContext& context) const {
        const auto& render = m_AllottedGeometry.getRender();
        float x = render.absolutePosition.x;
        float y = render.absolutePosition.y;
        float w = render.size.x;
        float h = render.size.y;
        
        // Unreal-like Action Menu Appearance
        glm::vec4 bgColor = {0.08f, 0.08f, 0.08f, 0.98f};
        glm::vec4 borderColor = {0.15f, 0.15f, 0.15f, 1.0f};
        float cornerRadius = 6.0f;
        
        context.renderer.drawRoundedRect({x, y, w, h}, bgColor, cornerRadius);
        context.renderer.drawRoundedRectOutline({x, y, w, h}, borderColor, cornerRadius, 1.5f);
        
        // Highlight header
        context.renderer.drawRoundedRect({x, y, w, FGraphStyles::GetNodeStyle().HeaderHeight}, {0.12f, 0.12f, 0.12f, 1.0f}, cornerRadius);
        
        SCompoundWidget::onPaint(context);
    }

    FReply SGraphActionMenu::onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) {
        if (keyEvent.key == EKeys::Down) {
            m_treeView->selectNextNode();
            return FReply::Handled();
        }
        else if (keyEvent.key == EKeys::Up) {
            m_treeView->selectPrevNode();
            return FReply::Handled();
        }
        else if (keyEvent.key == EKeys::Enter || keyEvent.key == EKeys::KpEnter) {
            auto selected = m_treeView->getSelectedNode();
            if (selected && selected->userData != nullptr && m_onActionSelected) {
                for (const auto& action : m_actionsSource) {
                    if (action.id == selected->id) {
                        auto cb = m_onActionSelected;
                        FGraphAction act = action;
                        hide();
                        cb(act);
                        return FReply::Handled();
                    }
                }
            }
        }
        else if (keyEvent.key == EKeys::Escape) {
            hide();
            return FReply::Handled();
        }
        
        return FReply::Unhandled();
    }

    void SGraphActionMenu::onPopupDismissed() {
        hide();
    }

} // namespace Engivix::UI


