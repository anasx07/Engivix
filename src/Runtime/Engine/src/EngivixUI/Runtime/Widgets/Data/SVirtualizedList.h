#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "HotReload/WidgetPool.h"
#include "EngivixUI/Runtime/Core/Styles/DataStyles.h"
#include <functional>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// FVirtualListStyle now in Core/Styles/DataStyles.h

// ============================================================================
// SVirtualizedList - High-performance list for large datasets
// Only renders visible items using widget pooling
// ============================================================================
template<typename TData>
class SVirtualizedList : public SCompoundWidget {
public:
    using BindFunc = std::function<void(int index, const TData& data, PaintContext& context, const glm::vec4& rect)>;
    
    SVirtualizedList() = default;
    
    // Set data source
    SVirtualizedList& setData(const std::vector<TData>& data) {
        m_data = &data;
        m_selectedIndex = -1;
        updateScrollBounds();
        return *this;
    }
    SVirtualizedList& data(const std::vector<TData>& d) { return setData(d); }
    
    SVirtualizedList& setData(const std::vector<TData>* data) {
        m_data = data;
        m_selectedIndex = -1;
        updateScrollBounds();
        return *this;
    }
    SVirtualizedList& data(const std::vector<TData>* d) { return setData(d); }
    
    // Bind function - called to render each visible item
    SVirtualizedList& onBindItem(BindFunc func) {
        m_bindFunc = func;
        return *this;
    }
    SVirtualizedList& onBind(BindFunc func) { return onBindItem(func); }
    
    // Simple text binding (if data is string-convertible)
    SVirtualizedList& onBindText(std::function<std::string(int, const TData&)> textFunc) {
        m_textFunc = textFunc;
        return *this;
    }
    SVirtualizedList& onText(std::function<std::string(int, const TData&)> textFunc) { return onBindText(textFunc); }
    
    // Selection
    int getSelectedIndex() const { return m_selectedIndex; }
    
