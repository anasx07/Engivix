#pragma once

#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Core/Styles/LayoutStyles.h"
#include <functional>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// FAccordionStyle now in Core/Styles/LayoutStyles.h

// ============================================================================
// FAccordionSection - Single expandable section
// ============================================================================
struct FAccordionSection {
    std::string id;
    std::string title;
    Ref<SWidget> content;
    bool expanded = false;
    bool enabled = true;
    
    // Animation state
    float animProgress = 0.0f;  // 0=collapsed, 1=expanded
    float contentHeight = 0.0f; // Cached content height
    
    FAccordionSection() = default;
    FAccordionSection(const std::string& t, Ref<SWidget> c)
        : id(t), title(t), content(c) {}
    FAccordionSection(const std::string& i, const std::string& t, Ref<SWidget> c)
        : id(i), title(t), content(c) {}
};

// ============================================================================
// SAccordion - Collapsible sections widget
// ============================================================================
class SAccordion : public SPanel {
public:
    SAccordion() {
        m_dummySlot.Owner = this;
    }

    // Add section
    SAccordion& addSection(const std::string& title, Ref<SWidget> content) {
        FAccordionSection section(title, content);
        if (content) {
             content->setParent(this);
        }
        m_sections.push_back(section);
        return *this;
    }
    
    // ... (rest of addSection overloads omitted from diff context if possible, but replace_file_content needs contiguous block. I'll just insert constructor at top of public)

    // SPanel Interface
    template<typename TDerived>
    TDerived& operator<<(this TDerived& self, Ref<SWidget> widget) {
        return self;
    }
    
    SAccordion& addSection(const std::string& id, const std::string& title, Ref<SWidget> content) {
        FAccordionSection section(id, title, content);
        if (content) {
             content->setParent(this);
        }
        m_sections.push_back(section);
        return *this;
    }
    
    // Access sections
    std::vector<FAccordionSection>& getSections() { return m_sections; }
    
    FAccordionSection* getSection(const std::string& id) {
        for (auto& s : m_sections) {
            if (s.id == id) return &s;
        }
        return nullptr;
    }
    
    // Expand/collapse
    void expandSection(const std::string& id) {
        for (auto& s : m_sections) {
            if (s.id == id) {
                s.expanded = true;
                if (m_exclusive) {
                    collapseAllExcept(id);
                }
            }
        }
    }
    
    void collapseSection(const std::string& id) {
        for (auto& s : m_sections) {
            if (s.id == id) s.expanded = false;
        }
    }
    
    void toggleSection(const std::string& id) {
        for (auto& s : m_sections) {
            if (s.id == id) {
                s.expanded = !s.expanded;
                if (s.expanded && m_exclusive) {
                    collapseAllExcept(id);
                }
            }
        }
    }
    
    void expandAll() { for (auto& s : m_sections) s.expanded = true; }
    void collapseAll() { for (auto& s : m_sections) s.expanded = false; }
    
    // Exclusive mode (only one open at a time)
    SAccordion& exclusive(bool e) { m_exclusive = e; return *this; }
    
    // Animation
    SAccordion& animationSpeed(float speed) { m_animSpeed = speed; return *this; }
    
    // Size
    SAccordion& width(float w) { m_width = w; return *this; }
    
    // Style setter - unified fluent API (no more pointer overload)
    SAccordion& style(const FAccordionStyle& s) { m_style = s; return *this; }
    
    // Callback
    SAccordion& onSectionChanged(std::function<void(const std::string&, bool)> callback) {
        m_onSectionChanged = callback;
        return *this;
    }
    
    // Font
    SAccordion& font(std::shared_ptr<IFontRenderer> fr) { m_fontRenderer = std::move(fr); return *this; }
    
