#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "SNumberField.h"
#include "Engivix/Core/CommandHistory.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include <cmath>
#include <vector>
#include <functional>

namespace Engivix::UI {

// Helper widget for dragging axis labels
class SAxisDragger : public SCompoundWidget {
public:
    void construct(Ref<SWidget> content, Ref<SNumberField> field, std::function<void()> onChanged, std::function<void()> onCommitted = nullptr) {
        setContent(content);
        m_field = field;
        m_onChanged = onChanged;
        m_onCommitted = onCommitted;
        setCursor(ECursorType::ResizeHorizontal);
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        // Left Mouse Button
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            m_isDragging = true;
            m_dragStartPos = mouseEvent.position;
            m_lastMousePos = mouseEvent.position;
            m_startValue = m_field ? m_field->getValue() : 0.0f;
            CommandHistory::BeginTransaction("Modify Vector Component");
            return FReply::Handled().capture();
        }
        return FReply::Unhandled();
    }

    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_isDragging && mouseEvent.button == EKeys::LeftMouseButton) {
            m_isDragging = false;
            CommandHistory::EndTransaction();
            if (m_onCommitted) m_onCommitted();
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override {
        if (m_isDragging) {
            m_isDragging = false;
            CommandHistory::EndTransaction();
            if (m_onCommitted) m_onCommitted();
        }
        SCompoundWidget::onFocusLost(newFocus);
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_isDragging && m_field) {
            float delta = mouseEvent.position.x - m_lastMousePos.x;
            glm::vec2 winSize(1920.0f, 1080.0f);
            if (UIApplication::isSet()) {
                winSize = UIApplication::get().getHostWindowSize();
            }

            // Ignore teleportation jump across monitor edge
            if (std::abs(delta) > winSize.x * 0.4f) {
                delta = 0.0f;
            }

            // Modifier Speeds:
            // Shift = x10 Fast
            // Alt = x0.05 High Precision
            // Ctrl = x0.1 Fine
            float speedMult = 1.0f;
            if (mouseEvent.hasShift()) speedMult = 10.0f;
            else if (mouseEvent.hasAlt()) speedMult = 0.05f;
            else if (mouseEvent.hasCtrl()) speedMult = 0.1f;

            float sensitivity = 0.1f;
            float newValue = m_field->getValue() + delta * sensitivity * speedMult;
            m_field->value(newValue);
            if (m_onChanged) m_onChanged();

            // Infinite Mouse Wrap
            if (mouseEvent.position.x >= winSize.x - 4.0f) {
                glm::vec2 wrapPos(4.0f, mouseEvent.position.y);
                if (UIApplication::isSet()) UIApplication::get().setMousePosition(wrapPos);
                m_lastMousePos = wrapPos;
            } else if (mouseEvent.position.x <= 4.0f) {
                glm::vec2 wrapPos(winSize.x - 4.0f, mouseEvent.position.y);
                if (UIApplication::isSet()) UIApplication::get().setMousePosition(wrapPos);
                m_lastMousePos = wrapPos;
            } else {
                m_lastMousePos = mouseEvent.position;
            }
        }
    }

private:
    Ref<SNumberField> m_field;
    std::function<void()> m_onChanged;
    std::function<void()> m_onCommitted;
    bool m_isDragging = false;
    glm::vec2 m_dragStartPos = {0,0};
    glm::vec2 m_lastMousePos = {0,0};
    float m_startValue = 0.0f;
};

// Vector input for 2, 3, or 4 components
class SVectorInput : public SCompoundWidget {
public:
    enum class EComponents { XYZ, XY, XYZW };
    
    using FOnValueChanged = std::function<void(const std::vector<float>&)>;
    using FOnValueChangedVec3 = std::function<void(const glm::vec3&)>;
    using FOnValueChangedVec2 = std::function<void(const glm::vec2&)>;
    using FOnValueCommitted = std::function<void(const std::vector<float>&)>;
    using FOnValueCommittedVec3 = std::function<void(const glm::vec3&)>;
    using FOnValueCommittedVec2 = std::function<void(const glm::vec2&)>;
    
    SVectorInput& onValueChanged(FOnValueChanged handler) {
        m_onValueChanged = handler;
        return *this;
    }

    SVectorInput& onValueChanged(FOnValueChangedVec3 handler) {
        m_onValueChanged = [handler](const std::vector<float>& v) {
            if (v.size() >= 3) {
                handler(glm::vec3(v[0], v[1], v[2]));
            }
        };
        return *this;
    }

    SVectorInput& onValueChanged(FOnValueChangedVec2 handler) {
        m_onValueChanged = [handler](const std::vector<float>& v) {
            if (v.size() >= 2) {
                handler(glm::vec2(v[0], v[1]));
            }
        };
        return *this;
    }

    SVectorInput& onValueCommitted(FOnValueCommitted handler) {
        m_onValueCommitted = handler;
        return *this;
    }

    SVectorInput& onValueCommitted(FOnValueCommittedVec3 handler) {
        m_onValueCommitted = [handler](const std::vector<float>& v) {
            if (v.size() >= 3) {
                handler(glm::vec3(v[0], v[1], v[2]));
            }
        };
        return *this;
    }

