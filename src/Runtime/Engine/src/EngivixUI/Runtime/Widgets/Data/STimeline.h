#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "../Visual/SBadge.h"
#include <string>
#include <vector>

namespace Engivix::UI {

// ============================================================================
// ETimelineOrientation
// ============================================================================
enum class ETimelineOrientation {
    Vertical,
    Horizontal
};

// ============================================================================
// STimeline - Event timeline
// ============================================================================
class STimeline : public SCompoundWidget {
public:
    struct Event {
        std::string time;
        std::string title;
        std::string description;
        glm::vec4 color = {0.3f, 0.6f, 0.9f, 1.0f};
        bool isMajor = false; // Larger dot?
    };

    void construct() {
        if (m_constructed) return;
        m_constructed = true;
        rebuild();
    }
    
    // Configuration
    STimeline& orientation(ETimelineOrientation o) { m_orientation = o; return *this; }
    STimeline& alternateSides(bool alt) { m_alternate = alt; return *this; } // Only for Vertical
    STimeline& font(std::shared_ptr<IFontRenderer> fr) { m_fontRenderer = std::move(fr); return *this; }
    
    // Data
    STimeline& addEvent(const std::string& time, const std::string& title, 
                       const std::string& desc = "", const glm::vec4& color = {0.3f, 0.6f, 0.9f, 1.0f}) {
        m_events.push_back({time, title, desc, color});
        return *this;
    }