    // SPanel Interface
    template<typename TDerived>
    TDerived& operator<<(this TDerived& self, Ref<SWidget> widget) {
        return self;
    }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        float height = 0;
        for (const auto& section : m_sections) {
            height += m_style.HeaderHeight;
            if (section.expanded || section.animProgress > 0) {
                height += section.contentHeight * section.animProgress;
            }
            height += m_style.SectionSpacing;
        }
        return {m_width, height};
    }
    
    // --- Tick (for animation) ---
    virtual void onTick(float deltaTime) override {
        bool needsLayout = false;
        
        for (auto& section : m_sections) {
            float target = section.expanded ? 1.0f : 0.0f;
            if (section.animProgress != target) {
                if (section.animProgress < target) {
                    section.animProgress = std::min(section.animProgress + deltaTime * m_animSpeed, 1.0f);
                } else {
                    section.animProgress = std::max(section.animProgress - deltaTime * m_animSpeed, 0.0f);
                }
                needsLayout = true;
            }
        }
        
        if (needsLayout) {
            invalidateLayout();
        }
        
        // Tick content
        for (auto& section : m_sections) {
            if (section.content && section.animProgress > 0) {
                section.content->onTick(deltaTime);
            }
        }
    }
    
    // --- Mouse Input ---
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        m_lastMousePos = mouseEvent.position;
        m_hoveredSection = getSectionAtPosition(mouseEvent.position);
    }
    
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override {
        m_hoveredSection = -1;
    }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            int headerIdx = getHeaderAtPosition(mouseEvent.position);
            if (headerIdx >= 0 && headerIdx < static_cast<int>(m_sections.size())) {
                auto& section = m_sections[headerIdx];
                if (section.enabled) {
                    toggleSection(section.id);
                    if (m_onSectionChanged) {
                        m_onSectionChanged(section.id, section.expanded);
                    }
                }
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        m_lastMousePos = point;
        if (!containsPoint(point)) return nullptr;
        
        const auto& geo = m_AllottedGeometry;
        float y = geo.absolutePosition.y;

        for (auto& section : m_sections) {
            y += m_style.HeaderHeight;

             if (section.content && section.animProgress > 0) {
                 float visibleHeight = section.contentHeight * section.animProgress;
                 
                 // Check if point is in the VISIBLE content area
                 if (point.y >= y && point.y < y + visibleHeight) {
                      auto result = section.content->hitTestChildren(point);
                      if (result) return result;
                 }
                 y += visibleHeight;
             }
             
             y += m_style.SectionSpacing;
        }
        return shared_from_this();
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_AllottedGeometry;
        float y = geo.absolutePosition.y;
        
        for (size_t i = 0; i < m_sections.size(); ++i) {
            const auto& section = m_sections[i];
            
            // Header
            glm::vec4 headerRect = {geo.absolutePosition.x, y, m_width, m_style.HeaderHeight};
            
            glm::vec4 headerColor = (static_cast<int>(i) == m_hoveredSection) ? 
                m_style.HeaderHovered : m_style.HeaderColor;
            
            bool isFirst = (i == 0);
            bool isLast = (i == m_sections.size() - 1) && section.animProgress < 0.01f;
            
            context.renderer.drawRoundedRect(headerRect, headerColor, m_style.CornerRadius);
            // context.renderer.drawRoundedRect(headerRect, m_style.BorderColor, m_style.CornerRadius); // Disable border for now
            
            // Arrow indicator
            {
                std::string arrowStr = section.expanded ? "v" : ">";
                float arrowX = std::round(geo.absolutePosition.x + 10.0f);
                float ascent = TextUtils::getAscent(m_fontRenderer);
                float arrowY = std::round(y + (m_style.HeaderHeight + ascent) / 2.0f - 2.0f);
                
                TextUtils::drawText(context.renderer, m_fontRenderer, arrowStr, arrowX, arrowY, m_style.ArrowColor);
            }
            
            // Title text
            {
                float textX = std::round(geo.absolutePosition.x + 30.0f);
                float ascent = TextUtils::getAscent(m_fontRenderer);
                float textY = std::round(y + (m_style.HeaderHeight + ascent) / 2.0f - 2.0f);
                
                TextUtils::drawText(context.renderer, m_fontRenderer, section.title, textX, textY, m_style.TextColor);
            }
            
            y += m_style.HeaderHeight;
            
            // Content (if expanding/expanded)
            if (section.animProgress > 0 && section.content) {
                float visibleHeight = section.contentHeight * section.animProgress;
                
                glm::vec4 contentRect = {geo.absolutePosition.x, y, m_width, visibleHeight};
                context.renderer.drawRect(contentRect, m_style.ContentColor);
                
                // Draw content (clipped by animProgress)
                if (section.animProgress > 0.01f) {
                    context.pushClipRect(contentRect);
                    
                    PaintContext childContext = context;
                    childContext.parentGeometry = section.content->getAllottedGeometry();
                    section.content->onPaint(childContext);
                    
                    context.popClipRect();
                }
                
                y += visibleHeight;
            }
            
            y += m_style.SectionSpacing;
        }
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        
        float y = allottedGeometry.absolutePosition.y;
        
        for (auto& section : m_sections) {
            y += m_style.HeaderHeight;
            
            if (section.content) {
                // Calculate content height
                glm::vec2 contentSize = section.content->computeDesiredSize();
                section.contentHeight = contentSize.y + m_style.ContentPadding.vertical();
                
                // Arrange content
                Geometry contentGeo;
                contentGeo.absolutePosition = {
                    allottedGeometry.absolutePosition.x + m_style.ContentPadding.Left,
                    y + m_style.ContentPadding.Top
                };
                contentGeo.size = {
                    m_width - m_style.ContentPadding.horizontal(),
                    contentSize.y
                };
                contentGeo.scale = allottedGeometry.scale;
                
                section.content->arrangeChildren(contentGeo);
                
                if (section.expanded || section.animProgress > 0) {
                    y += section.contentHeight * section.animProgress;
                }
            }
            
            y += m_style.SectionSpacing;
        }
    }

