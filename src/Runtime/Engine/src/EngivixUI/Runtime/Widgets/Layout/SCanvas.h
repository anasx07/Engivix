#pragma once

#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Geometry/LayoutUtils.h"
#include <vector>
#include <deque>

namespace Engivix::UI {

// Slot for canvas with absolute positioning
// Derives from Slot to enable covariant return types in SCanvas::addSlot
struct CanvasSlot : public Slot, public TSlotFluentAPI<CanvasSlot> {
    USING_SLOT_FLUENT_API(CanvasSlot)
    
    glm::vec2 Position = {0, 0};    // Absolute position within canvas
    glm::vec2 Size = {100, 100};    // Explicit size (0 = use desired size, unless specified)
    int ZOrder = 0;                  // Draw order (higher = on top)
    
    // Fluent setters
    CanvasSlot& position(const glm::vec2& p) { Position = p; return *this; }
    CanvasSlot& position(float x, float y) { Position = {x, y}; return *this; }
    CanvasSlot& pos(float x, float y) { return position(x, y); }
    CanvasSlot& size(const glm::vec2& s) { Size = s; return *this; }
    CanvasSlot& size(float w, float h) { Size = {w, h}; return *this; }
    CanvasSlot& zOrder(int z) { ZOrder = z; return *this; }
};

// Absolute positioning container - children placed at explicit coordinates
class SCanvas : public SPanel {
public:
    SCanvas& clipToBounds(bool clip) {
        m_clipToBounds = clip;
        return *this;
    }
    
    // Generic override
    virtual CanvasSlot& addSlot() override {
        m_slots.push_back(CanvasSlot{});
        m_slots.back().Owner = this;
        return m_slots.back();
    }

    CanvasSlot& addSlot(Ref<SWidget> widget) {
        m_slots.push_back(CanvasSlot{});
        auto& slot = m_slots.back();
        slot.Owner = this;
        slot.widget = widget;
        if (widget) addChild(widget);
        return slot;
    }

    // Classic overload
    void addSlot(Ref<SWidget> widget, glm::vec2 pos, glm::vec2 size = {0, 0}) {
        CanvasSlot slot;
        slot.widget = widget;
        slot.Position = pos;
        slot.Size = size;
        slot.ZOrder = (int)m_slots.size();
        m_slots.push_back(slot);
        if (widget) addChild(widget);
    }

    // Modern Operator << for shorthand additions
    template<typename TDerived>
    TDerived& addWidget(this TDerived& self, Ref<SWidget> widget) {
        self.addSlot(widget);
        return self;
    }

    // Modern Operator << for shorthand additions
    template<typename TArg>
    const SCanvas& operator<<(TArg&& arg) const {
        if constexpr (std::is_convertible_v<TArg, Ref<SWidget>>) {
            const_cast<SCanvas*>(this)->addSlot(std::forward<TArg>(arg));
        } else if constexpr (std::is_same_v<std::decay_t<TArg>, CanvasSlot>) {
            m_slots.push_back(std::forward<TArg>(arg));
            if (arg.widget) const_cast<SCanvas*>(this)->addChild(arg.widget);
        }
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        const auto& cs = getComputedStyle();
        FMargin padding = cs.tryGetAs<FMargin>(StylePropertyIds::Padding).value_or(FMargin(0));

        // Canvas size is typically set externally, but compute max extent
        glm::vec2 maxExtent = {0, 0};
        for (const auto& slot : m_slots) {
            if (!slot.widget) continue;
            glm::vec2 size = slot.Size.x > 0 ? slot.Size : slot.widget->computeDesiredSize();
            maxExtent.x = std::max(maxExtent.x, slot.Position.x + size.x);
            maxExtent.y = std::max(maxExtent.y, slot.Position.y + size.y);
        }

        maxExtent.x += padding.horizontal();
        maxExtent.y += padding.vertical();

        return maxExtent;
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        
        const auto& cs = getComputedStyle();
        FMargin padding = cs.tryGetAs<FMargin>(StylePropertyIds::Padding).value_or(FMargin(0));

        Geometry contentGeo = allottedGeometry;
        contentGeo.render.absolutePosition.x = allottedGeometry.absolutePosition().x + padding.Left;
        contentGeo.render.absolutePosition.y = allottedGeometry.absolutePosition().y + padding.Top;
        contentGeo.render.size.x = std::max(0.0f, allottedGeometry.size().x - padding.horizontal());
        contentGeo.render.size.y = std::max(0.0f, allottedGeometry.size().y - padding.vertical());
        contentGeo.render.isValid = true;
        contentGeo.lifecycle = WidgetLifecycle::LayoutValid;

        // Convert slots to inputs
        std::vector<LayoutUtils::FCanvasItemInput> inputs;
        inputs.reserve(m_slots.size());
        
        for (int i = 0; i < (int)m_slots.size(); ++i) {
            const auto& slot = m_slots[i];
            if (!slot.widget) continue;

            LayoutUtils::FCanvasItemInput input;
            input.Index = i;
            input.Position = slot.Position;
            input.Size = slot.Size;
            input.DesiredSize = slot.widget->getDesiredSize(); // Use cached desired size if available
            
            inputs.push_back(input);
        }
        
        // solveCanvasLayout uses parentGeo.render.absolutePosition as the coordinate base.
        // By passing contentGeo, absolute positions in slots will be relative to padding origin.
        auto results = LayoutUtils::solveCanvasLayout(inputs, contentGeo);
        
        for (const auto& res : results) {
            auto& slot = m_slots[res.Index];
            
            Geometry childGeo;
            childGeo.render.absolutePosition = {res.Frame.x, res.Frame.y};
            childGeo.render.size = {res.Frame.width, res.Frame.height};
            childGeo.render.scale = allottedGeometry.scale();
            childGeo.render.isValid = true;
            childGeo.lifecycle = WidgetLifecycle::LayoutValid;

            slot.widget->arrangeChildren(childGeo);
        }
    }

    virtual void onPaint(const PaintContext& context) const override {
        // Optionally clip children to canvas bounds
        if (m_clipToBounds) {
            const auto& cs = getComputedStyle();
            FMargin padding = cs.tryGetAs<FMargin>(StylePropertyIds::Padding).value_or(FMargin(0));

            glm::vec4 clipRect = {
                m_AllottedGeometry.absolutePosition().x + padding.Left,
                m_AllottedGeometry.absolutePosition().y + padding.Top,
                std::max(0.0f, m_AllottedGeometry.size().x - padding.horizontal()),
                std::max(0.0f, m_AllottedGeometry.size().y - padding.vertical())
            };
            context.pushClipRect(clipRect);
        }
        
        // Sort by ZOrder and paint
        std::vector<size_t> indices(m_slots.size());
        for (size_t i = 0; i < indices.size(); ++i) indices[i] = i;
        std::sort(indices.begin(), indices.end(), [this](size_t a, size_t b) {
            return m_slots[a].ZOrder < m_slots[b].ZOrder;
        });
        
        for (size_t idx : indices) {
            if (m_slots[idx].widget) {
                m_slots[idx].widget->onPaint(context);
            }
        }
        
        if (m_clipToBounds) {
            context.popClipRect();
        }
    }

    virtual bool shouldYogaRecurseChildren() const override { return false; }

private:
    // Use deque instead of vector for reference stability
    mutable std::deque<CanvasSlot> m_slots;
    bool m_clipToBounds = false;
};

} // namespace Engivix::UI




