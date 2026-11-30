#include "SGraphNode.h"
#include "GraphNodes/Core/GraphStyles.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "Widgets/Visual/SIcon.h"
#include "Widgets/Buttons/SButton.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Input/SColorPicker.h"
#include "Widgets/Input/SColorBlock.h"
#include "Widgets/Input/SCheckbox.h"
#include "Widgets/Window/SPopup.h"
#include "Managers/PopupManager.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Engivix/Core/Log.h"
#include "GraphNodes/Core/GraphLink.h"
#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include <unordered_set>


namespace Engivix::UI {

static SGraphNode::FResolveTexture s_ResolveTextureCallback = nullptr;

void SGraphNode::SetResolveTextureCallback(FResolveTexture callback) {
    s_ResolveTextureCallback = callback;
}

static std::string GetTexturePathFromNode(Engivix::UI::GraphNode* node, std::unordered_set<std::string>& visited) {
    if (!node) return "";
    if (visited.find(node->id) != visited.end()) return "";
    visited.insert(node->id);

    if (node->nodeType == "TextureSample" || node->nodeType == "NormalMapSample") {
        if (auto* texPin = node->findInputPin("Texture")) {
            if (!texPin->defaultValue.empty()) {
                return texPin->defaultValue;
            }
            if (!texPin->links.empty() && texPin->links[0]->startPin && texPin->links[0]->startPin->node) {
                return GetTexturePathFromNode(texPin->links[0]->startPin->node, visited);
            }
        }
    } else if (node->nodeType == "TextureObject" || node->nodeType == "Texture2DParameter") {
        if (auto* defPin = node->findInputPin("Default")) {
            if (!defPin->defaultValue.empty()) {
                return defPin->defaultValue;
            }
        }
    }
    return "";
}

class STexturePreview : public SLeafWidget {
public:
    STexturePreview(GraphNode* node) : m_node(node) {}

    virtual glm::vec2 computeContentSize() const override {
        return { 64.0f, 64.0f };
    }

    virtual bool needsTick() const override {
        return true;
    }

    virtual void onTick(float) override {
        invalidate(EInvalidateReason::Paint, false);
    }

    virtual void onPaint(const PaintContext& context) const override {
        auto geo = getAllottedGeometry();
        const auto* render = geo.tryGetRender();
        if (!render) return;

        float zoom = render->scale;
        glm::vec4 rect = {
            render->absolutePosition.x,
            render->absolutePosition.y,
            render->size.x,
            render->size.y
        };

        if (zoom < 0.45f) {
            // Low Zoom LOD: Skip expensive texture imports and checkerboard loops
            context.renderer.drawRect(rect, {0.15f, 0.15f, 0.15f, 1.0f});
            context.renderer.drawRoundedRectOutline(rect, glm::vec4(0.0f, 0.0f, 0.0f, 0.6f), 0.0f, 1.0f * zoom);
            return;
        }

        // 1. Draw procedural checkerboard placeholder
        float squareSizeX = rect.z / 8.0f;
        float squareSizeY = rect.w / 8.0f;

        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                glm::vec4 squareColor = ((x + y) % 2 == 0)
                    ? glm::vec4(0.2f, 0.2f, 0.2f, 1.0f)
                    : glm::vec4(0.35f, 0.35f, 0.35f, 1.0f);
                glm::vec4 squareRect = {
                    rect.x + x * squareSizeX,
                    rect.y + y * squareSizeY,
                    squareSizeX,
                    squareSizeY
                };
                context.renderer.drawRect(squareRect, squareColor);
            }
        }

        // 2. Try resolving & rendering the bound texture
        std::string texturePath = "";
        if (m_node) {
            std::unordered_set<std::string> visited;
            texturePath = GetTexturePathFromNode(m_node, visited);
        }

        if (!texturePath.empty()) {
            unsigned int textureId = 0;
            if (s_ResolveTextureCallback) {
                textureId = s_ResolveTextureCallback(texturePath);
            }
            if (textureId != 0) {
                glm::vec4 uvRect = { 0.0f, 1.0f, 1.0f, -1.0f }; // Y-inverted for OpenGL
                context.renderer.drawTexturedRect(rect, uvRect, textureId, glm::vec4(1.0f));
            }
        }

        // 3. Draw a subtle border outline
        context.renderer.drawRoundedRectOutline(rect, glm::vec4(0.0f, 0.0f, 0.0f, 0.6f), 0.0f, 1.0f * zoom);
    }

private:
    GraphNode* m_node = nullptr;
};

SGraphNode::SGraphNode(Ref<GraphNode> node) : m_node(node) {
    m_dirtyFlags = (uint32_t)ENodeDirtyFlags::All;
    refresh();
}

