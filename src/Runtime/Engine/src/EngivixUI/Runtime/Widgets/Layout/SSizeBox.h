#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <optional>

namespace Engivix::UI {

// SSizeBox - Forces a specific size on its child widget
// Similar to Unreal's SSizeBox / UMG's Size Box
class SSizeBox : public SCompoundWidget {
public:
    SSizeBox& widthOverride(float w) {
        m_widthOverride = w;
        return *this;
    }
    SSizeBox& w(float val) { return widthOverride(val); }
    
    SSizeBox& heightOverride(float h) {
        m_heightOverride = h;
        return *this;
    }
    SSizeBox& h(float val) { return heightOverride(val); }
    
    SSizeBox& minWidth(float w) {
        m_minWidth = w;
        return *this;
    }
    SSizeBox& minW(float val) { return minWidth(val); }
    
    SSizeBox& maxWidth(float w) {
        m_maxWidth = w;
        return *this;
    }
    SSizeBox& maxW(float val) { return maxWidth(val); }
    
    SSizeBox& minHeight(float h) {
        m_minHeight = h;
        return *this;
    }
    SSizeBox& minH(float val) { return minHeight(val); }
    
    SSizeBox& maxHeight(float h) {
        m_maxHeight = h;
        return *this;
    }
    SSizeBox& maxH(float val) { return maxHeight(val); }
    
    SSizeBox& minDesiredWidth(float w) {
        m_minDesiredWidth = w;
        return *this;
    }
    SSizeBox& maxDesiredWidth(float w) {
        m_maxDesiredWidth = w;
        return *this;
    }
    
    SSizeBox& maxDesiredHeight(float h) {
        m_maxDesiredHeight = h;
        return *this;
    }
    
    SSizeBox& maxAspectRatio(float ratio) {
        m_maxAspectRatio = ratio;
        return *this;
    }

    SSizeBox& aspectRatio(float ratio) {
        m_forcedAspectRatio = ratio;
        return *this;
    }

    SSizeBox& ratio16_9() { return aspectRatio(16.0f / 9.0f); }
    SSizeBox& ratio4_3()  { return aspectRatio(4.0f / 3.0f); }
    SSizeBox& ratioSquare() { return aspectRatio(1.0f); }

    virtual glm::vec2 computeDesiredSize() const override {
        glm::vec2 childDesired = {0, 0};
        if (m_content) {
            childDesired = m_content->computeDesiredSize();
        }
        
        float width = childDesired.x;
        float height = childDesired.y;
        
        // Apply overrides
        if (m_widthOverride.has_value()) {
            width = m_widthOverride.value();
        }
        if (m_heightOverride.has_value()) {
            height = m_heightOverride.value();
        }
        
        // Apply min/max desired
        if (m_minDesiredWidth.has_value()) {
            width = std::max(width, m_minDesiredWidth.value());
        }
        if (m_maxDesiredWidth.has_value()) {
            width = std::min(width, m_maxDesiredWidth.value());
        }
        if (m_minDesiredHeight.has_value()) {
            height = std::max(height, m_minDesiredHeight.value());
        }
        if (m_maxDesiredHeight.has_value()) {
            height = std::min(height, m_maxDesiredHeight.value());
        }
        
        return {width, height};
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        
        if (!m_content) return;
        
        float width = allottedGeometry.size().x;
        float height = allottedGeometry.size().y;
        float scale = allottedGeometry.scale();

        glm::vec2 finalPos = allottedGeometry.absolutePosition();
        
        // Apply min/max constraints (Scaled)
        if (m_minWidth.has_value()) width = std::max(width, m_minWidth.value() * scale);
        if (m_maxWidth.has_value()) width = std::min(width, m_maxWidth.value() * scale);
        if (m_minHeight.has_value()) height = std::max(height, m_minHeight.value() * scale);
        if (m_maxHeight.has_value()) height = std::min(height, m_maxHeight.value() * scale);
        
        // Forced Aspect Ratio logic
        if (m_forcedAspectRatio.has_value() && m_forcedAspectRatio.value() > 0) {
            float ratio = m_forcedAspectRatio.value();
            float availRatio = width / height;
            
            float targetWidth = width;
            float targetHeight = height;
            
            if (availRatio > ratio) {
                // Too wide, shrink width
                targetWidth = height * ratio;
                finalPos.x += (width - targetWidth) * 0.5f;
            } else {
                // Too tall, shrink height
                targetHeight = width / ratio;
                finalPos.y += (height - targetHeight) * 0.5f;
            }
            width = targetWidth;
            height = targetHeight;
        }
        else if (m_maxAspectRatio.has_value() && height > 0) {
            float currentRatio = width / height;
            if (currentRatio > m_maxAspectRatio.value()) {
                width = height * m_maxAspectRatio.value();
            }
        }
        
        Geometry childGeo;
        childGeo.render.absolutePosition = finalPos;
        childGeo.render.size = {width, height};
        childGeo.render.scale = scale;
        
        m_content->arrangeChildren(childGeo);
    }

private:
    std::optional<float> m_widthOverride;
    std::optional<float> m_heightOverride;
    std::optional<float> m_minWidth;
    std::optional<float> m_maxWidth;
    std::optional<float> m_minHeight;
    std::optional<float> m_maxHeight;
    std::optional<float> m_minDesiredWidth;
    std::optional<float> m_minDesiredHeight;
    std::optional<float> m_maxDesiredWidth;
    std::optional<float> m_maxDesiredHeight;
    std::optional<float> m_maxAspectRatio;
    std::optional<float> m_forcedAspectRatio;
};

} // namespace Engivix::UI




