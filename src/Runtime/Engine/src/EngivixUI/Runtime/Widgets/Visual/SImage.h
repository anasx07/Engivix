#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Utilities/AssetTracker.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Runtime/Data/Attribute.h"

namespace Engivix::UI {

// SImage - displays a static image, 9-slice sprite, or SDF icon
class SImage : public SLeafWidget {
public:
    SImage& brush(const FBrush& b) {
        m_brush = b;
        m_tint = b.TintColor;
        m_corners = b.Corners;
        if (b.Type == EBrushType::Icon && !b.IconName.empty()) {
            iconName(b.IconName, b.IconSize);
        }
        if (b.NineSliceBorders.horizontal() > 0 || b.NineSliceBorders.vertical() > 0) {
            borders(b.NineSliceBorders.Left, b.NineSliceBorders.Top, b.NineSliceBorders.Right, b.NineSliceBorders.Bottom);
        }
        if (b.TextureSize.x > 0 && b.TextureSize.y > 0) {
            m_textureSize = b.TextureSize;
        }
        return *this;
    }

    SImage& texture(unsigned int texId) {
        m_texture = toTextureHandle(texId);
        return *this;
    }
    
    // TextureHandle overload for Vulkan/backend-agnostic textures
    SImage& texture(TextureHandle tex) {
        m_texture = tex;
        return *this;
    }

    SImage& iconName(const std::string& name, int requestedSize = 32) {
        m_iconName = name;
        m_requestedSize = requestedSize;
        const auto& iconData = IconLibrary::get().getIcon(name, requestedSize);
        if (iconData.isValid) {
            m_texture = toTextureHandle(IconLibrary::get().getAtlasTexture(requestedSize));
            m_uvRect = {iconData.uvMin.x, iconData.uvMin.y, 
                        iconData.uvMax.x - iconData.uvMin.x, 
                        iconData.uvMax.y - iconData.uvMin.y};
        }
        return *this;
    }

    const std::string& getIconName() const { return m_iconName; }

    SImage& borders(float left, float top, float right, float bottom) {
        m_borderLeft = left;
        m_borderTop = top;
        m_borderRight = right;
        m_borderBottom = bottom;
        return *this;
    }

    SImage& textureSize(const glm::vec2& s) {
        m_textureSize = s;
        return *this;
    }
    
    SImage& size(const glm::vec2& s) {
        if (m_size != s) {
            m_size = s;
            invalidateLayout();
            bumpHierarchyGeneration();
        }
        return *this;
    }
    SImage& size(float s) { return size({s, s}); }
    SImage& size(float x, float y) { return size({x, y}); }
    SImage& width(float w) { return size({w, m_size.y}); }
    SImage& height(float h) { return size({m_size.x, h}); }
    
    SImage& padding(const FMargin& m) { SWidget::padding(m); return *this; }
    SImage& padding(float uniform) { return padding(FMargin(uniform)); }
    SImage& padding(float h, float v) { return padding(FMargin(h, v)); }
    SImage& padding(float l, float t, float r, float b) { return padding(FMargin(l, t, r, b)); }

    SImage& p(const FMargin& m) { return padding(m); }
    SImage& p(float val) { return padding(val); }
    SImage& p(float h, float v) { return padding(h, v); }
    SImage& p(float l, float t, float r, float b) { return padding(l, t, r, b); }
    
    SImage& tint(const glm::vec4& c) {
        m_tint = c;
        return *this;
    }

    SImage& tint(const TAttribute<glm::vec4>& attr) {
        m_tintAttr = attr;
        if (attr.IsBound()) m_tint = attr.Get();
        return *this;
    }
    
    SImage& color(const glm::vec4& c) { return tint(c); }
    SImage& color(const TAttribute<glm::vec4>& attr) { return tint(attr); }
    
    SImage& uvRect(const glm::vec4& uv) {
        m_uvRect = uv;
        return *this;
    }
    
    // Alias for uvRect
    SImage& uv(const glm::vec4& uv) { return uvRect(uv); }
    
    enum class EImageScaleMode {
        Stretch, // Fills area, ignoring aspect ratio
        Fit,     // Shows entire image (letterbox/pillarbox)
        Fill,    // Fills area by cropping (Cover)
        Center,  // Centers image at original size
        Tile     // Repeats texture
    };

    SImage& scaleMode(EImageScaleMode mode) {
        m_scaleMode = mode;
        return *this;
    }