void SGraphNode::markDirty(ENodeDirtyFlags flag) {
    m_dirtyFlags |= (uint32_t)flag;
}

void SGraphNode::refresh() {
    if (m_dirtyFlags == (uint32_t)ENodeDirtyFlags::None) return;

    if (!m_rootLayout || (m_dirtyFlags & (uint32_t)ENodeDirtyFlags::All) == (uint32_t)ENodeDirtyFlags::All) {
        m_pinRowMap.clear();
        construct();
        m_dirtyFlags = (uint32_t)ENodeDirtyFlags::None;
        return;
    }

    if (m_dirtyFlags & (uint32_t)ENodeDirtyFlags::Title) {
        if (m_titleLabel) m_titleLabel->text(m_node->title);
    }

    if (m_dirtyFlags & (uint32_t)ENodeDirtyFlags::Pins || m_dirtyFlags & (uint32_t)ENodeDirtyFlags::Advanced) {
        syncPins();
    }

    if (m_dirtyFlags & (uint32_t)ENodeDirtyFlags::Appearance) {
        if (m_headerBorder) {
            glm::vec4 topColor = m_node->color;
            glm::vec4 bottomColor = m_node->color * 0.72f;
            bottomColor.a = m_node->color.a;
            m_headerBorder->gradient(topColor, bottomColor, true);
        }
        if (m_colorPreviewBorder && m_node->hasColorPreview()) {
            m_colorPreviewBorder->color(m_node->getColorPreview());
        }
    }

    std::string tooltipText = m_node->title + " (" + m_node->nodeType + ")  |  Drag from header to move";
    if (m_node->hasError) {
        tooltipText += "  |  [ERROR]: " + m_node->errorMessage;
    } else if (m_node->hasWarning) {
        tooltipText += "  |  [WARNING]: " + m_node->errorMessage;
    }
    setTooltip(tooltipText);

    m_dirtyFlags = (uint32_t)ENodeDirtyFlags::None;
    invalidate(EInvalidateReason::Layout);
}

