#include "SColorPicker.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

    SColorPicker& SColorPicker::style(const FColorPickerStyle& s) {
        m_style = s;
        return *this;
    }
    
    // Set color (RGB)
    SColorPicker& SColorPicker::color(const glm::vec4& rgb) {
        m_color = rgb;
        m_hsv = rgbToHsv(rgb);
        return *this;
    }

    // Size
    SColorPicker& SColorPicker::size(float w, float h) { m_width = w; m_height = h; return *this; }
    
    // Show/hide components
    SColorPicker& SColorPicker::showAlpha(bool show) { m_showAlpha = show; return *this; }
    SColorPicker& SColorPicker::showHex(bool show) { m_showHex = show; return *this; }
    SColorPicker& SColorPicker::showPreview(bool show) { m_showPreview = show; return *this; }
    
    // Callback
    SColorPicker& SColorPicker::onColorChanged(std::function<void(const glm::vec4&)> callback) {
        m_onColorChanged = callback;
        return *this;
    }

    // Font method is now inline in header

    // Two-way binding to TProperty<glm::vec4>
    SColorPicker& SColorPicker::bindColor(TProperty<glm::vec4>& property) {
        // Property -> Widget
        m_bindingHandle = property.SubscribeAndCall([this](glm::vec4 v) {
            if (m_color != v) {
                m_color = v;
                m_hsv = rgbToHsv(v);
            }
        });
        // Widget -> Property
        m_boundProperty = &property;
        return *this;
    }
    
    // --- Layout ---
    glm::vec2 SColorPicker::computeContentSize() const {
        float totalHeight = m_height;
        if (m_showAlpha) totalHeight += m_style.AlphaBarHeight + 5;
        if (m_showPreview) totalHeight += 30;
        return {m_width, totalHeight};
    }
    
    // --- Mouse Input ---
    // --- Mouse Input ---
    FReply SColorPicker::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            updateDragTarget(mouseEvent.position);
            if (m_dragTarget != EDragTarget::None) {
                updateColorFromMouse(mouseEvent.position);
                return FReply::Handled().capture();
            }
        }
        return FReply::Unhandled();
    }
    
    FReply SColorPicker::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            bool wasDragging = (m_dragTarget != EDragTarget::None);
            m_dragTarget = EDragTarget::None;
            if (wasDragging) {
                return FReply::Handled().release();
            }
        }
        return FReply::Unhandled();
    }
    
    void SColorPicker::onMouseCaptureLost() {
        m_dragTarget = EDragTarget::None;
    }
    
    void SColorPicker::onDrag(const glm::vec2& pos) {
        m_lastMousePos = pos;
        if (m_dragTarget != EDragTarget::None) {
            updateColorFromMouse(pos);
        }
    }
    
    void SColorPicker::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        m_lastMousePos = mouseEvent.position;
    }
    
    Ref<SWidget> SColorPicker::hitTestChildren(const glm::vec2& point) {
        m_lastMousePos = point;
        if (containsPoint(point)) {
            return shared_from_this();
        }
        return nullptr;
    }
    
    // --- Painting ---
    void SColorPicker::onPaint(const PaintContext& context) const {
        float x = context.parentGeometry.absolutePosition().x;
        float y = context.parentGeometry.absolutePosition().y;
        
        // Calculate areas
        float svWidth = m_width - m_style.HueBarWidth - 10;
        float svHeight = m_height;
        
        glm::vec4 svRect = {x, y, svWidth, svHeight};
        glm::vec4 hueRect = {x + svWidth + 5, y, m_style.HueBarWidth, svHeight};
        
        // Draw SV gradient square
        drawSVSquare(context, svRect);
        
        // Draw hue bar
        drawHueBar(context, hueRect);
        
        // Draw SV selector
        float selectorX = x + m_hsv.s * svWidth;
        float selectorY = y + (1.0f - m_hsv.v) * svHeight;
        drawSelector(context, {selectorX, selectorY});
        
        // Draw hue selector
        float hueY = y + (m_hsv.h / 360.0f) * svHeight;
        drawHueSelector(context, glm::vec2(x + svWidth + 5 + m_style.HueBarWidth / 2, hueY));
        
        float currentY = y + svHeight + 5;
        
        // Alpha bar
        if (m_showAlpha) {
            glm::vec4 alphaRect = {x, currentY, m_width, m_style.AlphaBarHeight};
            drawAlphaBar(context, alphaRect);
            
            float alphaX = x + m_color.a * m_width;
            drawAlphaSelector(context, glm::vec2(alphaX, currentY + m_style.AlphaBarHeight / 2));
            
            currentY += m_style.AlphaBarHeight + 5;
        }
        
        // Preview
        if (m_showPreview) {
            glm::vec4 previewRect = {x, currentY, 50.0f, 25.0f};
            
            // Checkerboard for alpha
            drawCheckerboard(context, previewRect);
            
            // Color overlay
            context.renderer.drawRect(previewRect, m_color);
            context.renderer.drawRoundedRectOutline(previewRect, m_style.Border.TintColor, 2.0f);
            
            // Hex text
            std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
            if (fr && m_showHex) {
                std::string hex = rgbToHex(m_color);
                float textX = x + 60;
                float ascent = TextUtils::getAscent(fr);
                float textY = currentY + 4 + ascent;
                
                TextUtils::drawText(context.renderer, fr, hex, textX, textY, {1, 1, 1, 1});
            }
        }
    }
    
    void SColorPicker::onArrangeChildren(const Geometry& allottedGeometry) {
        m_AllottedGeometry = allottedGeometry;
    }

    void SColorPicker::updateDragTarget(const glm::vec2& pos) {
        const auto& geo = m_AllottedGeometry;
        float x = geo.absolutePosition().x;
        float y = geo.absolutePosition().y;
        float svWidth = m_width - m_style.HueBarWidth - 10;
        
        // SV square
        if (pos.x >= x && pos.x <= x + svWidth && pos.y >= y && pos.y <= y + m_height) {
            m_dragTarget = EDragTarget::SV;
            return;
        }
        
        // Hue bar
        if (pos.x >= x + svWidth + 5 && pos.x <= x + m_width && pos.y >= y && pos.y <= y + m_height) {
            m_dragTarget = EDragTarget::Hue;
            return;
        }
        
        // Alpha bar
        if (m_showAlpha) {
            float alphaY = y + m_height + 5;
            if (pos.x >= x && pos.x <= x + m_width && pos.y >= alphaY && pos.y <= alphaY + m_style.AlphaBarHeight) {
                m_dragTarget = EDragTarget::Alpha;
                return;
            }
        }
        
        m_dragTarget = EDragTarget::None;
    }
    
    void SColorPicker::updateColorFromMouse(const glm::vec2& pos) {
        const auto& geo = m_AllottedGeometry;
        float x = geo.absolutePosition().x;
        float y = geo.absolutePosition().y;
        float svWidth = m_width - m_style.HueBarWidth - 10;
        
        if (m_dragTarget == EDragTarget::SV) {
            float sx = (svWidth > 0.0f) ? std::clamp((pos.x - x) / svWidth, 0.0f, 1.0f) : 0.0f;
            float vy = (m_height > 0.0f) ? std::clamp(1.0f - (pos.y - y) / m_height, 0.0f, 1.0f) : 0.0f;
            m_hsv.s = sx;
            m_hsv.v = vy;
        } else if (m_dragTarget == EDragTarget::Hue) {
            m_hsv.h = (m_height > 0.0f) ? std::clamp((pos.y - y) / m_height * 360.0f, 0.0f, 359.99f) : 0.0f;
        } else if (m_dragTarget == EDragTarget::Alpha) {
            m_hsv.a = (m_width > 0.0f) ? std::clamp((pos.x - x) / m_width, 0.0f, 1.0f) : 1.0f;
        }
        
        m_color = hsvToRgb(m_hsv);
        glm::vec4 outColor = m_useHDR ? getHDRColor() : m_color;
        
        // Push to bound property
        if (m_boundProperty) {
            m_boundProperty->Set(outColor);
        }
        if (m_onColorChanged) {
            m_onColorChanged(outColor);
        }
    }
    
    bool SColorPicker::containsPoint(const glm::vec2& point) const {
        return m_AllottedGeometry.contains(point);
    }
    
    void SColorPicker::drawSVSquare(const PaintContext& context, const glm::vec4& rect) const {
        // Draw base hue color
        glm::vec4 hueColor = hsvToRgb({m_hsv.h, 1.0f, 1.0f, 1.0f});
        context.renderer.drawRect(rect, hueColor);
        
        // White gradient (left to right)
        context.renderer.drawGradientRect(rect, glm::vec4(1.0f, 1.0f, 1.0f, 1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f), IUIRenderer::EGradientType::Horizontal);
        
        // Black gradient (top to bottom)
        context.renderer.drawGradientRect(rect, glm::vec4(0.0f, 0.0f, 0.0f, 0.0f), glm::vec4(0.0f, 0.0f, 0.0f, 1.0f), IUIRenderer::EGradientType::Vertical);
        
        context.renderer.drawRoundedRectOutline(rect, m_style.Border.TintColor, 2.0f, 1.0f);
    }
    
    void SColorPicker::drawHueBar(const PaintContext& context, const glm::vec4& rect) const {
        int steps = 12;
        float stepHeight = rect.w / steps;
        
        for (int i = 0; i < steps; ++i) {
            float h1 = (i * 360.0f / steps);
            float h2 = ((i + 1) * 360.0f / steps);
            
            glm::vec4 c1 = hsvToRgb({h1, 1, 1, 1});
            glm::vec4 c2 = hsvToRgb({h2, 1, 1, 1});
            
            glm::vec4 stepRect = {rect.x, rect.y + i * stepHeight, rect.z, stepHeight};
            glm::vec4 avgColor = (c1 + c2) * 0.5f;
            context.renderer.drawRect(stepRect, avgColor);
        }
        
        context.renderer.drawRoundedRectOutline(rect, m_style.Border.TintColor, 2.0f, 1.0f);
    }
    
    void SColorPicker::drawAlphaBar(const PaintContext& context, const glm::vec4& rect) const {
        drawCheckerboard(context, rect);
        
        // Gradient from transparent to opaque
        glm::vec4 solidColor = m_color;
        solidColor.a = 1.0f;
        glm::vec4 transparentColor = solidColor;
        transparentColor.a = 0.0f;
        context.renderer.drawGradientRect(rect, transparentColor, solidColor, IUIRenderer::EGradientType::Horizontal);
        
        context.renderer.drawRoundedRectOutline(rect, m_style.Border.TintColor, 2.0f, 1.0f);
    }
    
    void SColorPicker::drawCheckerboard(const PaintContext& context, const glm::vec4& rect) const {
        context.renderer.drawRect(rect, {0.4f, 0.4f, 0.4f, 1.0f});
    }
    
    void SColorPicker::drawSelector(const PaintContext& context, const glm::vec2& pos) const {
        glm::vec4 outer = {pos.x - m_style.SelectorRadius, pos.y - m_style.SelectorRadius,
                          m_style.SelectorRadius * 2.0f, m_style.SelectorRadius * 2.0f};
        glm::vec4 inner = {pos.x - m_style.SelectorRadius + 2, pos.y - m_style.SelectorRadius + 2,
                          (m_style.SelectorRadius - 2) * 2.0f, (m_style.SelectorRadius - 2) * 2.0f};
        
        context.renderer.drawRoundedRect(outer, {0, 0, 0, 1}, m_style.SelectorRadius);
        context.renderer.drawRoundedRect(inner, {1, 1, 1, 1}, m_style.SelectorRadius - 2);
    }
    
    void SColorPicker::drawHueSelector(const PaintContext& context, const glm::vec2& pos) const {
        glm::vec4 rect = {pos.x - 3, pos.y - 2, 6.0f, 4.0f};
        context.renderer.drawRect(rect, {1, 1, 1, 1});
    }
    
    void SColorPicker::drawAlphaSelector(const PaintContext& context, const glm::vec2& pos) const {
        glm::vec4 rect = {pos.x - 2, pos.y - 5, 4.0f, 10.0f};
        context.renderer.drawRect(rect, {1, 1, 1, 1});
    }

} // namespace Engivix::UI



