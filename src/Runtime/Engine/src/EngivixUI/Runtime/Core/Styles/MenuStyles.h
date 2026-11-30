#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

// ============================================================================
// FMenuStyle - Dropdown menu styling
// ============================================================================
// ============================================================================
// FMenuStyle - Dropdown menu styling
// ============================================================================
struct FMenuStyle {
    FBrush Background = FBrush::Color({0.07f, 0.07f, 0.07f, 1.0f}); // Solid Deep Charcoal (UE-style)
    FBrush BorderColor = FBrush::Color({1.0f, 1.0f, 1.0f, 0.12f});    // Subtle white glow border
    float BorderWidth = 1.0f;
    float MinWidth = 180.0f;
    float CornerRadius = 8.0f;
    bool EnableBlur = false;
    float BlurStrength = 0.0f;
    
    FMenuStyle& background(const FBrush& c) { Background = c; return *this; }
    FMenuStyle& borderColor(const FBrush& c) { BorderColor = c; return *this; }
    FMenuStyle& borderWidth(float w) { BorderWidth = w; return *this; }
    FMenuStyle& minWidth(float w) { MinWidth = w; return *this; }
    FMenuStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FMenuStyle& enableBlur(bool b) { EnableBlur = b; return *this; }
    FMenuStyle& blurStrength(float s) { BlurStrength = s; return *this; }
};

// ============================================================================
// FMenuBarStyle - Horizontal menu bar
// ============================================================================
struct FMenuBarStyle {
    FBrush Background = FBrush::Color({0.08f, 0.1f, 0.14f, 1.0f});
    FBrush ItemHovered = FBrush::Color({1.0f, 1.0f, 1.0f, 0.1f});
    FBrush ItemActive = FBrush::Color({0.3f, 0.5f, 0.9f, 1.0f});
    FBrush TextColor = FBrush::Color({0.95f, 0.95f, 0.98f, 1.0f});
    float Height = 32.0f;
    float ItemPadding = 14.0f;
    float CornerRadius = 4.0f;
    float ChevronSize = 8.0f;
    float ChevronPadding = 4.0f;
    
    FMenuBarStyle& background(const FBrush& c) { Background = c; return *this; }
    FMenuBarStyle& itemHovered(const FBrush& c) { ItemHovered = c; return *this; }
    FMenuBarStyle& itemActive(const FBrush& c) { ItemActive = c; return *this; }
    FMenuBarStyle& textColor(const FBrush& c) { TextColor = c; return *this; }
    FMenuBarStyle& height(float h) { Height = h; return *this; }
    FMenuBarStyle& itemPadding(float p) { ItemPadding = p; return *this; }
};

// ============================================================================
// FMenuItemStyle - Individual menu item
// ============================================================================
struct FMenuItemStyle {
    FBrush Background = FBrush::Color({0.2f, 0.2f, 0.2f, 0.0f});
    FBrush HoveredBackground = FBrush::Color({1.0f, 1.0f, 1.0f, 0.08f}); // Modern soft highlight
    FBrush TextColor = FBrush::Color({0.95f, 0.95f, 0.97f, 1.0f});
    FBrush ShortcutColor = FBrush::Color({0.55f, 0.55f, 0.6f, 1.0f});
    FBrush DisabledColor = FBrush::Color({0.4f, 0.4f, 0.45f, 1.0f});
    FBrush IconColor = FBrush::Color({0.85f, 0.85f, 0.9f, 1.0f});
    FBrush CheckmarkColor = FBrush::Color({0.3f, 0.65f, 1.0f, 1.0f}); // Unreal Selection Blue
    FBrush ArrowColor = FBrush::Color({0.55f, 0.55f, 0.58f, 1.0f});
    
    float Height = 28.0f;
    float PaddingH = 12.0f;
    float IconWidth = 24.0f;
    float CornerRadius = 4.0f; // Sharper corners for UE-style
    bool ShowHighlightLine = true;
    FBrush HighlightColor = FBrush::Color({0.0f, 0.45f, 0.95f, 1.0f}); // Vibrant UE5 Blue
    
    FMenuItemStyle& background(const FBrush& c) { Background = c; return *this; }
    FMenuItemStyle& hoveredBackground(const FBrush& c) { HoveredBackground = c; return *this; }
    FMenuItemStyle& textColor(const FBrush& c) { TextColor = c; return *this; }
    FMenuItemStyle& shortcutColor(const FBrush& c) { ShortcutColor = c; return *this; }
    FMenuItemStyle& disabledColor(const FBrush& c) { DisabledColor = c; return *this; }
    FMenuItemStyle& iconColor(const FBrush& c) { IconColor = c; return *this; }
    FMenuItemStyle& checkmarkColor(const FBrush& c) { CheckmarkColor = c; return *this; }
    FMenuItemStyle& arrowColor(const FBrush& c) { ArrowColor = c; return *this; }
    FMenuItemStyle& height(float h) { Height = h; return *this; }
    FMenuItemStyle& paddingH(float p) { PaddingH = p; return *this; }
    FMenuItemStyle& iconWidth(float w) { IconWidth = w; return *this; }
    FMenuItemStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
};