void SGraphNode::syncPins() {
    if (!m_inputBox || !m_outputBox) return;
    
    std::unordered_set<std::string> activePinIds;

    auto populatePins = [&](const std::vector<std::shared_ptr<GraphPin>>& pins, Ref<SVerticalBox> box, bool isInput) {
        for (auto& pin : pins) {
            if (m_node->isPure && pin->type == PinType::Execution) continue;
            
            if (pin->isAdvanced && !m_showAdvanced) continue;

            activePinIds.insert(pin->id);

            auto it = m_pinRowMap.find(pin->id);
            if (it == m_pinRowMap.end()) {
                auto row = Engivix::UI::HStack().autoHeight().hFill();
                row->heightOverride(22.0f);
                auto pinWidget = SNew(SGraphPin, pin.get());
                auto lbl = Engivix::UI::Text(pin->name)
                    .fontSize(11)
                    .color(TAttribute<glm::vec4>::CreateLambda([p = pin.get()]() {
                        if (!p->isEnabled) return glm::vec4(0.45f, 0.45f, 0.45f, 0.4f);
                        return p->isAdvanced ? glm::vec4(0.7f, 0.7f, 0.7f, 0.8f) : glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
                    }));

                if (isInput) {
                    // Pin circle (fixed 16px wide, collapsed to 0 if split) | gap | Label | optional input
                    auto pinBox = Engivix::UI::Box().vCenter();
                    pinBox->widthOverride(pin->isSplit ? 0.0f : 16.0f);
                    pinBox->heightOverride(pin->isSplit ? 0.0f : 16.0f);
                    pinBox->setContent(pinWidget);
                    
                    *row << Engivix::UI::hSlot().autoWidth().vCenter()[pinBox];
                    float leftPadding = pin->isSubPin ? 22.0f : 6.0f;
                    *row << Engivix::UI::hSlot().autoWidth().vCenter().p(leftPadding, 0.0f, 0.0f, 0.0f)[lbl];

                    if (!pin->isSplit) {
                        // Spacer pushes the input widget to the right edge so all inputs align symmetrically
                        *row << Engivix::UI::hSlot().fill(1.0f)[Engivix::UI::Spacer()];

                        Ref<SWidget> customDefaultEditor;
                        if (pin->type == PinType::String && !pin->isConnected() && m_stringPinDefaultValueWidgetFactory) {
                            customDefaultEditor = m_stringPinDefaultValueWidgetFactory(
                                m_node,
                                pin,
                                [this]() { if (onNodeChanged) onNodeChanged(); });
                        }

                        if (customDefaultEditor) {
                            *row << Engivix::UI::hSlot().autoWidth().vCenter().p(4.0f, 0.0f, 4.0f, 0.0f)[customDefaultEditor];
                        }
                        else if (pin->type == PinType::String || pin->type == PinType::Float || pin->type == PinType::Integer) {
                            auto edit = CreateRef<SEditableText>();
                            edit->text([p = pin.get()]() { return p->defaultValue; },
                                       [pin, this](const std::string& val) { 
                                           pin->defaultValue = val; 
                                           if (pin->isSubPin && pin->parentPin) {
                                               pin->parentPin->syncParentDefaultFromSubPins();
                                           }
                                       });
                            edit->onTextCommitted([pin, this](const std::string& val) { 
                                pin->defaultValue = val; 
                                if (pin->isSubPin && pin->parentPin) {
                                    pin->parentPin->syncParentDefaultFromSubPins();
                                }
                                if (onNodeChanged) onNodeChanged();
                            });

                            FEditableTextStyle pinEditStyle;
                            pinEditStyle.Background = FBrush::Color({0.09f, 0.09f, 0.10f, 0.95f});
                            pinEditStyle.BackgroundFocused = FBrush::Color({0.14f, 0.14f, 0.16f, 1.0f});
                            pinEditStyle.BorderColor = FBrush::Color({0.26f, 0.26f, 0.28f, 0.8f});
                            pinEditStyle.BorderFocusedColor = FBrush::Color({0.30f, 0.60f, 0.95f, 1.0f});
                            pinEditStyle.BorderWidth = 1.0f;
                            pinEditStyle.Corners = CornerSpec(3.0f);
                            pinEditStyle.Padding = FMargin(4.0f, 1.0f);
                            pinEditStyle.TextBrush = FBrush::Color({0.95f, 0.95f, 0.95f, 1.0f});
                            edit->style(pinEditStyle);

                            float minWidth = (pin->type == PinType::String) ? 80.0f : 52.0f;
                            edit->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Width, EConstraintType::GE, minWidth));
                            edit->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Height, EConstraintType::EQ, 18.0f));

                            edit->visibility(TAttribute<EVisibility>::CreateLambda([p = pin.get()]() {
                                return p->isConnected() ? EVisibility::Collapsed : EVisibility::Visible;
                            }));

                            *row << Engivix::UI::hSlot().autoWidth().vCenter().p(6.0f, 0.0f, 6.0f, 0.0f)[edit];
                        }
                        else if (pin->type == PinType::Vector3 || pin->type == PinType::Vector4 || pin->type == PinType::Color) {
                            auto swatch = CreateRef<SColorBlock>();
                            swatch->color(TAttribute<glm::vec4>::CreateLambda([p = pin.get()]() {
                                return p->getDefaultAsColor();
                            }));
                            swatch->size(52.0f, 18.0f);
                            swatch->onClicked([this, pin]() {
                                showColorPickerForPin(pin.get(), UIApplication::get().getInputRouter()->getLastMousePosition());
                            });
                            swatch->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Width, EConstraintType::EQ, 52.0f));
                            swatch->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Height, EConstraintType::EQ, 18.0f));

                            swatch->visibility(TAttribute<EVisibility>::CreateLambda([p = pin.get()]() {
                                return p->isConnected() ? EVisibility::Collapsed : EVisibility::Visible;
                            }));

                            *row << Engivix::UI::hSlot().autoWidth().vCenter().p(6.0f, 0.0f, 6.0f, 0.0f)[swatch];
                        }
                        else if (pin->type == PinType::Boolean) {
                            auto chk = CreateRef<SCheckbox>();
                            chk->isChecked(pin->defaultValue == "true" || pin->defaultValue == "1");
                            chk->onCheckStateChanged([pin, this](bool checked) {
                                pin->defaultValue = checked ? "true" : "false";
                                if (onNodeChanged) onNodeChanged();
                            });
                            chk->visibility(TAttribute<EVisibility>::CreateLambda([p = pin.get()]() {
                                return p->isConnected() ? EVisibility::Collapsed : EVisibility::Visible;
                            }));
                            *row << Engivix::UI::hSlot().autoWidth().vCenter().p(6.0f, 0.0f, 6.0f, 0.0f)[chk];
                        }
                    }
                } else {
                    // Output: Spacer | Label | gap | Pin circle (fixed 16px wide, collapsed to 0 if split)
                    auto pinBox = Engivix::UI::Box().vCenter();
                    pinBox->widthOverride(pin->isSplit ? 0.0f : 16.0f);
                    pinBox->heightOverride(pin->isSplit ? 0.0f : 16.0f);
                    pinBox->setContent(pinWidget);
                    
                    *row << Engivix::UI::hSlot().fill(1.0f)[Engivix::UI::Spacer()];
                    float rightPadding = pin->isSubPin ? 22.0f : 6.0f;
                    *row << Engivix::UI::hSlot().autoWidth().vCenter().p(0.0f, 0.0f, rightPadding, 0.0f)[lbl];
                    *row << Engivix::UI::hSlot().autoWidth().vCenter()[pinBox];
                }
                *box << row;
                m_pinRowMap[pin->id] = row;
            }
        }
    };

    populatePins(m_node->inputPins, m_inputBox, true);
    populatePins(m_node->outputPins, m_outputBox, false);

    // Remove old pins
    for (auto it = m_pinRowMap.begin(); it != m_pinRowMap.end(); ) {
        if (activePinIds.find(it->first) == activePinIds.end()) {
            auto row = it->second;
            m_inputBox->removeChild(row);
            m_outputBox->removeChild(row);
            it = m_pinRowMap.erase(it);
        } else {
            ++it;
        }
    }
}

