#pragma once

#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Data/Attribute.h"

namespace Engivix::UI {

// SIcon - icon wrapper powered by composable FBrush SImage
class SIcon : public SImage {
public:
    SIcon() {
        SImage::size({16.0f, 16.0f});
    }

    SIcon& texture(unsigned int texId) { SImage::texture(texId); return *this; }
    SIcon& texture(TextureHandle tex) { SImage::texture(tex); return *this; }
    SIcon& iconName(const std::string& name, int requestedSize = 32) { SImage::iconName(name, requestedSize); return *this; }
    SIcon& iconSize(int s) {
        if (!m_iconName.empty()) {
            SImage::iconName(m_iconName, s);
        }
        SImage::size({(float)s, (float)s});
        return *this;
    }
    SIcon& size(float s) { SImage::size({s, s}); return *this; }
    SIcon& sizeVec(const glm::vec2& s) { SImage::size(s); return *this; }
    SIcon& size(const glm::vec2& s) { SImage::size(s); return *this; }
    SIcon& size(float x, float y) { SImage::size({x, y}); return *this; }
    SIcon& color(const glm::vec4& c) { SImage::tint(c); return *this; }
    SIcon& color(float r, float g, float b, float a = 1.0f) { SImage::tint({r, g, b, a}); return *this; }
    SIcon& color(const TAttribute<glm::vec4>& attr) {
        SImage::tint(attr);
        return *this;
    }
    SIcon& uv(const glm::vec2& min, const glm::vec2& max) { SImage::uvRect({min.x, min.y, max.x - min.x, max.y - min.y}); return *this; }

    SIcon& center() { SImage::center(); return *this; }
    SIcon& fit() { SImage::fit(); return *this; }
    SIcon& fill() { SImage::fill(); return *this; }
    SIcon& stretch() { SImage::stretch(); return *this; }
    SIcon& scaleMode(EImageScaleMode mode) { SImage::scaleMode(mode); return *this; }

    virtual glm::vec2 computeDesiredSize() const override { return m_size; }
    virtual glm::vec2 computeContentSize() const override { return m_size; }

    void setWidthOverride(float w) { SImage::width(w); }
    void setHeightOverride(float h) { SImage::height(h); }

    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override { return nullptr; }
};

} // namespace Engivix::UI
