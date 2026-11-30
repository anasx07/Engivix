#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "EngivixUI/Runtime/Core/Styles/CornerShape.h"

namespace Engivix::UI {

// ============================================================================
// Button Variants
// ============================================================================
enum class EButtonVariant {
    Solid,      // Filled background
    Outline,    // Border only, transparent background
    Ghost,      // No border or background (just text/icon)
    Link        // Underlined text style
};

// ============================================================================
// FButtonStyle - Standard button styling
// ============================================================================
struct FButtonStyle {
    FBrush Normal = FBrush::Color({0.22f, 0.22f, 0.25f, 1.0f});
    FBrush Hovered = FBrush::Color({0.29f, 0.29f, 0.34f, 1.0f});
    FBrush Pressed = FBrush::Color({0.16f, 0.16f, 0.19f, 1.0f});
    FBrush Disabled = FBrush::Color({0.12f, 0.12f, 0.14f, 0.5f});
    FBrush Focused = FBrush::Color({0.26f, 0.26f, 0.31f, 1.0f});
    FMargin ContentPadding = FMargin(4, 2);
    CornerSpec CornerConfig = CornerSpec(4.0f);

    // Animated State Properties
    glm::vec2 NormalScale = {1.0f, 1.0f};
    glm::vec2 HoveredScale = {1.0f, 1.0f};
    glm::vec2 PressedScale = {0.98f, 0.98f};

    float NormalShadow = 0.0f;
    float HoveredShadow = 0.0f;
    float PressedShadow = 0.0f;

    FMargin NormalPadding = FMargin(4, 2);
    FMargin HoveredPadding = FMargin(4, 2);
    FMargin PressedPadding = FMargin(4, 2);
     
    // Flag to check if padding is animated (to avoid unnecessary layout invalidation)
    bool IsPaddingAnimated = false;

    FBrush Border = FBrush::None(); 
    FBrush BorderHovered = FBrush::None(); 
    FBrush BorderPressed = FBrush::None(); 
    FBrush BorderDisabled = FBrush::None(); 
    float BorderWidth = 0.0f;
    
    // Ripple effect
    bool EnableRipple = true; 
    glm::vec4 RippleColor = {1, 1, 1, 0.25f}; // Light white default
    
    // Explicit Text Color override
    glm::vec4 TextColor = {0.9f, 0.9f, 0.9f, 1.0f};

    FButtonStyle& normal(const FBrush& brush) { Normal = brush; return *this; }
    FButtonStyle& normal(float r, float g, float b, float a = 1.0f) { Normal = FBrush::Color(r, g, b, a); return *this; }
    
    FButtonStyle& hovered(const FBrush& brush) { Hovered = brush; return *this; }
    FButtonStyle& hovered(float r, float g, float b, float a = 1.0f) { Hovered = FBrush::Color(r, g, b, a); return *this; }

    FButtonStyle& pressed(const FBrush& brush) { Pressed = brush; return *this; }
    FButtonStyle& pressed(float r, float g, float b, float a = 1.0f) { Pressed = FBrush::Color(r, g, b, a); return *this; }

    FButtonStyle& disabled(const FBrush& brush) { Disabled = brush; return *this; }
    FButtonStyle& disabled(float r, float g, float b, float a = 1.0f) { Disabled = FBrush::Color(r, g, b, a); return *this; }

    FButtonStyle& focused(const FBrush& brush) { Focused = brush; return *this; }
    FButtonStyle& focused(float r, float g, float b, float a = 1.0f) { Focused = FBrush::Color(r, g, b, a); return *this; }
    
    FButtonStyle& border(const FBrush& brush) { 
        Border = brush; 
        if(BorderHovered.Type == EBrushType::None) BorderHovered = brush;
        if(BorderPressed.Type == EBrushType::None) BorderPressed = brush;
        if(BorderDisabled.Type == EBrushType::None) BorderDisabled = brush;
        return *this; 
    }
    FButtonStyle& border(float r, float g, float b, float a = 1.0f) { return border(FBrush::Color(r, g, b, a)); }
    FButtonStyle& borderHovered(const FBrush& brush) { BorderHovered = brush; return *this; }
    FButtonStyle& borderPressed(const FBrush& brush) { BorderPressed = brush; return *this; }
    FButtonStyle& borderDisabled(const FBrush& brush) { BorderDisabled = brush; return *this; }

    FButtonStyle& borderWidth(float width) { BorderWidth = width; return *this; }
    FButtonStyle& contentPadding(const FMargin& padding) { ContentPadding = padding; return *this; }
    FButtonStyle& contentPadding(float uniform) { ContentPadding = FMargin(uniform); return *this; }
    FButtonStyle& contentPadding(float h, float v) { ContentPadding = FMargin(h, v); return *this; }
    FButtonStyle& contentPadding(float l, float t, float r, float b) { ContentPadding = FMargin(l, t, r, b); return *this; }
    FButtonStyle& ripple(bool enable, const glm::vec4& color = {1,1,1,0.25f}) { 
        EnableRipple = enable; 
        RippleColor = color; 
        return *this; 
    }
    