// ============================================================================
// FContextMenuStyle - Right-click popup menu
// ============================================================================
struct FContextMenuStyle {
    FBrush BackgroundColor = FBrush::Color({0.15f, 0.15f, 0.16f, 1.0f});
    FBrush BorderColor = FBrush::Color({0.35f, 0.35f, 0.38f, 1.0f});
    FBrush HoveredColor = FBrush::Color({0.3f, 0.5f, 0.8f, 1.0f});
    FBrush TextColor = FBrush::Color({0.95f, 0.95f, 0.95f, 1.0f});
    FBrush DisabledColor = FBrush::Color({0.5f, 0.5f, 0.5f, 1.0f});
    FBrush ShortcutColor = FBrush::Color({0.6f, 0.6f, 0.65f, 1.0f});
    FBrush SeparatorColor = FBrush::Color({0.35f, 0.35f, 0.38f, 1.0f});
    FBrush CheckmarkColor = FBrush::Color({0.3f, 0.7f, 0.4f, 1.0f});
    float ItemHeight = 26.0f;
    float Padding = 6.0f;
    float MinWidth = 150.0f;
    float CornerRadius = 4.0f;
    float SeparatorHeight = 1.0f;
    float IconWidth = 24.0f;
    float ShortcutPadding = 30.0f;
    
    FContextMenuStyle& backgroundColor(const FBrush& c) { BackgroundColor = c; return *this; }
    FContextMenuStyle& borderColor(const FBrush& c) { BorderColor = c; return *this; }
    FContextMenuStyle& hoveredColor(const FBrush& c) { HoveredColor = c; return *this; }
    FContextMenuStyle& textColor(const FBrush& c) { TextColor = c; return *this; }
    FContextMenuStyle& disabledColor(const FBrush& c) { DisabledColor = c; return *this; }
    FContextMenuStyle& shortcutColor(const FBrush& c) { ShortcutColor = c; return *this; }
    FContextMenuStyle& separatorColor(const FBrush& c) { SeparatorColor = c; return *this; }
    FContextMenuStyle& checkmarkColor(const FBrush& c) { CheckmarkColor = c; return *this; }
    FContextMenuStyle& itemHeight(float h) { ItemHeight = h; return *this; }
    FContextMenuStyle& padding(float p) { Padding = p; return *this; }
    FContextMenuStyle& minWidth(float w) { MinWidth = w; return *this; }
    FContextMenuStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
};

// ============================================================================
// FToolbarStyle - Toolbar container
// ============================================================================
struct FToolbarStyle {
    FBrush Background = FBrush::Color({0.18f, 0.18f, 0.18f, 1.0f});
    float Height = 36.0f;
    float Padding = 4.0f;
    float Spacing = 2.0f;
    
    FToolbarStyle& background(const FBrush& c) { Background = c; return *this; }
    FToolbarStyle& height(float h) { Height = h; return *this; }
    FToolbarStyle& padding(float p) { Padding = p; return *this; }
    FToolbarStyle& spacing(float s) { Spacing = s; return *this; }
};

// ============================================================================
// FToolButtonStyle - Toolbar button
// ============================================================================
struct FToolButtonStyle {
    FBrush Normal = FBrush::Color({0.2f, 0.2f, 0.2f, 0.0f});
    FBrush Hovered = FBrush::Color({0.3f, 0.3f, 0.35f, 1.0f});
    FBrush Pressed = FBrush::Color({0.25f, 0.4f, 0.6f, 1.0f});
    FBrush IconColor = FBrush::Color({0.9f, 0.9f, 0.9f, 1.0f});
    float Size = 28.0f;
    float IconPadding = 4.0f;
    float CornerRadius = 4.0f;
    
    FToolButtonStyle& normal(const FBrush& c) { Normal = c; return *this; }
    FToolButtonStyle& hovered(const FBrush& c) { Hovered = c; return *this; }
    FToolButtonStyle& pressed(const FBrush& c) { Pressed = c; return *this; }
    FToolButtonStyle& iconColor(const FBrush& c) { IconColor = c; return *this; }
    FToolButtonStyle& size(float s) { Size = s; return *this; }
    FToolButtonStyle& iconPadding(float p) { IconPadding = p; return *this; }
    FToolButtonStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
};

} // namespace Engivix::UI

