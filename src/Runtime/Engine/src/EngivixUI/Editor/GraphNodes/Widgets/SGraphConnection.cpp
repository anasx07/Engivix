#include "SGraphConnection.h"
#include <algorithm>
#include <cmath>

namespace Engivix::UI {

SGraphConnection::SGraphConnection(Ref<GraphLink> link, SGraphPin::Ptr start, SGraphPin::Ptr end)
    : m_link(link), m_startPin(start), m_endPin(end) {
}

void SGraphConnection::onPaint(const PaintContext& context) const {
    auto startPin = m_startPin.lock();
    auto endPin = m_endPin.lock();
    
    if (!startPin || !endPin) return;
    
    // Get absolute positions of line endpoints
    glm::vec2 p0 = startPin->getConnectionPoint();
    glm::vec2 p3 = endPin->getConnectionPoint();
    
    // Calculate control points for cubic Bezier
    // Assume horizontal flow: Input on Left, Output on Right
    // So control points push out horizontally
    float dist = glm::distance(p0, p3);
    float controlDist = std::min(dist * 0.5f, 150.0f); // Cap tangent length
    
    glm::vec2 p1 = p0 + glm::vec2(controlDist, 0.0f); // Output pushes right
    glm::vec2 p2 = p3 - glm::vec2(controlDist, 0.0f); // Input pushes left (receives from left)
    
    // Override logic if vertical flow (not supported yet)
    
    // Tessellate with adaptive segment count
    const int segments = std::clamp(static_cast<int>(dist / 4.0f), 32, 128);
    glm::vec2 prevPos = p0;
    
    glm::vec4 color = m_link->color;
    float thickness = 2.0f;
    float radius = thickness * 0.5f;
    
    // Simple cubic Bezier calculation
    auto cubicBezier = [](const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3, float t) {
        float u = 1.0f - t;
        float tt = t * t;
        float uu = u * u;
        float uuu = uu * u;
        float ttt = tt * t;
        
        return (uuu * p0) + (3 * uu * t * p1) + (3 * u * tt * p2) + (ttt * p3);
    };
    
    // Terminal cap at start
    context.renderer.drawRotatedRect(p0, {thickness, thickness}, 0.0f, color, radius);
    
    for (int i = 1; i <= segments; ++i) {
        float t = (float)i / (float)segments;
        glm::vec2 currPos = cubicBezier(p0, p1, p2, p3, t);
        
        // Draw line segment from prevPos to currPos
        glm::vec2 dir = currPos - prevPos;
        float len = glm::length(dir);
        
        if (len > 0.05f) {
            float angle = atan2(dir.y, dir.x);
            glm::vec2 center = (prevPos + currPos) * 0.5f;
            
            // Draw using seamless ribbon segment without bulging overlap
            context.renderer.drawRotatedRect(center, {len + 0.6f, thickness}, angle, color, 0.0f);
        }
        
        prevPos = currPos;
    }

    // Terminal cap at end
    context.renderer.drawRotatedRect(p3, {thickness, thickness}, 0.0f, color, radius);
}

} // namespace Engivix::UI