    // Legacy: Set uniform round corners
    FButtonStyle& cornerRadius(float radius) { 
        CornerConfig.uniform(radius); 
        return *this; 
    }
    
    // Advanced: Set corner spec directly
    FButtonStyle& cornerSpec(const CornerSpec& spec) { 
        CornerConfig = spec; 
        return *this; 
    }
    
    // Convenience: Set uniform shape with radius
    FButtonStyle& cornerShape(CornerShape shape, float radius, float param = 4.0f) {
        CornerConfig.uniform(shape, radius, param);
        return *this;
    }

    // Composition / Mixin support
    template<typename Func>
    FButtonStyle& Mixin(Func&& func) {
        func(*this);
        return *this;
    }
    
    // Initializers
    FButtonStyle() {
        // Init padding states from default ContentPadding
        NormalPadding = ContentPadding;
        HoveredPadding = ContentPadding;
        PressedPadding = ContentPadding;
    }
};

// Forward declaration
struct FButtonWithIconStyle;

// ============================================================================
// FToggleButtonStyle - Button with on/off states
// ============================================================================
struct FToggleButtonStyle {
    FBrush NormalOff = FBrush::Color({0.3f, 0.3f, 0.3f, 1.0f});
    FBrush HoveredOff = FBrush::Color({0.4f, 0.4f, 0.4f, 1.0f});
    FBrush PressedOff = FBrush::Color({0.25f, 0.25f, 0.25f, 1.0f});
    FBrush NormalOn = FBrush::Color({0.2f, 0.6f, 0.8f, 1.0f});
    FBrush HoveredOn = FBrush::Color({0.3f, 0.7f, 0.9f, 1.0f});
    FBrush PressedOn = FBrush::Color({0.15f, 0.5f, 0.7f, 1.0f});
    FMargin ContentPadding = FMargin(8, 4);
    CornerSpec CornerConfig = CornerSpec(4.0f);

    FToggleButtonStyle& normalOff(const FBrush& b) { NormalOff = b; return *this; }
    FToggleButtonStyle& hoveredOff(const FBrush& b) { HoveredOff = b; return *this; }
    FToggleButtonStyle& pressedOff(const FBrush& b) { PressedOff = b; return *this; }
    FToggleButtonStyle& normalOn(const FBrush& b) { NormalOn = b; return *this; }
    FToggleButtonStyle& hoveredOn(const FBrush& b) { HoveredOn = b; return *this; }
    FToggleButtonStyle& pressedOn(const FBrush& b) { PressedOn = b; return *this; }
    FToggleButtonStyle& contentPadding(const FMargin& p) { ContentPadding = p; return *this; }
    FToggleButtonStyle& cornerRadius(float r) { CornerConfig.uniform(r); return *this; }
    FToggleButtonStyle& cornerSpec(const CornerSpec& spec) { CornerConfig = spec; return *this; }
    FToggleButtonStyle& cornerShape(CornerShape shape, float radius, float param = 4.0f) { CornerConfig.uniform(shape, radius, param); return *this; }
    
    template<typename Func>
    FToggleButtonStyle& Mixin(Func&& func) { func(*this); return *this; }
};

// ============================================================================
// FImageButtonStyle - Button with image content
// ============================================================================
struct FImageButtonStyle {
    FBrush NormalTint = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    FBrush HoveredTint = FBrush::Color({1.2f, 1.2f, 1.2f, 1.0f});
    FBrush PressedTint = FBrush::Color({0.8f, 0.8f, 0.8f, 1.0f});
    FBrush DisabledTint = FBrush::Color({0.5f, 0.5f, 0.5f, 0.7f});
    CornerSpec CornerConfig = CornerSpec(4.0f);

    FImageButtonStyle& normalTint(const FBrush& b) { NormalTint = b; return *this; }
    FImageButtonStyle& hoveredTint(const FBrush& b) { HoveredTint = b; return *this; }
    FImageButtonStyle& pressedTint(const FBrush& b) { PressedTint = b; return *this; }
    FImageButtonStyle& disabledTint(const FBrush& b) { DisabledTint = b; return *this; }
    FImageButtonStyle& cornerRadius(float r) { CornerConfig.uniform(r); return *this; }
    FImageButtonStyle& cornerSpec(const CornerSpec& spec) { CornerConfig = spec; return *this; }
    FImageButtonStyle& cornerShape(CornerShape shape, float radius, float param = 4.0f) { CornerConfig.uniform(shape, radius, param); return *this; }
    
