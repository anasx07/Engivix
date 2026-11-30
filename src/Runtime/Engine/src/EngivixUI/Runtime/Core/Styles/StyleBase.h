#pragma once

#include <glm/glm.hpp>
#include <string>
#include "EngivixUI/Runtime/Core/Styles/CornerShape.h"

namespace Engivix::UI {

// ============================================================================
// FMargin - Padding and margins
// ============================================================================
struct FMargin {
    float Left = 0, Top = 0, Right = 0, Bottom = 0;
    
    FMargin() = default;
    FMargin(float m) : Left(m), Top(m), Right(m), Bottom(m) {}
    FMargin(float h, float v) : Left(h), Top(v), Right(h), Bottom(v) {}
    FMargin(float l, float t, float r, float b) : Left(l), Top(t), Right(r), Bottom(b) {}
    
    float horizontal() const { return Left + Right; }
    float vertical() const { return Top + Bottom; }

    FMargin operator*(float scale) const {
        return FMargin(Left * scale, Top * scale, Right * scale, Bottom * scale);
    }
    glm::vec2 GetTotalSpace() const { return {horizontal(), vertical()}; }
};

// ============================================================================
// Brush Types
// ============================================================================
enum class EBrushType { None, Color, Image, Icon };

// ============================================================================
// FBrush - Visual styling element with optional corner, 9-slice, and icon configuration
// ============================================================================
struct FBrush {
    EBrushType Type = EBrushType::Color;
    glm::vec4 TintColor = {1, 1, 1, 1};
    CornerSpec Corners;  // Full corner shape support
    std::string TextureName = "";
    std::string IconName = "";
    int IconSize = 32;
    FMargin NineSliceBorders;
    glm::vec2 TextureSize = {100.0f, 100.0f};
    
    FBrush() = default;

    /** Implicit conversion from color for ultra-clean API */
    FBrush(const glm::vec4& color) : Type(EBrushType::Color), TintColor(color) {}
    FBrush(float r, float g, float b, float a = 1.0f) : Type(EBrushType::Color), TintColor(r, g, b, a) {}

    // Factory: Solid color brush
    static FBrush Color(const glm::vec4& color) {
        return FBrush(color);
    }

    static FBrush Color(float r, float g, float b, float a = 1.0f) {
        return FBrush(r, g, b, a);
    }
    
    // Factory: Solid color with uniform corner radius (legacy compatibility)
    static FBrush Color(const glm::vec4& color, float cornerRadius) {
        FBrush b(color);
        b.Corners.uniform(cornerRadius);
        return b;
    }

    static FBrush Icon(const std::string& name, int iconSize = 32, const glm::vec4& tint = {1, 1, 1, 1}) {
        FBrush b;
        b.Type = EBrushType::Icon;
        b.IconName = name;
        b.IconSize = iconSize;
        b.TintColor = tint;
        return b;
    }
    
    static FBrush None() {
        FBrush b;
        b.Type = EBrushType::None;
        b.TintColor = {0,0,0,0};
        return b;
    }
    
    // Fluent setters
    FBrush& tint(const glm::vec4& color) { TintColor = color; return *this; }
    FBrush& tint(float r, float g, float b, float a = 1.0f) { TintColor = {r, g, b, a}; return *this; }
    FBrush& cornerRadius(float radius) { Corners.uniform(radius); return *this; }
    FBrush& cornerSpec(const CornerSpec& spec) { Corners = spec; return *this; }
    FBrush& cornerShape(CornerShape shape, float radius, float param = 4.0f) { 
        Corners.uniform(shape, radius, param); 
        return *this; 
    }
    FBrush& nineSlice(float l, float t, float r, float b) { NineSliceBorders = FMargin(l, t, r, b); return *this; }
    FBrush& textureSize(const glm::vec2& s) { TextureSize = s; return *this; }
};

/** Semantic Alias for cleaner UI code */
namespace Paint {
    inline FBrush Color(const glm::vec4& c) { return FBrush::Color(c); }
    inline FBrush Image(const std::string& name) { FBrush b; b.Type = EBrushType::Image; b.TextureName = name; return b; }
    inline FBrush Icon(const std::string& name, int size = 32) { return FBrush::Icon(name, size); }
    inline const FBrush None = FBrush::None();
}

// ============================================================================
// FFocusRingStyle - Customizable focus ring appearance
// ============================================================================
struct FFocusRingStyle {
    glm::vec4 Color = {0.4f, 0.65f, 1.0f, 0.9f};  // Focus ring color (blue accent)
    float Width = 2.0f;                            // Ring line width
    float Offset = 2.0f;                           // Distance from widget edge
    float CornerRadius = 4.0f;                     // Ring corner radius
    bool UseWidgetRadius = true;                   // If true, inherit widget's corner radius + Offset
    float Opacity = 0.9f;                          // Overall opacity
    bool EnableGlow = true;                        // Animated glowing focus ring
    glm::vec4 GlowColor = {0.2f, 0.65f, 1.0f, 0.45f}; // Halo glow color
    float GlowRadius = 5.0f;                       // Glow spread distance
    float PulseSpeed = 4.0f;                       // Breathing animation frequency
    
