#include "SBreadcrumb.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"

namespace Engivix::UI {

    // Set path
    SBreadcrumb& SBreadcrumb::setPath(const std::vector<FBreadcrumbItem>& items) {
        m_items = items;
        updateLayout();
        return *this;
    }
    
    SBreadcrumb& SBreadcrumb::setPath(const std::vector<std::string>& labels) {
        m_items.clear();
        for (const auto& l : labels) {
            m_items.push_back(FBreadcrumbItem(l));
        }
        updateLayout();
        return *this;
    }
    
    // Build path from string with delimiter
    SBreadcrumb& SBreadcrumb::setPathString(const std::string& path, char delimiter) {
        m_items.clear();
        std::string current;
        for (char c : path) {
            if (c == delimiter) {
                if (!current.empty()) {
                    m_items.push_back(FBreadcrumbItem(current));
                    current.clear();
                }
            } else {
                current += c;
            }
        }
        if (!current.empty()) {
            m_items.push_back(FBreadcrumbItem(current));
        }
        updateLayout();
        return *this;
    }
    
    // Add item
    SBreadcrumb& SBreadcrumb::push(const std::string& label) {
        m_items.push_back(FBreadcrumbItem(label));
        updateLayout();
        return *this;
    }
    
    SBreadcrumb& SBreadcrumb::push(const std::string& id, const std::string& label) {
        m_items.push_back(FBreadcrumbItem(id, label));
        updateLayout();
        return *this;
    }
    
    // Remove last item
    SBreadcrumb& SBreadcrumb::pop() {
        if (!m_items.empty()) {
            m_items.pop_back();
            updateLayout();
        }
        return *this;
    }
    
    // Navigate to index (removes items after)
    void SBreadcrumb::navigateTo(int index) {
        if (index >= 0 && index < static_cast<int>(m_items.size()) - 1) {
            m_items.resize(index + 1);
            updateLayout();
        }
    }
    
    // Style
    SBreadcrumb& SBreadcrumb::style(const FBreadcrumbStyle& s) { m_style = s; updateLayout(); return *this; }
    SBreadcrumb& SBreadcrumb::style(const FBreadcrumbStyle* s) { if(s) m_style = *s; updateLayout(); return *this; }
    SBreadcrumb& SBreadcrumb::separator(const std::string& sep) { m_style.separator = sep; updateLayout(); return *this; }
    
    // Callback
    SBreadcrumb& SBreadcrumb::onNavigate(std::function<void(int, const FBreadcrumbItem&)> callback) {
        m_onNavigate = callback;
        return *this;
    }

    // Font method is now inline in header

    // --- Layout ---
    glm::vec2 SBreadcrumb::computeDesiredSize() const {
        return {m_totalWidth, m_style.height};
    }
    
    // --- Mouse Input ---
    void SBreadcrumb::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        m_lastMousePos = mouseEvent.position;
        m_hoveredIndex = getItemAtPosition(mouseEvent.position);
    }
    
    void SBreadcrumb::onMouseLeave(const FMouseEvent& mouseEvent) {
        m_hoveredIndex = -1;
    }
    
    FReply SBreadcrumb::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_hoveredIndex >= 0) {
            // Don't trigger for last item (it's the current location)
            if (m_hoveredIndex < static_cast<int>(m_items.size()) - 1) {
                if (m_onNavigate) {
                    m_onNavigate(m_hoveredIndex, m_items[m_hoveredIndex]);
                }
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }
    
    Ref<SWidget> SBreadcrumb::hitTestChildren(const glm::vec2& point) {
        m_lastMousePos = point;
        if (containsPoint(point)) {
            return AsShared();
        }
        return nullptr;
    }
    
    // --- Painting ---
    void SBreadcrumb::onPaint(const PaintContext& context) const {
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        if (!fr || m_items.empty()) return;
        
        const auto& geo = m_AllottedGeometry;
        float x = geo.absolutePosition().x;
        float textY = geo.absolutePosition().y + (m_style.height + TextUtils::getAscent(fr)) / 2 - 2;
        
        for (size_t i = 0; i < m_items.size(); ++i) {
            const auto& item = m_items[i];
            bool isLast = (i == m_items.size() - 1);
            bool isHovered = (static_cast<int>(i) == m_hoveredIndex) && !isLast;
            
            float itemWidth = m_itemWidths[i];
            
            if (isHovered) {
                glm::vec4 hoverRect = {x, geo.absolutePosition().y, itemWidth, m_style.height};
                context.renderer.drawRoundedRect(hoverRect, m_style.BackgroundHovered, 3.0f);
            }
            
            glm::vec4 textColor = isLast ? m_style.ActiveColor : (isHovered ? m_style.TextHovered : m_style.TextColor);
            
            float textX = x + m_style.itemPadding;
            TextUtils::drawText(context.renderer, fr, item.label, textX, textY, textColor);
            
            x += itemWidth;
            
            if (!isLast) {
                textX = x;
                TextUtils::drawText(context.renderer, fr, m_style.separator, textX, textY, m_style.SeparatorColor);
                x += TextUtils::measureTextWidth(fr, m_style.separator);
            }
        }
    }

    void SBreadcrumb::updateLayout() {
        m_itemWidths.clear();
        m_totalWidth = 0;
        
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        if (!fr) return;
        
        float sepWidth = TextUtils::measureTextWidth(fr, m_style.separator);
        
        for (size_t i = 0; i < m_items.size(); ++i) {
            float width = TextUtils::measureTextWidth(fr, m_items[i].label);
            width += m_style.itemPadding * 2;
            
            m_itemWidths.push_back(width);
            m_totalWidth += width;
            
            if (i < m_items.size() - 1) {
                m_totalWidth += sepWidth;
            }
        }
    }
    
    int SBreadcrumb::getItemAtPosition(const glm::vec2& pos) const {
        const auto& geo = m_AllottedGeometry;
        if (pos.y < geo.absolutePosition().y || pos.y > geo.absolutePosition().y + m_style.height) {
            return -1;
        }
        
        float x = geo.absolutePosition().x;
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        float sepWidth = TextUtils::measureTextWidth(fr, m_style.separator);
        
        for (size_t i = 0; i < m_items.size(); ++i) {
            float itemEnd = x + m_itemWidths[i];
            if (pos.x >= x && pos.x < itemEnd) {
                return static_cast<int>(i);
            }
            x = itemEnd + sepWidth;
        }
        
        return -1;
    }
    
    bool SBreadcrumb::containsPoint(const glm::vec2& point) const {
        const auto& geo = m_AllottedGeometry;
        return point.x >= geo.absolutePosition().x && point.x <= geo.absolutePosition().x + m_totalWidth &&
               point.y >= geo.absolutePosition().y && point.y <= geo.absolutePosition().y + m_style.height;
    }

} // namespace Engivix::UI