    SVectorInput& onValueCommitted(FOnValueCommittedVec2 handler) {
        m_onValueCommitted = [handler](const std::vector<float>& v) {
            if (v.size() >= 2) {
                handler(glm::vec2(v[0], v[1]));
            }
        };
        return *this;
    }
    
    SVectorInput& components(EComponents c) {
        m_components = c;
        constructLayout();
        return *this;
    }
    
    SVectorInput& value(const std::vector<float>& v) {
        construct(); // Ensure exists
        for (size_t i = 0; i < m_fields.size() && i < v.size(); ++i) {
            m_fields[i]->value(v[i]);
        }
        return *this;
    }

    SVectorInput& value(std::initializer_list<float> v) {
        return value(std::vector<float>(v));
    }

    SVectorInput& value(const glm::vec3& v) {
        return value(std::vector<float>{v.x, v.y, v.z});
    }

    SVectorInput& value(const glm::vec2& v) {
        return value(std::vector<float>{v.x, v.y});
    }
    
    SVectorInput& showLinkButtons(bool show) {
        m_showLinkButtons = show;
        return *this;
    }

    // --- Default Value & Reset (â†º) ---
    SVectorInput& defaultValue(const std::vector<float>& def) {
        m_defaultValue = def;
        m_hasDefaultValue = true;
        for (size_t i = 0; i < m_fields.size() && i < def.size(); ++i) {
            m_fields[i]->defaultValue(def[i]);
            m_fields[i]->showResetToDefault(m_showResetToDefault);
        }
        return *this;
    }

    SVectorInput& defaultValue(const glm::vec3& def) {
        return defaultValue(std::vector<float>{def.x, def.y, def.z});
    }

    SVectorInput& defaultValue(const glm::vec2& def) {
        return defaultValue(std::vector<float>{def.x, def.y});
    }

    SVectorInput& showResetToDefault(bool show = true) {
        m_showResetToDefault = show;
        for (auto& f : m_fields) {
            f->showResetToDefault(show);
        }
        return *this;
    }

    bool hasDefaultValue() const { return m_hasDefaultValue; }
    const std::vector<float>& getDefaultValue() const { return m_defaultValue; }