void SGraphNode::construct() {
    using namespace Engivix::UI;
    
    if (m_node->isReroute) {
        auto pinLayout = HStack();
        if (!m_node->inputPins.empty()) *pinLayout << Engivix::UI::hSlot().center()[SNew(SGraphPin, m_node->inputPins[0].get())];
        if (!m_node->outputPins.empty()) *pinLayout << Engivix::UI::hSlot().center()[SNew(SGraphPin, m_node->outputPins[0].get())];
        
        m_rootLayout = VStack().Children(pinLayout);
        setContent(m_rootLayout);
        return;
    }

    if (m_node->nodeType.rfind("cast_to_", 0) == 0) {
        std::string src = "w";
        std::string dst = "w";
        if (!m_node->inputPins.empty()) {
            switch (m_node->inputPins[0]->type) {
                case PinType::Boolean: src = "b"; break;
                case PinType::Integer: src = "i"; break;
                case PinType::Float: src = "f"; break;
                case PinType::String: src = "s"; break;
                case PinType::Vector2: src = "v2"; break;
                case PinType::Vector3: src = "v3"; break;
                case PinType::Vector4: src = "v4"; break;
                case PinType::Color: src = "c"; break;
                case PinType::Wildcard: src = "w"; break;
                default: break;
            }
        }
        if (!m_node->outputPins.empty()) {
            switch (m_node->outputPins[0]->type) {
                case PinType::Boolean: dst = "b"; break;
                case PinType::Integer: dst = "i"; break;
                case PinType::Float: dst = "f"; break;
                case PinType::String: dst = "s"; break;
                case PinType::Vector2: dst = "v2"; break;
                case PinType::Vector3: dst = "v3"; break;
                case PinType::Vector4: dst = "v4"; break;
                case PinType::Color: dst = "c"; break;
                case PinType::Wildcard: dst = "w"; break;
                default: break;
            }
        }
        if (m_node->nodeType == "cast_to_string") dst = "s";
        else if (m_node->nodeType == "cast_to_float") dst = "f";
        else if (m_node->nodeType == "cast_to_int") dst = "i";

        std::string labelText = src + "➔" + dst;

        auto pinLayout = HStack().spacing(4.0f).vCenter();
        if (!m_node->inputPins.empty()) {
            auto pinWidget = SNew(SGraphPin, m_node->inputPins[0].get());
            *pinLayout << hSlot().autoWidth().vCenter()[pinWidget];
        }
        auto labelWidget = Engivix::UI::Text(labelText)
            .fontSize(10)
            .bold()
            .color(glm::vec4(1.0f, 1.0f, 1.0f, 0.9f));
        *pinLayout << hSlot().autoWidth().vCenter().p(2, 0, 2, 0)[labelWidget];
        if (!m_node->outputPins.empty()) {
            auto pinWidget = SNew(SGraphPin, m_node->outputPins[0].get());
            *pinLayout << hSlot().autoWidth().vCenter()[pinWidget];
        }

        auto border = Engivix::UI::Border()
            .color(glm::vec4(0.08f, 0.08f, 0.10f, 0.95f))
            .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 0.8f))
            .borderThickness(1.0f)
            .cornerSpec(CornerSpec().setRadii(10.0f, 10.0f, 10.0f, 10.0f))
            .p(4, 2)
            .content(pinLayout);

        m_rootLayout = VStack().Children(border);
        setContent(m_rootLayout);

        std::string tooltipText = m_node->title + "\nNote: " + m_node->nodeType;
        setTooltip(tooltipText);
        return;
    }

    m_rootLayout = VStack();
    float minNodeWidth = (m_node->nodeType == "MaterialOutput") ? 260.0f : 140.0f;
    m_rootLayout->constraints().rules.push_back(
        Engivix::UI::FConstraint::Abs(Engivix::UI::EConstraintAttribute::Width, Engivix::UI::EConstraintType::GE, minNodeWidth)
    );
    auto headerContent = HStack().visibility(EVisibility::HitTestInvisible);
    if (!m_node->icon.empty()) {
        headerContent.Children(
            Engivix::UI::Icon(m_node->icon)
                .WithStyle(Style().Size(14).Color(glm::vec4(1, 1, 1, 0.8f)))
                .vCenter().pR(4)
        );
    }
    m_titleLabel = Engivix::UI::Label(m_node->title).color(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
    *headerContent << Engivix::UI::hSlot().vCenter()[m_titleLabel];

    auto headerBox = Engivix::UI::Box().p(8, 4)[headerContent];

    float cornerRadius = FGraphStyles::GetNodeStyle().CornerRadius;
    m_headerBorder = Engivix::UI::Border()
        .color(m_node->color)
        .cornerSpec(CornerSpec().setRadii(cornerRadius, cornerRadius, 0.0f, 0.0f))
        .content(headerBox);
    
    std::string tooltipText = m_node->title + " (" + m_node->nodeType + ")  |  Drag from header to move";
    if (m_node->hasError) {
        tooltipText += "  |  [ERROR]: " + m_node->errorMessage;
    } else if (m_node->hasWarning) {
        tooltipText += "  |  [WARNING]: " + m_node->errorMessage;
    }
    setTooltip(tooltipText);
    // Cursor is managed at the SGraphPanel level (Crosshair for pins, Hand for headers)
    
    *m_rootLayout << Engivix::UI::vSlot()[m_headerBorder];
    
    m_inputBox = VStack().spacing(2.0f).hFill();
    m_outputBox = VStack().spacing(2.0f).hFill();
    syncPins();

    auto columns = HStack();
    bool hasInputs = !m_node->inputPins.empty();
    bool hasOutputs = !m_node->outputPins.empty();

    if (hasInputs && hasOutputs) {
        *columns << Engivix::UI::hSlot().fill(1.0f)[m_inputBox];
        *columns << Engivix::UI::hSlot().autoWidth().p(6.0f, 0.0f, 6.0f, 0.0f)[Engivix::UI::Spacer()];
        *columns << Engivix::UI::hSlot().fill(1.0f)[m_outputBox];
    } else if (hasInputs) {
        *columns << Engivix::UI::hSlot().fill(1.0f)[m_inputBox];
    } else if (hasOutputs) {
        *columns << Engivix::UI::hSlot().fill(1.0f)[m_outputBox];
    }

    Ref<SWidget> bodyContent = columns;
    if (m_node->nodeType == "TextureSample" || m_node->nodeType == "NormalMapSample" || m_node->nodeType == "Texture2DParameter") {
        auto previewWidget = CreateRef<STexturePreview>(m_node.get());
        previewWidget->constraints().rules.push_back(Engivix::UI::FConstraint::Abs(Engivix::UI::EConstraintAttribute::Width, Engivix::UI::EConstraintType::EQ, 64.0f));
        previewWidget->constraints().rules.push_back(Engivix::UI::FConstraint::Abs(Engivix::UI::EConstraintAttribute::Height, Engivix::UI::EConstraintType::EQ, 64.0f));
        
        bodyContent = VStack().Children(
            Engivix::UI::vSlot().autoHeight()[columns],
            Engivix::UI::vSlot().autoHeight().p(0.0f, 6.0f, 0.0f, 2.0f).hCenter()[previewWidget]
        );
    }
    
    m_bodyBorder = Engivix::UI::Border()
        .color(FGraphStyles::GetNodeStyle().BodyColor)
        .p(6.0f, 4.0f)
        .cornerSpec(CornerSpec().setRadii(0.0f, 0.0f, cornerRadius, cornerRadius))
        .content(bodyContent);
    *m_rootLayout << Engivix::UI::vSlot().fill(1.0f)[m_bodyBorder];

    if (m_node->hasColorPreview()) {
        m_colorPreviewBorder = Engivix::UI::Border()
            .color(m_node->getColorPreview())
            .p(0, 0)
            .cornerSpec(CornerSpec().setRadii(0, 0, cornerRadius, cornerRadius));
        m_colorPreviewBorder->onMouseButtonDown([this](const Geometry&, const FMouseEvent& mouse) {
            showColorPicker(mouse.position);
            return FReply::Handled();
        });
        m_colorPreviewBorder->constraints().rules.push_back(Engivix::UI::FConstraint::Abs(Engivix::UI::EConstraintAttribute::Height, Engivix::UI::EConstraintType::EQ, 40.0f));
        *m_rootLayout << Engivix::UI::vSlot().autoHeight()[m_colorPreviewBorder];
        m_bodyBorder->cornerSpec(CornerSpec().setRadii(0, 0, 0, 0));
    }

    if (m_node->isDevelopmentOnly) {
        m_devTagBorder = Engivix::UI::Border()
            .color(glm::vec4(0.1f, 0.1f, 0.1f, 0.8f))
            .p(4.0f, 2.0f)
            .content(Engivix::UI::Label("Development Only").color(glm::vec4(0.8f, 0.8f, 0.2f, 1.0f)));
        *m_rootLayout << Engivix::UI::vSlot().hCenter().vBottom()[m_devTagBorder];
    }
    
    bool hasAdvanced = false;
    for (auto& pin : m_node->inputPins) if (pin->isAdvanced) hasAdvanced = true;
    for (auto& pin : m_node->outputPins) if (pin->isAdvanced) hasAdvanced = true;

    if (hasAdvanced) {
        m_advancedButton = Engivix::UI::Button().onClicked([this]() { toggleAdvanced(); });
        m_advancedButton->setContent(Engivix::UI::Icon(m_showAdvanced ? "chevron-up" : "chevron-down")
            .WithStyle(Style().Size(10)));
        *m_rootLayout << Engivix::UI::vSlot().hCenter().basis(16.0f)[m_advancedButton];
    }
    
    setContent(m_rootLayout);
}

