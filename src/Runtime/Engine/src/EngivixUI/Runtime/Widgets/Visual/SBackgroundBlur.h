#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
// #include "Engine/Graphics/Shader.h" // Removed for backend agnosticism

namespace Engivix::UI {

class SBackgroundBlur : public SCompoundWidget {
public:
    void construct() {
        // No-op for now in backend-agnostic version
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_AllottedGeometry;
        glm::vec4 rect = {
            geo.absolutePosition().x, geo.absolutePosition().y,
            geo.size().x, geo.size().y
        };

        glm::vec4 tint = {0.1f, 0.1f, 0.1f, 0.5f};
        context.renderer.drawBlurredRect(rect, tint, 0.5f, 0.0f);

        SCompoundWidget::onPaint(context);
    }

private:
    // Ref<Shader> m_blurShader;
};

} // namespace Engivix::UI