    SImage& stretch() { return scaleMode(EImageScaleMode::Stretch); }
    SImage& fit() { return scaleMode(EImageScaleMode::Fit); }
    SImage& fill() { return scaleMode(EImageScaleMode::Fill); }
    SImage& center() { return scaleMode(EImageScaleMode::Center); }
    SImage& tile() { return scaleMode(EImageScaleMode::Tile); }

    // If true, suppress error when texture is null (for viewport use)
    SImage& allowNullTexture(bool allow) {
        m_allowNull = allow;
        return *this;
    }

    virtual SImage& cornerRadius(float radius) override {
        m_corners.uniform(radius);
        return *this;
    }

    virtual SImage& cornerShape(CornerShape shape, float radius) override {
        m_corners.uniform(shape, radius);
        return *this;
    }

    virtual SImage& cornerSpec(const CornerSpec& spec) override {
        m_corners = spec;
        return *this;
    }

    virtual SImage& rounded() override { return cornerRadius(Radius::Rounded); }
    virtual SImage& pill() override { return cornerRadius(Radius::Pill); }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        return m_size;
    }

    virtual glm::vec2 computeContentSize() const override {
        return m_size;
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        if (m_texture == nullptr && !m_iconName.empty()) {
            const auto& iconData = IconLibrary::get().getIcon(m_iconName, m_requestedSize);
            if (iconData.isValid) {
                const_cast<SImage*>(this)->m_texture = toTextureHandle(IconLibrary::get().getAtlasTexture(m_requestedSize));
                const_cast<SImage*>(this)->m_uvRect = {iconData.uvMin.x, iconData.uvMin.y, 
                                                       iconData.uvMax.x - iconData.uvMin.x, 
                                                       iconData.uvMax.y - iconData.uvMin.y};
            }
        }

        if (m_texture == nullptr) {
            return;
        }
        
        const auto& cs = getComputedStyle();
        float opacity = cs.tryGetAs<float>(StylePropertyIds::Opacity).value_or(1.0f);
        FMargin padding = cs.tryGetAs<FMargin>(StylePropertyIds::Padding).value_or(FMargin(0));
        float scale = m_AllottedGeometry.scale();
        FMargin scaledPadding = padding * scale;

        glm::vec2 pos = m_AllottedGeometry.absolutePosition();
        glm::vec2 size = m_AllottedGeometry.size();
        
        // Apply padding
        pos.x += scaledPadding.Left;
        pos.y += scaledPadding.Top;
        size.x -= (scaledPadding.Left + scaledPadding.Right);
        size.y -= (scaledPadding.Top + scaledPadding.Bottom);
        size = glm::max(size, glm::vec2(0.0f));

        glm::vec4 drawRect = {pos.x, pos.y, size.x, size.y};
        glm::vec4 uvRect = m_uvRect;

        if (m_size.x > 0 && m_size.y > 0) {
            float imgW = m_size.x;
            float imgH = m_size.y;
            float areaW = size.x;
            float areaH = size.y;

            switch (m_scaleMode) {
                case EImageScaleMode::Fit: {
                    float aspect = imgW / imgH;
                    if (imgW / areaW > imgH / areaH) {
                        float newH = areaW / aspect;
                        drawRect.y += (areaH - newH) * 0.5f;
                        drawRect.w = newH;
                    } else {
                        float newW = areaH * aspect;
                        drawRect.x += (areaW - newW) * 0.5f;
                        drawRect.z = newW;
                    }
                    break;
                }
                case EImageScaleMode::Fill: {
                    float aspect = imgW / imgH;
                    float areaAspect = areaW / areaH;
                    if (aspect > areaAspect) {
                        // Image is wider than area - crop horizontally
                        float visibleW = imgH * areaAspect;
                        float uvW = (visibleW / imgW) * m_uvRect.z;
                        uvRect.x = m_uvRect.x + (m_uvRect.z - uvW) * 0.5f;
                        uvRect.z = uvW;
                    } else {
                        // Image is taller than area - crop vertically
                        float visibleH = imgW / areaAspect;
                        float uvH = (visibleH / imgH) * m_uvRect.w;
                        uvRect.y = m_uvRect.y + (m_uvRect.w - uvH) * 0.5f;
                        uvRect.w = uvH;
                    }
                    break;
                }
                case EImageScaleMode::Center: {
                    drawRect.z = imgW * scale;
                    drawRect.w = imgH * scale;
                    drawRect.x = pos.x + (areaW - drawRect.z) * 0.5f;
                    drawRect.y = pos.y + (areaH - drawRect.w) * 0.5f;
                    break;
                }
                case EImageScaleMode::Stretch:
                default:
                    break;
            }
        }
        
        glm::vec4 finalTint = m_tintAttr.IsBound() ? m_tintAttr.Get() : m_tint;
        finalTint.a *= opacity;

        // 9-Slice Sprite Rendering
        if (m_borderLeft > 0.0f || m_borderTop > 0.0f || m_borderRight > 0.0f || m_borderBottom > 0.0f) {
            float x = drawRect.x;
            float y = drawRect.y;
            float w = drawRect.z;
            float h = drawRect.w;

            float uLeft = m_borderLeft / m_textureSize.x;
            float uRight = 1.0f - (m_borderRight / m_textureSize.x);
            float vTop = m_borderTop / m_textureSize.y;
            float vBottom = 1.0f - (m_borderBottom / m_textureSize.y);

            float destCenterX = x + m_borderLeft;
            float destCenterY = y + m_borderTop;
            float destCenterW = std::max(0.0f, w - m_borderLeft - m_borderRight);
            float destCenterH = std::max(0.0f, h - m_borderTop - m_borderBottom);

            // 9 slices
            context.renderer.drawTexturedRect({x, y, m_borderLeft, m_borderTop}, {0, 0, uLeft, vTop}, m_texture, finalTint);
            context.renderer.drawTexturedRect({destCenterX, y, destCenterW, m_borderTop}, {uLeft, 0, uRight - uLeft, vTop}, m_texture, finalTint);
            context.renderer.drawTexturedRect({x + w - m_borderRight, y, m_borderRight, m_borderTop}, {uRight, 0, 1.0f - uRight, vTop}, m_texture, finalTint);

            context.renderer.drawTexturedRect({x, destCenterY, m_borderLeft, destCenterH}, {0, vTop, uLeft, vBottom - vTop}, m_texture, finalTint);
            context.renderer.drawTexturedRect({destCenterX, destCenterY, destCenterW, destCenterH}, {uLeft, vTop, uRight - uLeft, vBottom - vTop}, m_texture, finalTint);
            context.renderer.drawTexturedRect({x + w - m_borderRight, destCenterY, m_borderRight, destCenterH}, {uRight, vTop, 1.0f - uRight, vBottom - vTop}, m_texture, finalTint);

            context.renderer.drawTexturedRect({x, y + h - m_borderBottom, m_borderLeft, m_borderBottom}, {0, vBottom, uLeft, 1.0f - vBottom}, m_texture, finalTint);
            context.renderer.drawTexturedRect({destCenterX, y + h - m_borderBottom, destCenterW, m_borderBottom}, {uLeft, vBottom, uRight - uLeft, 1.0f - vBottom}, m_texture, finalTint);
            context.renderer.drawTexturedRect({x + w - m_borderRight, y + h - m_borderBottom, m_borderRight, m_borderBottom}, {uRight, vBottom, 1.0f - uRight, 1.0f - vBottom}, m_texture, finalTint);
            return;
        }

        if (m_corners.isSharp()) {
            glm::vec4 snappedRect = {
                std::round(drawRect.x),
                std::round(drawRect.y),
                std::round(drawRect.z),
                std::round(drawRect.w)
            };
            context.renderer.drawTexturedRect(snappedRect, uvRect, m_texture, finalTint);
        } else {
            context.renderer.drawTexturedShape(drawRect, uvRect, m_texture, m_corners, finalTint);
        }
    }

protected:
    FBrush m_brush;
    TextureHandle m_texture = nullptr;
    std::string m_iconName = "";
    int m_requestedSize = 32;
    TAttribute<glm::vec4> m_tintAttr;
    glm::vec2 m_size = {100.0f, 100.0f};
    glm::vec2 m_textureSize = {100.0f, 100.0f};
    glm::vec4 m_tint = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 m_uvRect = {0.0f, 0.0f, 1.0f, 1.0f};
    float m_borderLeft = 0.0f;
    float m_borderTop = 0.0f;
    float m_borderRight = 0.0f;
    float m_borderBottom = 0.0f;
    EImageScaleMode m_scaleMode = EImageScaleMode::Stretch;
    CornerSpec m_corners;
    bool m_allowNull = false;
};

} // namespace Engivix::UI