void SGraphNode::toggleAdvanced() {
    m_showAdvanced = !m_showAdvanced;
    if (m_advancedButton) {
        m_advancedButton->content(Engivix::UI::Icon(m_showAdvanced ? "chevron-up" : "chevron-down")
            .WithStyle(Style().Size(10)));
    }
    markDirty(ENodeDirtyFlags::Pins);
    refresh();
}

void SGraphNode::onPaint(const PaintContext& context) const {
    auto geo = getAllottedGeometry();
    const auto* render = geo.tryGetRender();
    if (!render) return;
    float zoom = render->scale;
    glm::vec4 rect = {render->absolutePosition.x, render->absolutePosition.y, render->size.x, render->size.y};

    if (zoom > 0.3f) {
        float shadowBlur = FGraphStyles::GetNodeStyle().ShadowBlur;
        float shadowOffset = FGraphStyles::GetNodeStyle().ShadowOffset;
        glm::vec4 shadowRect = {rect.x - shadowOffset*zoom, rect.y - shadowOffset*zoom, rect.z + shadowOffset*2.0f*zoom, rect.w + shadowOffset*3.0f*zoom};
        context.renderer.drawRoundedRect(shadowRect, {0.0f, 0.0f, 0.0f, 0.4f}, shadowBlur*zoom);
    }
    if (m_node->hasBreakpoint) {
        float breakpointThickness = 2.0f;
        glm::vec4 breakpointColor = {0.8f, 0.08f, 0.08f, 1.00f}; // Deep crimson
        glm::vec4 bpRect = {rect.x - 1.0f*zoom, rect.y - 1.0f*zoom, rect.z + 2.0f*zoom, rect.w + 2.0f*zoom};
        context.renderer.drawRoundedRectOutline(bpRect, breakpointColor, (FGraphStyles::GetNodeStyle().CornerRadius + 1.0f)*zoom, breakpointThickness*zoom);
    }
    if (m_node->hasError) {
        float errorThickness = 2.0f;
        glm::vec4 errorColor = {0.9f, 0.1f, 0.1f, 1.00f}; // Bright red
        glm::vec4 errRect = {rect.x - 1.0f*zoom, rect.y - 1.0f*zoom, rect.z + 2.0f*zoom, rect.w + 2.0f*zoom};
        context.renderer.drawRoundedRectOutline(errRect, errorColor, (FGraphStyles::GetNodeStyle().CornerRadius + 1.0f)*zoom, errorThickness*zoom);
    }
    else if (m_node->hasWarning) {
        float warningThickness = 1.5f;
        glm::vec4 warningColor = {0.9f, 0.5f, 0.0f, 1.00f}; // Bright orange
        glm::vec4 warnRect = {rect.x - 1.0f*zoom, rect.y - 1.0f*zoom, rect.z + 2.0f*zoom, rect.w + 2.0f*zoom};
        context.renderer.drawRoundedRectOutline(warnRect, warningColor, (FGraphStyles::GetNodeStyle().CornerRadius + 1.0f)*zoom, warningThickness*zoom);
    }
    if (m_isSelected) {
        float selectionThickness = FGraphStyles::GetNodeStyle().SelectionThickness;
        glm::vec4 selectionColor = FGraphStyles::GetNodeStyle().SelectionColor;
        glm::vec4 glowRect = {rect.x - 2.0f*zoom, rect.y - 2.0f*zoom, rect.z + 4.0f*zoom, rect.w + 4.0f*zoom};
        context.renderer.drawRoundedRectOutline(glowRect, selectionColor, (FGraphStyles::GetNodeStyle().CornerRadius + 2.0f)*zoom, selectionThickness*zoom);
    }
    if (m_node->isActiveDebug) {
        float debugThickness = 2.5f;
        glm::vec4 debugColor = {0.08f, 0.90f, 0.08f, 1.00f}; // Neon green
        glm::vec4 debugRect = {rect.x - 3.5f*zoom, rect.y - 3.5f*zoom, rect.z + 7.0f*zoom, rect.w + 7.0f*zoom};
        context.renderer.drawRoundedRectOutline(debugRect, debugColor, (FGraphStyles::GetNodeStyle().CornerRadius + 3.5f)*zoom, debugThickness*zoom);
    }
    if (m_node->isComment) {
        glm::vec4 commentColor = m_node->color;
        commentColor.a = 0.12f; 
        context.renderer.drawRoundedRect(rect, commentColor, FGraphStyles::GetNodeStyle().CornerRadius*zoom);
    }
    if (m_node->isDevelopmentOnly) {
        float stripHeight = 16.0f * zoom;
        glm::vec4 stripRect = {rect.x, rect.y + rect.w - stripHeight, rect.z, stripHeight};
        context.renderer.drawRect(stripRect, {0.8f, 0.7f, 0.0f, 1.0f});
    }
    if (zoom < 0.45f) {
        if (m_node->isComment) {
            // Draw prominent solid background using custom color with 0.35 opacity
            glm::vec4 bgCol = m_node->color;
            bgCol.a = 0.35f;
            context.renderer.drawRoundedRect(rect, bgCol, FGraphStyles::GetNodeStyle().CornerRadius * zoom);

            // Thick border
            glm::vec4 borderCol = m_node->color;
            borderCol.a = 1.0f;
            float borderThickness = 3.0f;
            context.renderer.drawRoundedRectOutline(rect, borderCol, FGraphStyles::GetNodeStyle().CornerRadius * zoom, borderThickness);

            // Draw a solid title bubble block at the top of the rect.
            float bubbleHeight = 24.0f;
            if (bubbleHeight > rect.w) bubbleHeight = rect.w;
            glm::vec4 bubbleRect = {rect.x, rect.y, rect.z, bubbleHeight};
            context.renderer.drawRoundedRect(bubbleRect, m_node->color, FGraphStyles::GetNodeStyle().CornerRadius * zoom);

            // Use TextUtils::drawText to render comment's title text at a readable fixed size directly in screen space
            float lh = TextUtils::getLineHeight(nullptr);
            float ascent = TextUtils::getAscent(nullptr);
            float textX = rect.x + 8.0f;
            float textY = rect.y + (bubbleHeight - lh) * 0.5f + ascent;
            float clipX = rect.x + rect.z - 8.0f;
            glm::vec4 textColor = {1.0f, 1.0f, 1.0f, 1.0f};
            TextUtils::drawTextClipped(context.renderer, nullptr, m_node->title, textX, textY, textColor, clipX);
            return;
        }

        // Low LOD: Render simplified flat node representation
        // Background body
        context.renderer.drawRoundedRect(rect, FGraphStyles::GetNodeStyle().BodyColor, FGraphStyles::GetNodeStyle().CornerRadius * zoom);
        
        // Header accent bar
        float accentHeight = std::min(8.0f * zoom, rect.w);
        glm::vec4 accentRect = {rect.x, rect.y, rect.z, accentHeight};
        context.renderer.drawRoundedRect(accentRect, m_node->color, FGraphStyles::GetNodeStyle().CornerRadius * zoom);
        
        // Thin outline using node color with half opacity
        glm::vec4 outlineColor = m_node->color;
        outlineColor.a = 0.4f;
        context.renderer.drawRoundedRectOutline(rect, outlineColor, FGraphStyles::GetNodeStyle().CornerRadius * zoom, 1.0f * zoom);

        // Draw pins as simple solid dots
        for (auto& pin : m_node->inputPins) {
            if (auto pinWidget = findPinWidget(pin->id)) {
                glm::vec2 cp = pinWidget->getConnectionPoint();
                float pinRadius = 4.0f * zoom;
                glm::vec4 pinRect = {cp.x - pinRadius, cp.y - pinRadius, pinRadius * 2.0f, pinRadius * 2.0f};
                glm::vec4 pinColor = GraphPin::getTypeColor(pin->type);
                context.renderer.drawIcon(pinRect, "circle-filled", pinColor);
            }
        }
        for (auto& pin : m_node->outputPins) {
            if (auto pinWidget = findPinWidget(pin->id)) {
                glm::vec2 cp = pinWidget->getConnectionPoint();
                float pinRadius = 4.0f * zoom;
                glm::vec4 pinRect = {cp.x - pinRadius, cp.y - pinRadius, pinRadius * 2.0f, pinRadius * 2.0f};
                glm::vec4 pinColor = GraphPin::getTypeColor(pin->type);
                context.renderer.drawIcon(pinRect, "circle-filled", pinColor);
            }
        }
        return;
    }
    SCompoundWidget::onPaint(context);
}