    // --- Lifecycle ---
    virtual glm::vec2 computeDesiredSize() const override {
        const_cast<STimeline*>(this)->construct();
        return SCompoundWidget::computeDesiredSize();
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        const_cast<STimeline*>(this)->construct();
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

private:
    void rebuild() {
        if (m_orientation == ETimelineOrientation::Vertical) {
            rebuildVertical();
        } else {
            rebuildHorizontal();
        }
    }
    
    void rebuildVertical() {
        auto mainCol = Engivix::UI::VStack().spacing(0.0f); // Spacing handled by items
        
        for (size_t i = 0; i < m_events.size(); ++i) {
            const auto& evt = m_events[i];
            
            auto row = Engivix::UI::HStack();
            
            // Layout:  [Time] [Line+Dot] [Content]
            
            // 1. Time Column
            auto timeLabel = Engivix::UI::Label(evt.time).color({0.7f, 0.7f, 0.7f, 1.0f});
            if (m_fontRenderer) timeLabel.font(m_fontRenderer);
            auto timeCol = Engivix::UI::Box().w(80.0f).p(0, 0, 10, 0).content(timeLabel);
            
            *row << timeCol;
            
            // 2. Line/Dot Column
            auto lineWidget = CreateRef<STimelineNode>();
            lineWidget->color(evt.color)
                      .isLast(i == m_events.size() - 1)
                      .lineColor({0.3f, 0.3f, 0.35f, 1.0f});
            
            auto lineCol = Engivix::UI::Box().w(20.0f).content(lineWidget);
            *row << lineCol;
            
            // 3. Content Column - wrapped in colored background
            auto contentCol = Engivix::UI::VStack().spacing(2.0f);
            
            // Use dark text for light backgrounds
            glm::vec4 textColor = {0.1f, 0.1f, 0.15f, 1.0f};
            glm::vec4 descColor = {0.2f, 0.2f, 0.25f, 0.9f};
            
            auto title = Engivix::UI::Label(evt.title).color(textColor);
            if (m_fontRenderer) title.font(m_fontRenderer);
            *contentCol << title;
            
            if (!evt.description.empty()) {
                auto desc = Engivix::UI::Label(evt.description).color(descColor);
                if (m_fontRenderer) desc.font(m_fontRenderer);
                *contentCol << desc;
            }
            
            auto contentBg = Engivix::UI::Border()
                .color(evt.color)
                .cornerRadius(4.0f)
                .p(8, 6)
                .content(contentCol);
            
            // Add with Padding
            *row << Engivix::UI::hSlot().p(10, 0, 0, 12)[contentBg];
            
            *mainCol << row;
        }
        
        setContent(mainCol);
    }

    void rebuildHorizontal() {
        // Simpler implementation for now
        auto mainRow = Engivix::UI::HStack().spacing(0);
        
        for (size_t i = 0; i < m_events.size(); ++i) {
            const auto& evt = m_events[i];
            
            auto col = Engivix::UI::VStack();
            
            // Time
            auto time = Engivix::UI::Label(evt.time).color({0.7f, 0.7f, 0.7f, 1.0f});
            if (m_fontRenderer) time.font(m_fontRenderer);
            *col << time;
            
            // Dot/Line
            auto lineWidget = CreateRef<STimelineNode>();
            lineWidget->color(evt.color).horizontal(true).isLast(i == m_events.size()-1);
            
            auto dotBox = Engivix::UI::Box().h(20.0f).content(lineWidget);
            *col << dotBox;
            
            // Content
            auto title = Engivix::UI::Label(evt.title);
            if (m_fontRenderer) title.font(m_fontRenderer);
            *col << title;
            
            *mainRow << Engivix::UI::hSlot().p(0, 0, 20, 0)[col];
        }
        setContent(mainRow);
    }
    
    // Internal widget to draw the connection line and dot
    class STimelineNode : public SLeafWidget {
    public:
        STimelineNode& color(glm::vec4 c) { m_color = c; return *this; }
        STimelineNode& lineColor(glm::vec4 c) { m_lineColor = c; return *this; }
        STimelineNode& isLast(bool last) { m_isLast = last; return *this; }
        STimelineNode& horizontal(bool h) { m_isHorizontal = h; return *this; }
        
        virtual glm::vec2 computeDesiredSize() const override {
            return {20.0f, 20.0f}; // Min size, will expand
        }
        
        virtual void onPaint(const PaintContext& context) const override {
            const auto& geo = m_AllottedGeometry;
            float x = geo.absolutePosition.x;
            float y = geo.absolutePosition.y;
            float w = geo.size.x;
            float h = geo.size.y;
            
            float dotSize = 10.0f;
            float cx = x + w/2;
            float cy = y + (m_isHorizontal ? h/2 : 10.0f); // Vertical: top align roughly
            
            // Draw Line
            if (!m_isLast) {
                glm::vec4 lineRect;
                float lineWidth = 2.0f;
                // We want line to connect to next node.
                // Since this node is just the wrapper for the dot, 'h' is the height of this node.
                // In vertical layout, this node expands to fill the row height?
                // Actually this is wrapped in a Box with heightOverride(20) ?? No, only horizontal.
                // In Vertical rebuild: `lineCol->setContent(lineWidget)`. lineCol has NO height override.
                // So lineWidget (SLeafWidget) fills available height of the row.
                
                if (m_isHorizontal) {
                    // Draw horizontal line to the right
                    // x, y, w, h
                    lineRect = {cx, cy - lineWidth/2, (x + w) - cx + 50.0f, lineWidth}; 
                    // +50 hack was likely to reach next item. Ideally we rely on layout.
                    // But for now let's just make it draw a reasonable length line.
                    // Actually, if we use {x, y, w, h}, the 3rd arg is width.
                    // Old code: {cx, cy-1, x+w+50, cy+1} -> Width was x+w+50 which is massive.
                    
                    // Correct: Start at cx, width is remaining space + overlap
                    lineRect = {cx, cy - lineWidth/2, w/2 + 20.0f, lineWidth}; 
                } else {
                    // Vertical line downwards
                    // Start at cy, width 2, height is remaining h + overlap
                    // Width is 3rd arg. Height is 4th.
                    // Old code: {cx-1, cy, cx+1, y+h+10} -> Width was cx+1 (huge). Height was y+h+10 (huge).
                    
                    // Correct:
                    lineRect = {cx - lineWidth/2, cy, lineWidth, h - (cy - y) + 20.0f}; 
                }
                context.renderer.drawRect(lineRect, m_lineColor);
            }
            
            // Draw Dot
            // context.renderer.drawRoundedRect expects {x, y, w, h}
            glm::vec4 dotRect = {cx - dotSize/2, cy - dotSize/2, dotSize, dotSize};
            context.renderer.drawRoundedRect(dotRect, m_color, dotSize/2);
            
            // Inner white dot
            context.renderer.drawRoundedRect({cx - 2, cy - 2, 4.0f, 4.0f}, {1,1,1,0.5f}, 2);
        }
        
    private:
        glm::vec4 m_color;
        glm::vec4 m_lineColor = {0.3f, 0.3f, 0.35f, 1.0f};
        bool m_isLast = false;
        bool m_isHorizontal = false;
    };

    std::vector<Event> m_events;
    ETimelineOrientation m_orientation = ETimelineOrientation::Vertical;
    bool m_alternate = false;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    bool m_constructed = false;
};

} // namespace Engivix::UI





