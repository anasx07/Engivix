#include "FSlateDrawElement.h"
#include "FSlateWindowElementList.h"

namespace Engivix::UI {

void FSlateDrawElement::MakeBox(
    FSlateWindowElementList& ElementList,
    uint32_t LayerId,
    const Geometry& PaintGeometry,
    const glm::vec4& Tint,
    const CornerSpec& Corners,
    float BorderWidth,
    const glm::vec4& BorderColor
) {
    glm::vec2 pos = PaintGeometry.absolutePosition();
    glm::vec2 size = PaintGeometry.size();
    MakeBox(ElementList, LayerId, glm::vec4(pos.x, pos.y, size.x, size.y), Tint, Corners, BorderWidth, BorderColor);
}

void FSlateDrawElement::MakeBox(
    FSlateWindowElementList& ElementList,
    uint32_t LayerId,
    const glm::vec4& Rect,
    const glm::vec4& Tint,
    const CornerSpec& Corners,
    float BorderWidth,
    const glm::vec4& BorderColor
) {
    FSlateDrawElement elem;
    elem.Type = ESlateElementType::Box;
    elem.LayerId = LayerId;
    elem.Rect = Rect;
    elem.TintColor = Tint;
    elem.Corners = Corners;
    elem.BorderWidth = BorderWidth;
    elem.BorderColor = BorderColor;
    elem.ClipRect = ElementList.GetCurrentClipRect();
    elem.ClipCornerRadii = ElementList.GetCurrentClipCorners();

    ElementList.AddElement(std::move(elem));
}

void FSlateDrawElement::MakeTexturedBox(
    FSlateWindowElementList& ElementList,
    uint32_t LayerId,
    const glm::vec4& Rect,
    TextureHandle Texture,
    const glm::vec4& UVRect,
    const glm::vec4& Tint,
    const CornerSpec& Corners
) {
    FSlateDrawElement elem;
    elem.Type = ESlateElementType::TexturedBox;
    elem.LayerId = LayerId;
    elem.Rect = Rect;
    elem.Texture = Texture;
    elem.UVRect = UVRect;
    elem.TintColor = Tint;
    elem.Corners = Corners;
    elem.ClipRect = ElementList.GetCurrentClipRect();
    elem.ClipCornerRadii = ElementList.GetCurrentClipCorners();

    ElementList.AddElement(std::move(elem));
}

void FSlateDrawElement::MakeText(
    FSlateWindowElementList& ElementList,
    uint32_t LayerId,
    const glm::vec4& Rect,
    TextureHandle FontAtlas,
    const glm::vec4& UVRect,
    const glm::vec4& Tint,
    const FTextEffectsBase& Effects
) {
    FSlateDrawElement elem;
    elem.Type = ESlateElementType::Text;
    elem.LayerId = LayerId;
    elem.Rect = Rect;
    elem.Texture = FontAtlas;
    elem.UVRect = UVRect;
    elem.TintColor = Tint;
    elem.TextEffects = Effects;
    elem.ClipRect = ElementList.GetCurrentClipRect();
    elem.ClipCornerRadii = ElementList.GetCurrentClipCorners();

    ElementList.AddElement(std::move(elem));
}

void FSlateDrawElement::MakeLines(
    FSlateWindowElementList& ElementList,
    uint32_t LayerId,
    const std::vector<glm::vec2>& Points,
    const glm::vec4& Color,
    float LineWidth
) {
    FSlateDrawElement elem;
    elem.Type = ESlateElementType::Lines;
    elem.LayerId = LayerId;
    elem.LinePoints = Points;
    elem.TintColor = Color;
    elem.LineWidth = LineWidth;
    elem.ClipRect = ElementList.GetCurrentClipRect();
    elem.ClipCornerRadii = ElementList.GetCurrentClipCorners();

    ElementList.AddElement(std::move(elem));
}

void FSlateDrawElement::MakeGradient(
    FSlateWindowElementList& ElementList,
    uint32_t LayerId,
    const glm::vec4& Rect,
    const glm::vec4& StartColor,
    const glm::vec4& EndColor,
    int Orientation,
    CornerSpec Corners
) {
    FSlateDrawElement elem;
    elem.Type = ESlateElementType::Gradient;
    elem.LayerId = LayerId;
    elem.Rect = Rect;
    elem.TintColor = StartColor;
    elem.BorderColor = EndColor; // Reuse BorderColor as EndColor for gradients
    elem.Rotation = static_cast<float>(Orientation);
    elem.Corners = Corners;
    elem.ClipRect = ElementList.GetCurrentClipRect();
    elem.ClipCornerRadii = ElementList.GetCurrentClipCorners();

    ElementList.AddElement(std::move(elem));
}

void FSlateDrawElement::MakeCustom(
    FSlateWindowElementList& ElementList,
    uint32_t LayerId,
    const glm::vec4& Rect,
    std::function<void(IUIRenderer&)> CustomCallback
) {
    FSlateDrawElement elem;
    elem.Type = ESlateElementType::Custom;
    elem.LayerId = LayerId;
    elem.Rect = Rect;
    elem.CustomCallback = std::move(CustomCallback);
    elem.ClipRect = ElementList.GetCurrentClipRect();
    elem.ClipCornerRadii = ElementList.GetCurrentClipCorners();

    ElementList.AddElement(std::move(elem));
}

} // namespace Engivix::UI