FReply SGraphNode::onMouseButtonDown(const Geometry&, const FMouseEvent&) { return FReply::Unhandled(); }
FReply SGraphNode::onMouseButtonUp(const Geometry&, const FMouseEvent&) { return FReply::Unhandled(); }
void SGraphNode::onMouseMove(const Geometry&, const FMouseEvent&) {}
void SGraphNode::onDragStart(const glm::vec2& mousePos) {
    m_isDragging = true;
    m_dragOffset = mousePos - getAllottedGeometry().absolutePosition();
}
void SGraphNode::onDragUpdate(const glm::vec2&) {}
void SGraphNode::onDragEnd() { m_isDragging = false; }
void SGraphNode::showColorPicker(const glm::vec2& position) {
    if (!m_node) return;
    Ref<SColorPicker> picker = SNew(SColorPicker)
        .color(m_node->getColorPreview())
        .onColorChanged([this](const glm::vec4& color) {
            m_node->onColorPreviewChanged(color);
            markDirty(ENodeDirtyFlags::Appearance);
            refresh();
            if (onNodeChanged) onNodeChanged();
        });
    Ref<SPopup> popup = SNew(SPopup).content(picker);
    popup->show(position);
    PopupManager::get().addPopup(popup).anchorPoint(position).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
}
void SGraphNode::showColorPickerForPin(GraphPin* pin, const glm::vec2& position) {
    if (!pin) return;
    Ref<SColorPicker> picker = SNew(SColorPicker)
        .color(pin->getDefaultAsColor())
        .onColorChanged([this, pin](const glm::vec4& color) {
            pin->setDefaultFromColor(color);
            markDirty(ENodeDirtyFlags::Pins);
            refresh();
            if (onNodeChanged) onNodeChanged();
        });
    Ref<SPopup> popup = SNew(SPopup).content(picker);
    popup->show(position);
    PopupManager::get().addPopup(popup).anchorPoint(position).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
}
void SGraphNode::setSelected(bool selected) {
    if (m_isSelected != selected) {
        m_isSelected = selected;
        invalidate(EInvalidateReason::Paint);
    }
}
// Recursive helper: collect all SGraphPins inside nested containers
static void collectPinsRecursive(Ref<SWidget> widget, std::vector<Ref<SGraphPin>>& outPins) {
    if (!widget) return;
    auto pin = dynamic_pointer_cast<SGraphPin>(widget);
    if (pin) {
        outPins.push_back(pin);
        return;
    }
    // Search inside panel/container children
    auto panel = dynamic_pointer_cast<SPanel>(widget);
    if (panel) {
        for (auto& child : panel->getChildren()) {
            collectPinsRecursive(child, outPins);
        }
    }
    auto compound = dynamic_pointer_cast<SCompoundWidget>(widget);
    if (compound && compound->getContentWidget()) {
        collectPinsRecursive(compound->getContentWidget(), outPins);
    }
}

