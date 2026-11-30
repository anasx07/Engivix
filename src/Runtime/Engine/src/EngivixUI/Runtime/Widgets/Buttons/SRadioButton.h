#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/ButtonStyles.h"
#include <functional>
#include <memory>
#include <vector>

namespace Engivix::UI {

// Forward declaration
class SRadioButton;

// Radio Button Group - manages mutual exclusion
class RadioButtonGroup : public std::enable_shared_from_this<RadioButtonGroup> {
public:
    void add(SRadioButton* button) {
        m_buttons.push_back(button);
    }
    
    void remove(SRadioButton* button) {
        m_buttons.erase(std::remove(m_buttons.begin(), m_buttons.end(), button), m_buttons.end());
    }
    
    void setSelected(SRadioButton* button);
    
    SRadioButton* getSelected() const { return m_selected; }

private:
    std::vector<SRadioButton*> m_buttons;
    SRadioButton* m_selected = nullptr;
};

// FRadioButtonStyle now in Core/Styles/ButtonStyles.h

class SRadioButton : public SCompoundWidget {
public:
    using FOnSelected = std::function<void()>;
    
    ~SRadioButton() {
        if (m_group) {
            m_group->remove(this);
        }
    }
    
    SRadioButton& group(std::shared_ptr<RadioButtonGroup> grp) {
        if (m_group) {
            m_group->remove(this);
        }
        m_group = grp;
        if (m_group) {
            m_group->add(this);
        }
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SRadioButton& style(const FRadioButtonStyle& s) {
        m_style = s;
        return *this;
    }
    
    SRadioButton& onSelected(FOnSelected handler) {
        m_onSelected = handler;
        return *this;
    }
    SRadioButton& onChanged(FOnSelected handler) { return onSelected(handler); }
    
    SRadioButton& isSelected(bool selected) {
        m_isSelected = selected;
        if (selected && m_group) {
            m_group->setSelected(this);
        }
        return *this;
    }
    SRadioButton& isOn(bool on) { return isSelected(on); }

    SRadioButton& label(const std::string& t) {
        auto lbl = CreateRef<SLabel>();
        lbl->text(t);
        setContent(lbl);
        return *this;
    }
    
    bool getIsSelected() const { return m_isSelected; }
    
    void setSelectedInternal(bool selected) {
        m_isSelected = selected;
    }
    
    // --- Input ---
    // --- Input ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_enabled) {
            m_isPressed = true;
            return FReply::Handled().capture();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isPressed) {
            m_isPressed = false;
            // Only trigger if still hovered (standard behavior)
            if (m_isHovered && !m_isSelected) {
                if (m_group) {
                    m_group->setSelected(this);
                } else {
                    m_isSelected = true;
                }
                if (m_onSelected) {
                    m_onSelected();
                }
            }
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    // --- Keyboard Input ---
    virtual bool isFocusable() const override { return m_enabled; }

    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        if (!m_enabled) return FReply::Unhandled();
        EKeys key = keyEvent.key;
        if (key == EKeys::Space || key == EKeys::Enter || key == EKeys::KpEnter) {
            m_isPressed = true;
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }

    virtual FReply onKeyUp(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        if (!m_enabled) return FReply::Unhandled();
        EKeys key = keyEvent.key;
        if ((key == EKeys::Space || key == EKeys::Enter || key == EKeys::KpEnter) && m_isPressed) {
            m_isPressed = false;
            if (!m_isSelected) {
                if (m_group) {
                    m_group->setSelected(this);
                } else {
                    m_isSelected = true;
                }
                if (m_onSelected) m_onSelected();
            }
            return FReply::Handled(); 
        }
        return FReply::Unhandled();
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; m_isPressed = false; }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        float outerRadius = m_style.OuterRadius;
        glm::vec2 contentSize = SCompoundWidget::computeDesiredSize();
        return glm::vec2(std::max(contentSize.x, outerRadius * 2), std::max(contentSize.y, outerRadius * 2));
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        
        if (m_content) {
            float outerRadius = m_style.OuterRadius;
            float spacing = 6.0f;  // Padding between circle and text
            Geometry contentGeo;
            contentGeo.render.absolutePosition = {
                allottedGeometry.absolutePosition().x + outerRadius * 2.0f + spacing,
                allottedGeometry.absolutePosition().y
            };
            contentGeo.render.size = {
                allottedGeometry.size().x - outerRadius * 2.0f - spacing,
                allottedGeometry.size().y
            };
            contentGeo.render.scale = allottedGeometry.scale();
            m_content->arrangeChildren(contentGeo);
        }
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        // Draw Outer Circle
        glm::vec4 outerColor = m_style.OuterNormal.TintColor;
        if (!m_enabled) outerColor = FBrush::Color({0.2f,0.2f,0.2f,0.5f}).TintColor;
        else if (m_isHovered) outerColor = m_style.OuterHovered.TintColor;
        
        float outerRadius = m_style.OuterRadius;
        float innerRadius = m_style.InnerRadius;
        
        // Position circle at left edge, vertically centered
        glm::vec2 center = {
            m_AllottedGeometry.absolutePosition().x + outerRadius,
            m_AllottedGeometry.absolutePosition().y + m_AllottedGeometry.size().y * 0.5f
        };

        // Simplified circle drawing (using rounded rect with full radius)
        glm::vec4 rect = {
            center.x - outerRadius, center.y - outerRadius,
            outerRadius * 2.0f, outerRadius * 2.0f
        };
        
        context.renderer.drawRoundedRect(rect, outerColor, outerRadius);
        
        // Draw Inner Circle (Selection)
        if (m_isSelected) {
            glm::vec4 innerColor = m_style.InnerSelected.TintColor;
            glm::vec4 innerRect = {
                center.x - innerRadius, center.y - innerRadius,
                innerRadius * 2.0f, innerRadius * 2.0f
            };
            context.renderer.drawRoundedRect(innerRect, innerColor, innerRadius);
        }
        
        // Content (Label)
        SCompoundWidget::onPaint(context);
    }

private:
    std::shared_ptr<RadioButtonGroup> m_group;
    FRadioButtonStyle m_style; // Changed from pointer to object
    FOnSelected m_onSelected;
    bool m_isSelected = false;
    bool m_isHovered = false;
    bool m_isPressed = false;
};

// Implementation of RadioButtonGroup::setSelected
inline void RadioButtonGroup::setSelected(SRadioButton* button) {
    if (m_selected && m_selected != button) {
        m_selected->setSelectedInternal(false);
    }
    m_selected = button;
    if (button) {
        button->setSelectedInternal(true);
    }
}

} // namespace Engivix::UI





