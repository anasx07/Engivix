#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <algorithm>

namespace Engivix::UI {

enum class EStretch {
    None,           // No scaling
    Fill,           // Fill the space, may distort aspect ratio
    ScaleToFit,     // Scale uniformly to fit, preserving aspect ratio
    ScaleToFill,    // Scale uniformly to fill, may crop
    ScaleDown,      // Only scale down, never up
    UserSpecified   // Use explicit scale
};

// SScaleBox - Scales its content to fit the available space
// Similar to Unreal's SScaleBox
class SScaleBox : public SCompoundWidget {
public:
    SScaleBox& stretch(EStretch s) {
        m_stretch = s;
        return *this;
    }
    
    SScaleBox& stretchDirection(bool scaleDownOnly) {
        m_scaleDownOnly = scaleDownOnly;
        return *this;
    }
    
    SScaleBox& userSpecifiedScale(float scale) {
        m_userScale = scale;
        return *this;
    }

    SScaleBox& operator[](Ref<SWidget> content) {
        setContent(content);
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (m_content) {
            return m_content->computeDesiredSize();
        }
        return {0, 0};
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        
        if (!m_content) return;
        
        glm::vec2 childDesired = m_content->computeDesiredSize();
        if (childDesired.x <= 0 || childDesired.y <= 0) {
            m_content->arrangeChildren(allottedGeometry);
            return;
        }
        
        float availW = allottedGeometry.size().x;
        float availH = allottedGeometry.size().y;
        float scaleX = availW / childDesired.x;
        float scaleY = availH / childDesired.y;
        
        float finalScale = 1.0f;
        glm::vec2 finalSize = childDesired;
        
        switch (m_stretch) {
            case EStretch::None:
                finalScale = 1.0f;
                break;
                
            case EStretch::Fill:
                // Stretch to fill, may distort
                finalSize = {availW, availH};
                finalScale = 1.0f;
                break;
                
            case EStretch::ScaleToFit:
                finalScale = std::min(scaleX, scaleY);
                if (m_scaleDownOnly && finalScale > 1.0f) finalScale = 1.0f;
                finalSize = childDesired * finalScale;
                break;
                
            case EStretch::ScaleToFill:
                finalScale = std::max(scaleX, scaleY);
                if (m_scaleDownOnly && finalScale > 1.0f) finalScale = 1.0f;
                finalSize = childDesired * finalScale;
                break;
                
            case EStretch::ScaleDown:
                finalScale = std::min({scaleX, scaleY, 1.0f});
                finalSize = childDesired * finalScale;
                break;
                
            case EStretch::UserSpecified:
                finalScale = m_userScale;
                finalSize = childDesired * finalScale;
                break;
        }
        
        // Center the scaled content
        float offsetX = (availW - finalSize.x) / 2.0f;
        float offsetY = (availH - finalSize.y) / 2.0f;
        
        Geometry childGeo;
        childGeo.render.absolutePosition = allottedGeometry.absolutePosition() + glm::vec2(offsetX, offsetY);
        childGeo.render.size = finalSize;
        childGeo.render.scale = allottedGeometry.scale() * finalScale;
        
        m_currentScale = finalScale;
        m_content->arrangeChildren(childGeo);
    }
    
    float getCurrentScale() const { return m_currentScale; }

private:
    EStretch m_stretch = EStretch::ScaleToFit;
    bool m_scaleDownOnly = false;
    float m_userScale = 1.0f;
    mutable float m_currentScale = 1.0f;
};

} // namespace Engivix::UI