    // Fluent setters
    FFocusRingStyle& color(const glm::vec4& c) { Color = c; return *this; }
    FFocusRingStyle& width(float w) { Width = w; return *this; }
    FFocusRingStyle& offset(float o) { Offset = o; return *this; }
    FFocusRingStyle& cornerRadius(float r) { CornerRadius = r; UseWidgetRadius = false; return *this; }
    FFocusRingStyle& opacity(float o) { Opacity = o; return *this; }
    FFocusRingStyle& enableGlow(bool g) { EnableGlow = g; return *this; }
    FFocusRingStyle& glowColor(const glm::vec4& c) { GlowColor = c; return *this; }
    FFocusRingStyle& glowRadius(float r) { GlowRadius = r; return *this; }
    FFocusRingStyle& pulseSpeed(float s) { PulseSpeed = s; return *this; }
    
    // Presets
    static FFocusRingStyle Default() { return FFocusRingStyle{}; }
    static FFocusRingStyle Subtle() { 
        FFocusRingStyle s; 
        s.Width = 1.0f; 
        s.Opacity = 0.6f; 
        return s; 
    }
    static FFocusRingStyle Bold() {
        FFocusRingStyle s;
        s.Width = 3.0f;
        s.Color = {0.3f, 0.7f, 1.0f, 1.0f};
        return s;
    }
};

// Global default focus ring style
inline FFocusRingStyle& GetGlobalFocusRingStyle() {
    static FFocusRingStyle s_focusRingStyle;
    return s_focusRingStyle;
}

inline void SetGlobalFocusRingStyle(const FFocusRingStyle& style) {
    GetGlobalFocusRingStyle() = style;
}

// ============================================================================
// Common Colors
// ============================================================================
namespace Colors {
    inline constexpr glm::vec4 White = {1.0f, 1.0f, 1.0f, 1.0f};
    inline constexpr glm::vec4 Black = {0.0f, 0.0f, 0.0f, 1.0f};
    inline constexpr glm::vec4 Transparent = {0.0f, 0.0f, 0.0f, 0.0f};
    
    // UI Grays (Warm/Sepia Tone)
    inline constexpr glm::vec4 Gray10 = {0.11f, 0.105f, 0.10f, 1.0f};
    inline constexpr glm::vec4 Gray20 = {0.21f, 0.20f, 0.19f, 1.0f};
    inline constexpr glm::vec4 Gray30 = {0.31f, 0.30f, 0.29f, 1.0f};
    inline constexpr glm::vec4 Gray40 = {0.41f, 0.40f, 0.39f, 1.0f};
    inline constexpr glm::vec4 Gray50 = {0.51f, 0.50f, 0.49f, 1.0f};
    
    // Accent colors
    inline constexpr glm::vec4 Primary = {0.2f, 0.5f, 0.9f, 1.0f};
    inline constexpr glm::vec4 Success = {0.2f, 0.7f, 0.3f, 1.0f};
    inline constexpr glm::vec4 Warning = {0.9f, 0.7f, 0.2f, 1.0f};
    inline constexpr glm::vec4 Error = {0.9f, 0.3f, 0.3f, 1.0f};
}

// ============================================================================
// FGlobalTheme - Semantic color tokens for consistent theming
// ============================================================================
struct FGlobalTheme {
    // Primary Brand Colors
    glm::vec4 Primary = {0.25f, 0.55f, 0.9f, 1.0f};
    glm::vec4 PrimaryVariant = {0.15f, 0.4f, 0.75f, 1.0f};
    glm::vec4 Secondary = {0.6f, 0.4f, 0.8f, 1.0f};
    glm::vec4 SecondaryVariant = {0.45f, 0.3f, 0.65f, 1.0f};
    
    // Background Colors
    glm::vec4 Background = {0.12f, 0.12f, 0.14f, 1.0f};
    glm::vec4 Surface = {0.18f, 0.18f, 0.20f, 1.0f};
    glm::vec4 SurfaceVariant = {0.22f, 0.22f, 0.24f, 1.0f};
    
