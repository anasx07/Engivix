#pragma once

#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"

namespace Engivix::UI {

// SSprite - 9-slice sprite wrapper powered by composable FBrush SImage
class SSprite : public SImage {
public:
    SSprite& texture(unsigned int texId) { SImage::texture(texId); return *this; }
    SSprite& texture(TextureHandle tex) { SImage::texture(tex); return *this; }
    SSprite& size(const glm::vec2& s) { SImage::size(s); return *this; }
    SSprite& tint(const glm::vec4& c) { SImage::tint(c); return *this; }
    SSprite& borders(float left, float top, float right, float bottom) { SImage::borders(left, top, right, bottom); return *this; }
    SSprite& textureSize(const glm::vec2& s) { SImage::textureSize(s); return *this; }
};

} // namespace Engivix::UI