    template<typename Func>
    FImageButtonStyle& Mixin(Func&& func) { func(*this); return *this; }
};

// ============================================================================
// FIconButtonStyle - Minimal button with icon
// ============================================================================
struct FIconButtonStyle {
    FBrush Normal = FBrush::Color({0.3f, 0.3f, 0.3f, 1.0f});
    FBrush Hovered = FBrush::Color({0.4f, 0.4f, 0.4f, 1.0f});
    FBrush Pressed = FBrush::Color({0.25f, 0.25f, 0.25f, 1.0f});
    FBrush Disabled = FBrush::Color({0.2f, 0.2f, 0.2f, 0.5f});
    glm::vec4 IconColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 IconColorHovered = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 IconColorPressed = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 IconColorDisabled = {0.5f, 0.5f, 0.5f, 1.0f};
    float Size = 32.0f;
    float IconSize = 16.0f;
    CornerSpec CornerConfig = CornerSpec(4.0f);

    FIconButtonStyle& normal(const FBrush& b) { Normal = b; return *this; }
    FIconButtonStyle& hovered(const FBrush& b) { Hovered = b; return *this; }
    FIconButtonStyle& pressed(const FBrush& b) { Pressed = b; return *this; }
    FIconButtonStyle& disabled(const FBrush& b) { Disabled = b; return *this; }
    FIconButtonStyle& iconColor(const glm::vec4& c) { IconColor = c; return *this; }
    FIconButtonStyle& iconColorHovered(const glm::vec4& c) { IconColorHovered = c; return *this; }
    FIconButtonStyle& iconColorPressed(const glm::vec4& c) { IconColorPressed = c; return *this; }
    FIconButtonStyle& iconColorDisabled(const glm::vec4& c) { IconColorDisabled = c; return *this; }
    FIconButtonStyle& size(float s) { Size = s; return *this; }
    FIconButtonStyle& iconSize(float s) { IconSize = s; return *this; }
    FIconButtonStyle& cornerRadius(float r) { CornerConfig.uniform(r); return *this; }
    FIconButtonStyle& cornerSpec(const CornerSpec& spec) { CornerConfig = spec; return *this; }
    FIconButtonStyle& cornerShape(CornerShape shape, float radius, float param = 4.0f) { CornerConfig.uniform(shape, radius, param); return *this; }

    template<typename Func>
    FIconButtonStyle& Mixin(Func&& func) { func(*this); return *this; }
};

// ============================================================================
// FButtonWithIconStyle - Button with text and icon
// ============================================================================
struct FButtonWithIconStyle {
    // Solid variant colors
    glm::vec4 SolidNormal = {0.3f, 0.5f, 0.7f, 1.0f};
    glm::vec4 SolidHovered = {0.4f, 0.6f, 0.8f, 1.0f};
    glm::vec4 SolidPressed = {0.25f, 0.45f, 0.65f, 1.0f};
    glm::vec4 SolidText = {1.0f, 1.0f, 1.0f, 1.0f};
    