private:
    void collapseAllExcept(const std::string& keepOpen) {
        for (auto& s : m_sections) {
            if (s.id != keepOpen) s.expanded = false;
        }
    }
    
    int getSectionAtPosition(const glm::vec2& pos) const {
        const auto& geo = m_AllottedGeometry;
        float y = geo.absolutePosition.y;
        
        for (size_t i = 0; i < m_sections.size(); ++i) {
            const auto& section = m_sections[i];
            float sectionHeight = m_style.HeaderHeight;
            if (section.animProgress > 0) {
                sectionHeight += section.contentHeight * section.animProgress;
            }
            
            if (pos.y >= y && pos.y < y + sectionHeight) {
                return static_cast<int>(i);
            }
            
            y += sectionHeight + m_style.SectionSpacing;
        }
        return -1;
    }
    
    int getHeaderAtPosition(const glm::vec2& pos) const {
        const auto& geo = m_AllottedGeometry;
        float y = geo.absolutePosition.y;
        
        for (size_t i = 0; i < m_sections.size(); ++i) {
            const auto& section = m_sections[i];
            
            if (pos.y >= y && pos.y < y + m_style.HeaderHeight) {
                return static_cast<int>(i);
            }
            
            y += m_style.HeaderHeight;
            if (section.animProgress > 0) {
                y += section.contentHeight * section.animProgress;
            }
            y += m_style.SectionSpacing;
        }
        return -1;
    }
    
    bool containsPoint(const glm::vec2& point) const {
        const auto& geo = m_AllottedGeometry;
        glm::vec2 size = computeDesiredSize();
        return point.x >= geo.absolutePosition.x && point.x <= geo.absolutePosition.x + size.x &&
               point.y >= geo.absolutePosition.y && point.y <= geo.absolutePosition.y + size.y;
    }

    std::vector<FAccordionSection> m_sections;
    float m_width = 300.0f;
    bool m_exclusive = false;  // Only one section open at a time
    float m_animSpeed = 5.0f;  // Animation speed
    
    int m_hoveredSection = -1;
    mutable glm::vec2 m_lastMousePos{0, 0};
    
    FAccordionStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    std::function<void(const std::string&, bool)> m_onSectionChanged;
    
    static inline FAccordionStyle s_defaultStyle;
    
    Slot m_dummySlot;
};

} // namespace Engivix::UI





