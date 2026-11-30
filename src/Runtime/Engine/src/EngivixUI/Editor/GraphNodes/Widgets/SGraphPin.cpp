#include "SGraphPin.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "Widgets/Menu/SContextMenu.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "SGraphNode.h"
#include "SGraphPanel.h"

namespace Engivix::UI {

SGraphPin::SGraphPin(GraphPin* pin) : m_pin(pin) {
    if (!m_pin) return;

    auto typeToString = [](PinType t) -> std::string {
        switch (t) {
            case PinType::Execution: return "Execution";
            case PinType::Boolean:   return "Boolean";
            case PinType::Integer:   return "Integer";
            case PinType::Float:     return "Float";
            case PinType::String:    return "String";
            case PinType::Vector2:   return "Vector2";
            case PinType::Vector3:   return "Vector3";
            case PinType::Vector4:   return "Vector4";
            case PinType::Color:     return "Color";
            case PinType::Object:    return "Object";
            case PinType::Struct:    return "Struct";
            case PinType::Enum:      return "Enum";
            case PinType::Array:     return "Array";
            case PinType::Map:       return "Map";
            case PinType::SoftObjectReference: return "Soft Object Reference";
            default: return "Unknown";
        }
    };

    std::string directionStr = m_pin->isInput() ? "Input" : "Output";
    std::string typeStr = typeToString(m_pin->type);
    
    std::string tooltipText = directionStr + " Pin: " + m_pin->name + " (" + typeStr + ")";
    
    // If it's a container, append it
    if (m_pin->containerType == PinContainerType::Array) tooltipText += " [Array]";
    else if (m_pin->containerType == PinContainerType::Map) tooltipText += " [Map]";

    if (m_pin->isConnected()) {
        tooltipText += "\nAlt + Click to Disconnect";
    }

    tooltip(tooltipText);
}

void SGraphPin::onPaint(const PaintContext& context) const {
    const auto& geo = getGeometry();
    // Use safe access pattern - skip painting if geometry not valid
    const auto* render = geo.tryGetRender();
    if (!render) return;

    float zoom = render->scale;
    if (zoom < 0.4f) return; // Hide pins when zoomed out far
    if (m_pin && m_pin->isSplit) return;

    // Draw pin circle
    float radius = m_pinSize * 0.5f;
    glm::vec2 center = render->absolutePosition + render->size * 0.5f;
    
    glm::vec4 color = GraphPin::getTypeColor(m_pin->type);
    if (m_pin && !m_pin->isEnabled) {
        color.a *= 0.25f;
    }
    
    // Hover feedback: glow ring + brighter color + slight scale
    float drawSize = m_pinSize;
    if (m_isHovered) {
        // Draw soft glow ring behind the pin
        float glowRadius = m_pinSize * 1.4f;
        glm::vec4 glowColor = color;
        glowColor.a = 0.3f;
        glm::vec4 glowRect = {
            center.x - glowRadius * 0.5f,
            center.y - glowRadius * 0.5f,
            glowRadius,
            glowRadius
        };
        context.renderer.drawIcon(glowRect, "circle-filled", glowColor);
        
        // Brighten the pin color
        color = glm::clamp(color + glm::vec4(0.3f, 0.3f, 0.3f, 0.0f), 0.0f, 1.0f);
        // Scale up pin slightly
        drawSize = m_pinSize * 1.2f;
    }
    
    // Draw filled or hollow based on connection status
    bool isConnected = m_pin->isConnected();
    
    float drawRadius = drawSize * 0.5f;
    glm::vec4 rect = {
        center.x - drawRadius,
        center.y - drawRadius,
        drawSize,
        drawSize
    };
    
    if (isConnected) {
        if (m_pin->type == PinType::Execution) {
             context.renderer.drawIcon(rect, "play-filled", color);
        } else if (m_pin->containerType == PinContainerType::Array) {
            context.renderer.drawRoundedRect(rect, color, 2.0f); 
        } else if (m_pin->containerType == PinContainerType::Map) {
            context.renderer.drawRoundedRect(rect, color, 1.0f);
            context.renderer.drawRect({center.x - 1, center.y - drawRadius, 2, drawSize}, {0,0,0,0.5f});
        } else {
            context.renderer.drawIcon(rect, "circle-filled", color);
        }
    } else {
        // Outline (Hollow)
        if (m_pin->type == PinType::Execution) {
             context.renderer.drawIcon(rect, "play-outline", color);
        } else {
             if (m_pin->containerType == PinContainerType::Array) {
                  context.renderer.drawRoundedRectOutline(rect, color, 2.0f, 1.5f);
             } else if (m_pin->containerType == PinContainerType::Map) {
                  context.renderer.drawRoundedRectOutline(rect, color, 1.0f, 1.5f);
             } else {
                  context.renderer.drawIcon(rect, "circle-outline", color);
             }
        }
    }
}

glm::vec2 SGraphPin::computeContentSize() const {
    return {m_pinSize, m_pinSize};
}

FReply SGraphPin::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::RightMouseButton) { // Right Click
        if (m_pin && (m_pin->type == PinType::Vector3 || m_pin->type == PinType::Struct)) {
            // Show Context Menu
            auto menu = CreateRef<SContextMenu>();
            std::string label = m_pin->isSplit ? "Recombine Pin" : "Split Struct Pin";
            
            menu->addItem(label, [this]() {
                m_pin->isSplit = !m_pin->isSplit;
                // We need to trigger a reconstruct of the node
                if (m_pin->node) {
                    // This is a bit hacky, but we need to tell the node to rebuild its widgets
                    // In a full implementation, the GraphPanel would react to model changes.
                }
            });
            
            menu->show(UIApplication::get().getInputRouter()->getLastMousePosition());
            return FReply::Handled();
        }
    }

    if (mouseEvent.button == EKeys::LeftMouseButton) { // Left click
        // Let the event bubble to SGraphPanel so it can handle connection dragging
        // while still identifying this pin as the hit target.
        return FReply::Unhandled();
    }
    return FReply::Unhandled();
}

FReply SGraphPin::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        // Complete connection logic
        return FReply::Handled();
    }
    return FReply::Unhandled();
}

void SGraphPin::onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    m_isHovered = true;
    setCursor(ECursorType::Crosshair);
}

void SGraphPin::onMouseLeave(const FMouseEvent& mouseEvent) {
    m_isHovered = false;
    setCursor(ECursorType::Arrow);
}

glm::vec2 SGraphPin::getConnectionPoint() const {
    const auto& geo = getGeometry();
    // Use safe access pattern - return render center if valid
    if (const auto* render = geo.tryGetRender()) {
        if (render->size.x > 0.1f && render->size.y > 0.1f) {
            return render->absolutePosition + render->size * 0.5f;
        }
    }
    // Fallback: walk up parent hierarchy to resolve screen-space position
    glm::vec2 offset = geo.getLocal().localPosition + glm::vec2(geo.getLocal().size * 0.5f);
    Ref<SWidget> curr = getParent();
    while (curr) {
        const auto& pGeo = curr->getGeometry();
        if (const auto* pRender = pGeo.tryGetRender()) {
            return pRender->absolutePosition + offset;
        }
        offset += pGeo.getLocal().localPosition;
        curr = curr->getParent();
    }
    return offset;
}

} // namespace Engivix::UI