    const TData* getSelectedItem() const {
        if (m_data && m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_data->size())) {
            return &(*m_data)[m_selectedIndex];
        }
        return nullptr;
    }
    
    void selectIndex(int index) {
        if (m_data && index >= -1 && index < static_cast<int>(m_data->size())) {
            m_selectedIndex = index;
            if (m_onSelectionChanged) {
                m_onSelectionChanged(index, index >= 0 ? &(*m_data)[index] : nullptr);
            }
        }
    }
    
    // Scroll to index
    void scrollToIndex(int index) {
        if (!m_data || index < 0 || index >= static_cast<int>(m_data->size())) return;
        
        float itemTop = index * m_style.RowHeight;
        float itemBottom = itemTop + m_style.RowHeight;
        
        if (itemTop < m_scrollOffset) {
            m_scrollOffset = itemTop;
        } else if (itemBottom > m_scrollOffset + m_height) {
            m_scrollOffset = itemBottom - m_height;
        }
        clampScroll();
    }
    
    // Size
    SVirtualizedList& size(float w, float h) { m_width = w; m_height = h; updateScrollBounds(); return *this; }
    SVirtualizedList& rowHeight(float h) { m_style.RowHeight = h; updateScrollBounds(); return *this; }
    
    // Style setter - unified fluent API (no more pointer overload)
    SVirtualizedList& style(const FVirtualListStyle& s) { m_style = s; return *this; }
    
    // Callbacks
    SVirtualizedList& onSelectionChanged(std::function<void(int, const TData*)> callback) {
        m_onSelectionChanged = callback;
        return *this;
    }
    SVirtualizedList& onChanged(std::function<void(int, const TData*)> callback) { return onSelectionChanged(callback); }
    SVirtualizedList& onChanged(std::function<void(int)> callback) {
        m_onSelectionChanged = [callback](int idx, const TData*) { callback(idx); };
        return *this;
    }
    
    SVirtualizedList& onItemDoubleClick(std::function<void(int, const TData&)> callback) {
        m_onItemDoubleClick = callback;
        return *this;
    }
    
    // Font
    SVirtualizedList& font(std::shared_ptr<IFontRenderer> fr) { m_fontRenderer = std::move(fr); return *this; }
    
    // Stats
    size_t getItemCount() const { return m_data ? m_data->size() : 0; }
    size_t getVisibleCount() const { return static_cast<size_t>(std::ceil(m_height / m_style.RowHeight)) + 1; }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        return {m_width, m_height};
    }
    
    // --- Mouse Input ---
    // --- Mouse Input ---
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        m_lastMousePos = mouseEvent.position;
        m_hoveredIndex = getIndexAtPosition(mouseEvent.position);
    }
    
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override {
        m_hoveredIndex = -1;
    }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            int index = getIndexAtPosition(mouseEvent.position);
            if (index >= 0 && m_data && index < static_cast<int>(m_data->size())) {
                selectIndex(index);
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override {
        m_scrollOffset -= scrollEvent.deltaY * m_style.RowHeight * 2;
        clampScroll();
        return FReply::Handled();
    }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        m_lastMousePos = point;
        if (containsPoint(point)) {
            return shared_from_this();
        }
        return nullptr;
    }
    
    // --- Keyboard ---
    virtual bool isFocusable() const override { return true; }
    
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        if (!m_data || m_data->empty()) return FReply::Unhandled();
        int count = static_cast<int>(m_data->size());
        
        EKeys key = keyEvent.key;
        if (key == EKeys::Down) { // Down
            selectIndex(std::min(m_selectedIndex + 1, count - 1));
            scrollToIndex(m_selectedIndex);
            return FReply::Handled();
        }
        
        if (key == EKeys::Up) { // Up
            selectIndex(std::max(m_selectedIndex - 1, 0));
            scrollToIndex(m_selectedIndex);
            return FReply::Handled();
        }
        
        if (key == EKeys::PageUp) { // PageUp
            selectIndex(std::max(m_selectedIndex - 10, 0));
            scrollToIndex(m_selectedIndex);
            return FReply::Handled();
        }
        
        if (key == EKeys::PageDown) { // PageDown
            selectIndex(std::min(m_selectedIndex + 10, count - 1));
            scrollToIndex(m_selectedIndex);
            return FReply::Handled();
        }
        
        if (key == EKeys::Home) { // Home
            selectIndex(0);
            scrollToIndex(0);
            return FReply::Handled();
        }
        if (key == EKeys::End || key == (EKeys)269) { // End
            selectIndex(static_cast<int>(m_data->size()) - 1);
            scrollToIndex(m_selectedIndex);
            return FReply::Handled();
        }
        
        return FReply::Unhandled();
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_AllottedGeometry;
        
        // Background
        glm::vec4 bgRect = {geo.absolutePosition.x, geo.absolutePosition.y,
                           geo.absolutePosition.x + m_width, geo.absolutePosition.y + m_height};
        context.renderer.drawRoundedRect(bgRect, m_style.BackgroundColor, m_style.CornerRadius);
        context.renderer.drawRoundedRectOutline(bgRect, m_style.BorderColor, m_style.CornerRadius, 1.0f);
        
        if (!m_data || m_data->empty()) return;
        
        // Calculate visible range
        int firstVisible = static_cast<int>(m_scrollOffset / m_style.RowHeight);
        int lastVisible = static_cast<int>((m_scrollOffset + m_height) / m_style.RowHeight) + 1;
        firstVisible = std::max(0, firstVisible);
        lastVisible = std::min(lastVisible, static_cast<int>(m_data->size()));
        
        float contentWidth = m_width - m_style.ScrollbarWidth - m_style.Padding * 2;
        
        // Draw visible rows
        for (int i = firstVisible; i < lastVisible; ++i) {
            float rowY = geo.absolutePosition.y + (i * m_style.RowHeight) - m_scrollOffset;
            
            // Skip if outside bounds
            if (rowY + m_style.RowHeight < geo.absolutePosition.y || rowY > geo.absolutePosition.y + m_height) {
                continue;
            }
            
            glm::vec4 rowRect = {
                geo.absolutePosition.x + m_style.Padding,
                rowY,
                geo.absolutePosition.x + m_style.Padding + contentWidth,
                rowY + m_style.RowHeight
            };
            
            // Row background
            glm::vec4 rowColor;
            if (i == m_selectedIndex) {
                rowColor = m_style.RowSelectedColor;
            } else if (i == m_hoveredIndex) {
                rowColor = m_style.RowHoveredColor;
            } else {
                rowColor = (i % 2 == 0) ? m_style.RowEvenColor : m_style.RowOddColor;
            }
            context.renderer.drawRect(rowRect, rowColor);
            
            // Draw item content
            if (m_bindFunc) {
                PaintContext mutableContext = context;
                m_bindFunc(i, (*m_data)[i], mutableContext, rowRect);
            } else if (m_textFunc && m_fontRenderer) {
                // Default text rendering
                std::string text = m_textFunc(i, (*m_data)[i]);
                float textX = rowRect.x + 8;
                float textY = rowRect.y + (m_style.RowHeight + m_fontRenderer->getAscent()) / 2 - 2;
                
                for (char c : text) {
                    const auto* cd = m_fontRenderer->getCharData(c);
                    if (!cd) continue;
                    if (textX + cd->xAdvance > rowRect.z - 8) break; // Clip
                    
                    glm::vec4 charRect = {textX + cd->x0, textY + cd->y0, cd->x1 - cd->x0, cd->y1 - cd->y0};
                    glm::vec4 uvRect = {cd->u0, cd->v0, cd->u1 - cd->u0, cd->v1 - cd->v0};
                    context.renderer.drawTexturedRect(charRect, uvRect, m_fontRenderer->getAtlasTexture(), m_style.TextColor, true);
                    textX += cd->xAdvance;
                }
            }
        }
        
        // Scrollbar
        if (m_data->size() * m_style.RowHeight > m_height) {
            drawScrollbar(context, bgRect);
        }
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
    }