Ref<SGraphPin> SGraphNode::getPinAt(const glm::vec2& screenPos) {
    // Use a generous hit radius around the pin's connection point
    const float hitRadius = 10.0f;
    std::vector<Ref<SGraphPin>> allPins;
    collectPinsRecursive(const_cast<SGraphNode*>(this)->AsShared(), allPins);

    for (auto& pin : allPins) {
        if (pin) {
            glm::vec2 cp = pin->getConnectionPoint();
            if (glm::distance(screenPos, cp) <= hitRadius) {
                return pin;
            }
        }
    }
    return nullptr;
}

Ref<SGraphPin> SGraphNode::findPinWidget(const std::string& pinId) const {
    std::vector<Ref<SGraphPin>> allPins;
    collectPinsRecursive(const_cast<SGraphNode*>(this)->AsShared(), allPins);

    for (auto& pin : allPins) {
        if (pin && pin->getPin() && pin->getPin()->id == pinId) {
            return pin;
        }
    }
    return nullptr;
}

bool SGraphNode::isHeaderHit(const glm::vec2& screenPos) const {
    // If it is a cast node, the entire allotted geometry acts as the header
    if (m_node && m_node->nodeType.rfind("cast_to_", 0) == 0) {
        if (getAllottedGeometry().contains(screenPos)) {
            return true;
        }
    }
    if (m_headerBorder) {
        auto geo = m_headerBorder->getAllottedGeometry();
        if (geo.contains(screenPos)) {
            return true;
        }
    }
    return false;
}

Ref<SWidget> SGraphNode::hitTestChildren(const glm::vec2& point) {
    if (isHeaderHit(point)) {
        return AsShared();
    }
    return SCompoundWidget::hitTestChildren(point);
}

} // namespace Engivix::UI