    // Outline variant colors (dark theme compatible)
    glm::vec4 OutlineNormal = {0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 OutlineHovered = {0.9f, 0.3f, 0.55f, 0.15f};
    glm::vec4 OutlinePressed = {0.9f, 0.3f, 0.55f, 0.25f};
    glm::vec4 OutlineBorder = {0.65f, 0.65f, 0.7f, 1.0f};
    glm::vec4 OutlineBorderHover = {0.9f, 0.3f, 0.55f, 1.0f};
    glm::vec4 OutlineText = {0.9f, 0.3f, 0.55f, 1.0f};
    
    // Ghost variant colors
    glm::vec4 GhostNormal = {0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 GhostHovered = {0.5f, 0.5f, 0.5f, 0.2f};
    glm::vec4 GhostPressed = {0.5f, 0.5f, 0.5f, 0.3f};
    glm::vec4 GhostText = {0.8f, 0.8f, 0.8f, 1.0f};
    
    // Disabled state colors
    glm::vec4 DisabledBackground = {0.2f, 0.2f, 0.22f, 1.0f};
    glm::vec4 DisabledText = {0.5f, 0.5f, 0.5f, 1.0f};
    glm::vec4 DisabledBorder = {0.3f, 0.3f, 0.3f, 1.0f};
    
    // Focus ring
    glm::vec4 FocusRingColor = {0.4f, 0.6f, 1.0f, 0.8f};
    float FocusRingWidth = 2.0f;
    float FocusRingOffset = 2.0f;
    
    // Animation
    float TransitionDuration = 0.15f;
    
    CornerSpec CornerConfig = CornerSpec(6.0f);
    float BorderWidth = 1.5f;
    float IconSize = 16.0f;
    float Spacing = 6.0f;
    FMargin Padding = FMargin(12, 8);

    FButtonWithIconStyle& solidNormal(const glm::vec4& c) { SolidNormal = c; return *this; }
    FButtonWithIconStyle& solidHovered(const glm::vec4& c) { SolidHovered = c; return *this; }
    FButtonWithIconStyle& solidPressed(const glm::vec4& c) { SolidPressed = c; return *this; }
    FButtonWithIconStyle& solidText(const glm::vec4& c) { SolidText = c; return *this; }
    
    FButtonWithIconStyle& outlineNormal(const glm::vec4& c) { OutlineNormal = c; return *this; }
    FButtonWithIconStyle& outlineHovered(const glm::vec4& c) { OutlineHovered = c; return *this; }
    FButtonWithIconStyle& outlinePressed(const glm::vec4& c) { OutlinePressed = c; return *this; }
    FButtonWithIconStyle& outlineBorder(const glm::vec4& c) { OutlineBorder = c; return *this; }
    FButtonWithIconStyle& outlineText(const glm::vec4& c) { OutlineText = c; return *this; }
    
    FButtonWithIconStyle& ghostNormal(const glm::vec4& c) { GhostNormal = c; return *this; }
    FButtonWithIconStyle& ghostHovered(const glm::vec4& c) { GhostHovered = c; return *this; }
    FButtonWithIconStyle& ghostPressed(const glm::vec4& c) { GhostPressed = c; return *this; }
    FButtonWithIconStyle& ghostText(const glm::vec4& c) { GhostText = c; return *this; }
    
    FButtonWithIconStyle& cornerRadius(float r) { CornerConfig.uniform(r); return *this; }
    FButtonWithIconStyle& cornerSpec(const CornerSpec& spec) { CornerConfig = spec; return *this; }
    FButtonWithIconStyle& cornerShape(CornerShape shape, float radius, float param = 4.0f) { CornerConfig.uniform(shape, radius, param); return *this; }
    FButtonWithIconStyle& borderWidth(float w) { BorderWidth = w; return *this; }
    FButtonWithIconStyle& iconSize(float s) { IconSize = s; return *this; }
    FButtonWithIconStyle& spacing(float s) { Spacing = s; return *this; }
    FButtonWithIconStyle& padding(const FMargin& p) { Padding = p; return *this; }
};

// ============================================================================
// FRadioButtonStyle - Radio button group styling
// ============================================================================
struct FRadioButtonStyle {
    FBrush OuterNormal = FBrush::Color({0.3f, 0.3f, 0.3f, 1.0f});
    FBrush OuterHovered = FBrush::Color({0.4f, 0.4f, 0.4f, 1.0f});
    FBrush InnerSelected = FBrush::Color({0.2f, 0.6f, 0.8f, 1.0f});
    float OuterRadius = 10.0f;
    float InnerRadius = 5.0f;

    FRadioButtonStyle& outerNormal(const FBrush& b) { OuterNormal = b; return *this; }
    FRadioButtonStyle& outerHovered(const FBrush& b) { OuterHovered = b; return *this; }
    FRadioButtonStyle& innerSelected(const FBrush& b) { InnerSelected = b; return *this; }
    FRadioButtonStyle& outerRadius(float r) { OuterRadius = r; return *this; }
    FRadioButtonStyle& innerRadius(float r) { InnerRadius = r; return *this; }
};

} // namespace Engivix::UI

namespace Engivix::UI {
    // Helper to generate concrete FButtonStyle from a Variant Theme
    // Placed here to have access to both struct definitions
    inline FButtonStyle ButtonStyleFromVariant(const FButtonWithIconStyle& theme, EButtonVariant variant) {
        FButtonStyle bs;
        bs.CornerConfig = theme.CornerConfig;
        bs.ContentPadding = theme.Padding;
        
        switch(variant) {
            case EButtonVariant::Solid:
                bs.Normal = FBrush::Color(theme.SolidNormal);
                bs.Hovered = FBrush::Color(theme.SolidHovered);
                bs.Pressed = FBrush::Color(theme.SolidPressed);
                break;
            case EButtonVariant::Outline:
                bs.Normal = FBrush::Color(theme.OutlineNormal);
                bs.Hovered = FBrush::Color(theme.OutlineHovered);
                bs.Pressed = FBrush::Color(theme.OutlinePressed);
                bs.border(FBrush::Color(theme.OutlineBorder));
                bs.borderHovered(FBrush::Color(theme.OutlineBorderHover));
                bs.BorderWidth = theme.BorderWidth;
                break;
            case EButtonVariant::Ghost:
            case EButtonVariant::Link:
                bs.Normal = FBrush::Color(theme.GhostNormal);
                bs.Hovered = FBrush::Color(theme.GhostHovered);
                bs.Pressed = FBrush::Color(theme.GhostPressed);
                break;
        }
        return bs;
    }
}