    bool isComponentLinked(int index) const {
        if (index >= 0 && index < m_linkedStates.size()) {
            return m_linkedStates[index];
        }
        return false;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SVectorInput& style(const FEditableTextStyle& s) {
        m_styleCache = s;
        m_style = &m_styleCache;
        for (auto& f : m_fields) f->style(s);
        return *this;
    }

    SVectorInput& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        for (auto& f : m_fields) f->font(m_fontRenderer);
        for (auto& l : m_labels) {
            if (auto lbl = dynamic_pointer_cast<SLabel>(l)) lbl->font(m_fontRenderer);
            else if (auto txt = dynamic_pointer_cast<STextBlock>(l)) txt->font(m_fontRenderer);
        }
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        const_cast<SVectorInput*>(this)->construct();
        return SCompoundWidget::computeDesiredSize();
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        const_cast<SVectorInput*>(this)->construct();
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

    virtual void onVisitChildren(std::function<void(Ref<SWidget>)> visitor) override {
        const_cast<SVectorInput*>(this)->construct();
        SCompoundWidget::onVisitChildren(visitor);
    }

private:
    void construct() {
        if (m_constructed) return;
        m_constructed = true;
        constructLayout();
    }

    void constructLayout() {
        m_constructed = true;
        auto row = Engivix::UI::HStack().spacing(4.0f); // Clean, uniform spacing between XYZ pill components
        
        m_fields.clear();
        m_labels.clear();
        
        int count = 3;
        if (m_components == EComponents::XY) count = 2;
        if (m_components == EComponents::XYZW) count = 4;
        
        const char* labels[] = {"X", "Y", "Z", "W"};
        
        for (int i = 0; i < count; ++i) {
            // Field - Create first to bind to dragger
            auto field = CreateRef<SNumberField>();
            if (m_fontRenderer) field->font(m_fontRenderer);
            if (m_style) {
                field->style(*m_style);
            } else {
                FEditableTextStyle defaultFieldStyle;
                defaultFieldStyle.Background = FBrush::Color(glm::vec4(0.09f, 0.09f, 0.10f, 1.0f));
                defaultFieldStyle.BackgroundFocused = FBrush::Color(glm::vec4(0.06f, 0.06f, 0.07f, 1.0f));
                defaultFieldStyle.BorderColor = FBrush::Color(glm::vec4(0.20f, 0.20f, 0.22f, 1.0f));
                defaultFieldStyle.BorderFocusedColor = FBrush::Color(glm::vec4(0.0f, 0.44f, 0.88f, 1.0f));
                defaultFieldStyle.BorderWidth = 1.0f;
                defaultFieldStyle.Corners = CornerSpec().setRadii(0.0f, 3.0f, 3.0f, 0.0f);
                defaultFieldStyle.Padding = FMargin(5.0f, 3.0f);
                defaultFieldStyle.TextBrush = FBrush::Color(glm::vec4(0.92f, 0.92f, 0.92f, 1.0f));
                defaultFieldStyle.PlaceholderBrush = FBrush::Color(glm::vec4(0.55f, 0.55f, 0.55f, 1.0f));
                field->style(defaultFieldStyle);
            }
            
            field->onValueChanged([this, i](float /*val*/) {
                notifyChanged();
            });
            field->onValueCommitted([this, i](float /*val*/) {
                notifyCommitted();
            });
            m_fields.push_back(field);
            if (m_hasDefaultValue && i < m_defaultValue.size()) {
                field->defaultValue(m_defaultValue[i]);
                field->showResetToDefault(m_showResetToDefault);
            }

            // Authentic UE5 Slate Axis Colors
            glm::vec4 axisColor;
            if (i == 0) axisColor = glm::vec4(0.85f, 0.22f, 0.21f, 1.0f);      // UE5 Crimson Red
            else if (i == 1) axisColor = glm::vec4(0.32f, 0.69f, 0.28f, 1.0f); // UE5 Emerald Green 
            else if (i == 2) axisColor = glm::vec4(0.12f, 0.53f, 0.90f, 1.0f); // UE5 Slate Blue
            else axisColor = glm::vec4(0.40f, 0.40f, 0.42f, 1.0f);            // UE5 Neutral Gray for W

            // Label 'Pill' - Sleek UE5 axis tab
            auto label = SNew(Engivix::UI::STextBlock)
                .text(labels[i])
                .bold()
                .color(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f))
                .fontSize(9.5f);
                
            if (m_fontRenderer) label.font(m_fontRenderer);
            m_labels.push_back(label.widget);
            
            auto labelBox = Engivix::UI::Border()
                .color(axisColor)
                .padding(FMargin(4.0f, 2.0f, 4.0f, 2.0f))
                .hAlign(Engivix::UI::HAlign::Center)
                .widthOverride(16.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 0.0f, 0.0f, 3.0f))
                .content(label);

            // Drag Wrapper
            auto dragger = CreateRef<SAxisDragger>();
            dragger->construct(labelBox.widget, field, [this](){ notifyChanged(); }, [this](){ notifyCommitted(); });

            // Zero spacing so the pill and number field seamlessly fuse together into one UE5 control
            auto componentBox = SNew(Engivix::UI::SHorizontalBox).spacing(0.0f);
            componentBox->addSlot(Engivix::UI::hSlot().autoWidth().vCenter().content(dragger));
            componentBox->addSlot(Engivix::UI::hSlot().fill(1.0f).content(field));

            if (m_showLinkButtons) {
                auto linkBtn = CreateRef<SButton>();
                linkBtn->cornerRadius(2.0f).padding(4.0f, 2.0f);
                
                bool linked = m_linkedStates[i];
                linkBtn->text(linked ? "L" : "U");
                // Linked is light blue, Unlinked is neutral gray
                linkBtn->color(linked ? glm::vec4(0.17f, 0.69f, 1.0f, 1.0f) : glm::vec4(0.35f, 0.35f, 0.35f, 1.0f));
                
                linkBtn->onClicked([this, i, linkBtn]() {
                    m_linkedStates[i] = !m_linkedStates[i];
                    bool linked = m_linkedStates[i];
                    linkBtn->text(linked ? "L" : "U");
                    linkBtn->color(linked ? glm::vec4(0.17f, 0.69f, 1.0f, 1.0f) : glm::vec4(0.35f, 0.35f, 0.35f, 1.0f));
                });
                componentBox->addSlot(Engivix::UI::hSlot().autoWidth().vCenter().content(linkBtn));
            }

            // Standardize spacing between axis components
            *row << Engivix::UI::hSlot().fill(1.0f)[componentBox.widget];
        }
        
        setContent(row);
    }
    
    void notifyChanged() {
        if (!m_onValueChanged) return;
        
        std::vector<float> values;
        for (const auto& f : m_fields) {
            values.push_back(f->getValue());
        }
        m_onValueChanged(values);
    }

    void notifyCommitted() {
        if (!m_onValueCommitted) return;

        std::vector<float> values;
        for (const auto& f : m_fields) {
            values.push_back(f->getValue());
        }
        m_onValueCommitted(values);
    }

    EComponents m_components = EComponents::XYZ;
    std::vector<Ref<SNumberField>> m_fields;
    std::vector<Ref<SWidget>> m_labels;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FEditableTextStyle m_styleCache;  // Cache for style reference-to-pointer conversion
    const FEditableTextStyle* m_style = nullptr;
    FOnValueChanged m_onValueChanged;
    FOnValueCommitted m_onValueCommitted;
    bool m_constructed = false;
    bool m_showLinkButtons = false;
    std::vector<bool> m_linkedStates = {false, false, false, false};
    bool m_hasDefaultValue = false;
    std::vector<float> m_defaultValue;
    bool m_showResetToDefault = true;
};

} // namespace Engivix::UI