    // Text Colors
    glm::vec4 OnPrimary = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 OnSecondary = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 OnBackground = {0.9f, 0.9f, 0.92f, 1.0f};
    glm::vec4 OnSurface = {0.85f, 0.85f, 0.87f, 1.0f};
    glm::vec4 OnSurfaceVariant = {0.7f, 0.7f, 0.72f, 1.0f};
    
    // Semantic Colors
    glm::vec4 Success = {0.25f, 0.72f, 0.35f, 1.0f};
    glm::vec4 Warning = {0.92f, 0.72f, 0.22f, 1.0f};
    glm::vec4 Error = {0.9f, 0.32f, 0.32f, 1.0f};
    glm::vec4 Info = {0.3f, 0.6f, 0.9f, 1.0f};
    
    // Border/Outline
    glm::vec4 Outline = {0.35f, 0.35f, 0.38f, 1.0f};
    glm::vec4 OutlineVariant = {0.28f, 0.28f, 0.30f, 1.0f};
    
    // Interactive States
    glm::vec4 Hover = {1.0f, 1.0f, 1.0f, 0.08f};
    glm::vec4 Pressed = {1.0f, 1.0f, 1.0f, 0.12f};
    glm::vec4 Focus = {0.25f, 0.55f, 0.9f, 0.4f};
    glm::vec4 Disabled = {0.5f, 0.5f, 0.5f, 0.5f};
    
    // Fluent setters
    FGlobalTheme& primary(const glm::vec4& c) { Primary = c; return *this; }
    FGlobalTheme& secondary(const glm::vec4& c) { Secondary = c; return *this; }
    FGlobalTheme& background(const glm::vec4& c) { Background = c; return *this; }
    FGlobalTheme& surface(const glm::vec4& c) { Surface = c; return *this; }
    FGlobalTheme& success(const glm::vec4& c) { Success = c; return *this; }
    FGlobalTheme& warning(const glm::vec4& c) { Warning = c; return *this; }
    FGlobalTheme& error(const glm::vec4& c) { Error = c; return *this; }
    
    // Preset: Dark Theme (default)
    static FGlobalTheme Dark() { return FGlobalTheme{}; }
    
    // Preset: Light Theme
    static FGlobalTheme Light() {
        FGlobalTheme t;
        t.Background = {0.96f, 0.96f, 0.97f, 1.0f};
        t.Surface = {1.0f, 1.0f, 1.0f, 1.0f};
        t.SurfaceVariant = {0.92f, 0.92f, 0.93f, 1.0f};
        t.OnBackground = {0.1f, 0.1f, 0.12f, 1.0f};
        t.OnSurface = {0.15f, 0.15f, 0.18f, 1.0f};
        t.OnSurfaceVariant = {0.4f, 0.4f, 0.45f, 1.0f};
        t.Outline = {0.75f, 0.75f, 0.78f, 1.0f};
        t.OutlineVariant = {0.85f, 0.85f, 0.87f, 1.0f};
        t.Hover = {0.0f, 0.0f, 0.0f, 0.05f};
        t.Pressed = {0.0f, 0.0f, 0.0f, 0.1f};
        return t;
    }
};

// ============================================================================
// GlobalTheme Singleton - Global semantic theme accessor
// (Named GlobalTheme to avoid conflict with existing Theme class in Theme.h)
// ============================================================================
class GlobalTheme {
public:
    static FGlobalTheme& Get() {
        static FGlobalTheme instance;
        return instance;
    }
    
    static void Set(const FGlobalTheme& theme) {
        Get() = theme;
    }
    
    // Convenience accessors
    static const glm::vec4& Primary() { return Get().Primary; }
    static const glm::vec4& Secondary() { return Get().Secondary; }
    static const glm::vec4& Background() { return Get().Background; }
    static const glm::vec4& Surface() { return Get().Surface; }
    static const glm::vec4& OnBackground() { return Get().OnBackground; }
    static const glm::vec4& OnSurface() { return Get().OnSurface; }
    static const glm::vec4& OnSurfaceVariant() { return Get().OnSurfaceVariant; }
    static const glm::vec4& Success() { return Get().Success; }
    static const glm::vec4& Warning() { return Get().Warning; }
    static const glm::vec4& Error() { return Get().Error; }
    static const glm::vec4& Outline() { return Get().Outline; }
    
private:
    GlobalTheme() = default;
};

// ============================================================================
// Corner Radius Presets (CSS-like sizing tokens)
// ============================================================================
namespace Radius {
    inline constexpr float None = 0.0f;
    inline constexpr float SM   = 2.0f;   // Small - subtle rounding
    inline constexpr float MD   = 4.0f;   // Medium - default
    inline constexpr float LG   = 6.0f;   // Large
    inline constexpr float XL   = 8.0f;   // Extra large
    inline constexpr float XXL  = 12.0f;  // 2x Extra large
    inline constexpr float XXXL = 16.0f;  // 3x Extra large
    inline constexpr float Full = 9999.0f; // Pill/circular (clamped by width/height)
    