private:
    void updateScrollBounds() {
        m_maxScroll = m_data ? std::max(0.0f, m_data->size() * m_style.RowHeight - m_height) : 0.0f;
        clampScroll();
    }
    
    void clampScroll() {
        m_scrollOffset = std::clamp(m_scrollOffset, 0.0f, m_maxScroll);
    }
    
    int getIndexAtPosition(const glm::vec2& pos) const {
        const auto& geo = m_AllottedGeometry;
        if (pos.x < geo.absolutePosition.x || pos.x > geo.absolutePosition.x + m_width - m_style.ScrollbarWidth ||
            pos.y < geo.absolutePosition.y || pos.y > geo.absolutePosition.y + m_height) {
            return -1;
        }
        
        float relY = pos.y - geo.absolutePosition.y + m_scrollOffset;
        int index = static_cast<int>(relY / m_style.RowHeight);
        
        if (m_data && index >= 0 && index < static_cast<int>(m_data->size())) {
            return index;
        }
        return -1;
    }
    
    bool containsPoint(const glm::vec2& point) const {
        const auto& geo = m_AllottedGeometry;
        return point.x >= geo.absolutePosition.x && point.x <= geo.absolutePosition.x + m_width &&
               point.y >= geo.absolutePosition.y && point.y <= geo.absolutePosition.y + m_height;
    }
    
    void drawScrollbar(const PaintContext& context, const glm::vec4& bounds) const {
        float totalHeight = m_data->size() * m_style.RowHeight;
        float viewRatio = m_height / totalHeight;
        float thumbHeight = std::max(20.0f, viewRatio * m_height);
        float thumbY = (m_scrollOffset / m_maxScroll) * (m_height - thumbHeight);
        
        float scrollX = bounds.z - m_style.ScrollbarWidth - 2;
        
        // Track
        glm::vec4 trackRect = {scrollX, bounds.y + 2, scrollX + m_style.ScrollbarWidth, bounds.w - 2};
        context.renderer.drawRoundedRect(trackRect, m_style.ScrollbarColor, m_style.ScrollbarWidth / 2);
        
        // Thumb
        glm::vec4 thumbRect = {scrollX, bounds.y + 2 + thumbY, scrollX + m_style.ScrollbarWidth, bounds.y + 2 + thumbY + thumbHeight};
        context.renderer.drawRoundedRect(thumbRect, m_style.ScrollbarThumbColor, m_style.ScrollbarWidth / 2);
    }

    const std::vector<TData>* m_data = nullptr;
    int m_selectedIndex = -1;
    int m_hoveredIndex = -1;
    
    float m_width = 300.0f;
    float m_height = 400.0f;
    float m_scrollOffset = 0.0f;
    float m_maxScroll = 0.0f;
    
    FVirtualListStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    mutable glm::vec2 m_lastMousePos{0, 0};
    
    BindFunc m_bindFunc;
    std::function<std::string(int, const TData&)> m_textFunc;
    std::function<void(int, const TData*)> m_onSelectionChanged;
    std::function<void(int, const TData&)> m_onItemDoubleClick;
    
    static inline FVirtualListStyle s_defaultStyle;
};

// ============================================================================
// Convenience alias for string lists
// ============================================================================
using SStringList = SVirtualizedList<std::string>;

} // namespace Engivix::UI