    // Aliases for readability
    inline constexpr float Rounded = MD;
    inline constexpr float Pill = Full;
}

// ============================================================================
// Pixel Unit Helper (for explicit sizing like 20px, 10px)
// ============================================================================
namespace px {
    inline constexpr float operator""_px(unsigned long long value) { return static_cast<float>(value); }
    inline constexpr float operator""_px(long double value) { return static_cast<float>(value); }
}
// Enable: using namespace Engivix::UI::px; then use 20_px, 10.5_px

// ============================================================================
// Spacing Presets (CSS-like spacing scale)
// ============================================================================
namespace Spacing {
    inline constexpr float None = 0.0f;
    inline constexpr float XS   = 2.0f;   // Extra small
    inline constexpr float SM   = 4.0f;   // Small
    inline constexpr float MD   = 8.0f;   // Medium (default)
    inline constexpr float LG   = 12.0f;  // Large
    inline constexpr float XL   = 16.0f;  // Extra large
    inline constexpr float XXL  = 24.0f;  // 2x Extra large
    inline constexpr float XXXL = 32.0f;  // 3x Extra large
    
    // Common multiples
    inline constexpr float _1 = 4.0f;     // Base unit
    inline constexpr float _2 = 8.0f;
    inline constexpr float _3 = 12.0f;
    inline constexpr float _4 = 16.0f;
    inline constexpr float _5 = 20.0f;
    inline constexpr float _6 = 24.0f;
    inline constexpr float _8 = 32.0f;
    inline constexpr float _10 = 40.0f;
    inline constexpr float _12 = 48.0f;
    inline constexpr float _16 = 64.0f;
}

// ============================================================================
// Font Size Presets
// ============================================================================
namespace FontSize {
    inline constexpr float XS   = 10.0f;
    inline constexpr float SM   = 12.0f;
    inline constexpr float MD   = 14.0f;  // Default body
    inline constexpr float LG   = 16.0f;
    inline constexpr float XL   = 18.0f;
    inline constexpr float XXL  = 24.0f;  // H2
    inline constexpr float XXXL = 32.0f;  // H1
    
    // Aliases
    inline constexpr float Body = MD;
    inline constexpr float Small = SM;
    inline constexpr float H1 = XXXL;
    inline constexpr float H2 = XXL;
    inline constexpr float H3 = XL;
    inline constexpr float H4 = LG;
}

// ============================================================================
// Border Width Presets
// ============================================================================
namespace BorderWidth {
    inline constexpr float None   = 0.0f;
    inline constexpr float Thin   = 1.0f;
    inline constexpr float Medium = 1.5f;
    inline constexpr float Thick  = 2.0f;
    inline constexpr float Heavy  = 3.0f;
}

// ============================================================================
// Opacity Presets
// ============================================================================
namespace Opacity {
    inline constexpr float _0   = 0.0f;
    inline constexpr float _5   = 0.05f;
    inline constexpr float _10  = 0.10f;
    inline constexpr float _20  = 0.20f;
    inline constexpr float _25  = 0.25f;
    inline constexpr float _30  = 0.30f;
    inline constexpr float _40  = 0.40f;
    inline constexpr float _50  = 0.50f;
    inline constexpr float _60  = 0.60f;
    inline constexpr float _70  = 0.70f;
    inline constexpr float _75  = 0.75f;
    inline constexpr float _80  = 0.80f;
    inline constexpr float _90  = 0.90f;
    inline constexpr float _95  = 0.95f;
    inline constexpr float _100 = 1.0f;
}

// ============================================================================
// Duration Presets (for animations)
// ============================================================================
namespace Duration {
    inline constexpr float Instant = 0.0f;
    inline constexpr float Fast    = 0.1f;   // 100ms
    inline constexpr float Normal  = 0.15f;  // 150ms (default)
    inline constexpr float Slow    = 0.3f;   // 300ms
    inline constexpr float Slower  = 0.5f;   // 500ms
}

} // namespace Engivix::UI

