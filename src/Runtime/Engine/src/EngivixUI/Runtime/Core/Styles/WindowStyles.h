#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

// ============================================================================
// FWindowStyle - Base window styling
// ============================================================================
struct FWindowStyle {
    glm::vec2 DefaultSize = {300.0f, 200.0f};
    glm::vec2 DefaultPosition = {100.0f, 100.0f};
    glm::vec2 MinSize = {100.0f, 50.0f};
    float ResizeGripSize = 20.0f;
    float ResizeGripHitSize = 15.0f;
    float HandleDotSize = 2.0f;
    float HandleDotSpacing = 4.0f;
    float ShadowOffset = 4.0f;
    glm::vec4 Background = {0.1f, 0.1f, 0.1f, 1.0f};
    glm::vec4 ShadowColor = {0.0f, 0.0f, 0.0f, 0.3f};
    glm::vec4 ResizeGripColor = {0.4f, 0.4f, 0.4f, 0.5f};
    glm::vec4 ContentBackground = {0.15f, 0.15f, 0.15f, 0.95f};
    FMargin ContentPadding = FMargin(4.0f);
    
    FWindowStyle& defaultSize(const glm::vec2& s) { DefaultSize = s; return *this; }
    FWindowStyle& defaultPosition(const glm::vec2& p) { DefaultPosition = p; return *this; }
    FWindowStyle& minSize(const glm::vec2& s) { MinSize = s; return *this; }
    FWindowStyle& resizeGripSize(float s) { ResizeGripSize = s; return *this; }
    FWindowStyle& shadowOffset(float o) { ShadowOffset = o; return *this; }
    FWindowStyle& background(const glm::vec4& c) { Background = c; return *this; }
    FWindowStyle& shadowColor(const glm::vec4& c) { ShadowColor = c; return *this; }
};

// ============================================================================
// FTitleBarStyle - Title bar styling
// ============================================================================
struct FTitleBarStyle {
    float Height = 28.0f;
    float DefaultWidth = 200.0f;
    float TextOffsetX = 8.0f;
    float TextOffsetY = 18.0f;
    glm::vec4 Background = {0.25f, 0.25f, 0.25f, 1.0f};
    glm::vec4 TextColor = {0.9f, 0.9f, 0.9f, 1.0f};
    glm::vec4 CloseButtonColor = {0.8f, 0.2f, 0.2f, 1.0f};
    glm::vec4 CloseButtonTextColor = {1.0f, 1.0f, 1.0f, 1.0f};
    
    FTitleBarStyle& height(float h) { Height = h; return *this; }
    FTitleBarStyle& defaultWidth(float w) { DefaultWidth = w; return *this; }
    FTitleBarStyle& textOffsetX(float x) { TextOffsetX = x; return *this; }
    FTitleBarStyle& textOffsetY(float y) { TextOffsetY = y; return *this; }
    FTitleBarStyle& background(const glm::vec4& c) { Background = c; return *this; }
    FTitleBarStyle& textColor(const glm::vec4& c) { TextColor = c; return *this; }
    FTitleBarStyle& closeButtonColor(const glm::vec4& c) { CloseButtonColor = c; return *this; }
};

// ============================================================================
// FModalDialogStyle - Modal dialog popup
// ============================================================================
struct FModalDialogStyle {
    glm::vec4 OverlayColor = {0.0f, 0.0f, 0.0f, 0.5f};
    glm::vec4 Background = {0.24f, 0.23f, 0.22f, 1.0f};
    glm::vec4 TitleBarColor = {0.20f, 0.19f, 0.18f, 1.0f};
    glm::vec4 TitleTextColor = {0.95f, 0.95f, 0.95f, 1.0f};
    glm::vec4 CloseButtonColor = {0.6f, 0.2f, 0.2f, 0.8f};
    float CornerRadius = 6.0f;
    float TitleBarHeight = 32.0f;
    float ShadowOffset = 6.0f;
    float CloseButtonPadding = 4.0f;
    float TextOffsetX = 12.0f;
    float TextOffsetY = 20.0f;
    float CloseButtonTextX = 6.0f;
    float CloseButtonTextY = 16.0f;
    bool EnableBlur = true;
    float BlurStrength = 0.6f;
    bool CloseOnOverlayClick = true;
    FMargin Padding = FMargin(16);
    
    FModalDialogStyle& overlayColor(const glm::vec4& c) { OverlayColor = c; return *this; }
    FModalDialogStyle& background(const glm::vec4& c) { Background = c; return *this; }
    FModalDialogStyle& titleBarColor(const glm::vec4& c) { TitleBarColor = c; return *this; }
    FModalDialogStyle& titleTextColor(const glm::vec4& c) { TitleTextColor = c; return *this; }
    FModalDialogStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FModalDialogStyle& titleBarHeight(float h) { TitleBarHeight = h; return *this; }
    FModalDialogStyle& padding(const FMargin& m) { Padding = m; return *this; }
    FModalDialogStyle& shadowOffset(float o) { ShadowOffset = o; return *this; }
    FModalDialogStyle& enableBlur(bool b) { EnableBlur = b; return *this; }
    FModalDialogStyle& blurStrength(float s) { BlurStrength = s; return *this; }
    FModalDialogStyle& closeOnOverlayClick(bool c) { CloseOnOverlayClick = c; return *this; }
};

// ============================================================================
// FPopupStyle - Generic popup container
// ============================================================================
struct FPopupStyle {
    glm::vec4 Background = {0.22f, 0.21f, 0.20f, 0.98f};
    glm::vec4 BorderColor = {0.45f, 0.44f, 0.43f, 1.0f};
    glm::vec4 ShadowColor = {0.0f, 0.0f, 0.0f, 0.3f};
    float BorderWidth = 1.0f;
    float CornerRadius = 4.0f;
    float ShadowOffset = 4.0f;
    FMargin Padding = FMargin(8);
    
    FPopupStyle& background(const glm::vec4& c) { Background = c; return *this; }
    FPopupStyle& borderColor(const glm::vec4& c) { BorderColor = c; return *this; }
    FPopupStyle& borderWidth(float w) { BorderWidth = w; return *this; }
    FPopupStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FPopupStyle& padding(const FMargin& m) { Padding = m; return *this; }
    FPopupStyle& shadowOffset(float o) { ShadowOffset = o; return *this; }
};

// ============================================================================
// FFloatingPanelStyle - Floating window panel
// ============================================================================
struct FFloatingPanelStyle {
    glm::vec4 Background = {0.20f, 0.19f, 0.18f, 0.98f};
    glm::vec4 HeaderBackground = {0.24f, 0.23f, 0.22f, 1.0f};
    glm::vec4 HeaderText = {0.9f, 0.9f, 0.9f, 1.0f};
    glm::vec4 BorderColor = {0.38f, 0.37f, 0.36f, 1.0f};
    glm::vec4 CloseButtonColor = {0.85f, 0.3f, 0.3f, 1.0f};
    float HeaderHeight = 28.0f;
    float TextOffsetX = 10.0f;
    float TextCenterY = 4.0f;
    float CloseButtonRightPadding = 24.0f;
    float CornerRadius = 4.0f;
    float BorderWidth = 1.0f;
    float GripSize = 12.0f;
    float ResizeGripHitSize = 15.0f;
    float HandleDotSize = 2.0f;
    float HandleDotSpacing = 4.0f;
    float ShadowOffset = 4.0f;
    float CloseButtonPadding = 4.0f;
    float CloseButtonCornerRadius = 3.0f;
    float ShadowOffset1 = 2.0f;
    float ShadowOffset2 = 4.0f;
    glm::vec4 ShadowColor1 = {0.0f, 0.0f, 0.0f, 0.1f};
    glm::vec4 ShadowColor2 = {0.0f, 0.0f, 0.0f, 0.2f};
    glm::vec4 SeparatorColor = {0.1f, 0.1f, 0.1f, 0.5f};
    float SeparatorHeight = 1.0f;
    FMargin ContentPadding = FMargin(10.0f);
    glm::vec2 MinSize = {100.0f, 50.0f};
    
    FFloatingPanelStyle& background(const glm::vec4& c) { Background = c; return *this; }
    FFloatingPanelStyle& headerBackground(const glm::vec4& c) { HeaderBackground = c; return *this; }
    FFloatingPanelStyle& headerText(const glm::vec4& c) { HeaderText = c; return *this; }
    FFloatingPanelStyle& borderColor(const glm::vec4& c) { BorderColor = c; return *this; }
    FFloatingPanelStyle& headerHeight(float h) { HeaderHeight = h; return *this; }
    FFloatingPanelStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FFloatingPanelStyle& borderWidth(float w) { BorderWidth = w; return *this; }
    FFloatingPanelStyle& gripSize(float s) { GripSize = s; return *this; }
    FFloatingPanelStyle& shadowOffset(float o) { ShadowOffset = o; return *this; }
};

// ============================================================================
// FDockPanelStyle - Dockable panel
// ============================================================================
struct FDockPanelStyle {
    glm::vec4 Background = {0.15f, 0.15f, 0.17f, 1.0f};
    glm::vec4 HeaderBackground = {0.2f, 0.2f, 0.22f, 1.0f};
    glm::vec4 HeaderText = {0.9f, 0.9f, 0.9f, 1.0f};
    glm::vec4 BorderColor = {0.3f, 0.3f, 0.35f, 1.0f};
    glm::vec4 CloseButtonNormal = {0.3f, 0.3f, 0.35f, 1.0f};
    glm::vec4 CloseButtonHovered = {0.8f, 0.2f, 0.2f, 1.0f};
    float HeaderHeight = 26.0f;
    float BorderWidth = 1.0f;
    float CloseButtonPadding = 4.0f;
    float TextOffsetX = 8.0f;
    float TextCenterY = 4.0f;
    float CloseButtonTextX = 4.0f;
    float CloseButtonTextY = 12.0f;
    glm::vec2 MinSize = {150.0f, 100.0f};
    FMargin ContentPadding = FMargin(4.0f);
    uint64_t DoubleClickThreshold = 300; // ms
    
    FDockPanelStyle& background(const glm::vec4& c) { Background = c; return *this; }
    FDockPanelStyle& headerBackground(const glm::vec4& c) { HeaderBackground = c; return *this; }
    FDockPanelStyle& headerText(const glm::vec4& c) { HeaderText = c; return *this; }
    FDockPanelStyle& borderColor(const glm::vec4& c) { BorderColor = c; return *this; }
    FDockPanelStyle& headerHeight(float h) { HeaderHeight = h; return *this; }
    FDockPanelStyle& borderWidth(float w) { BorderWidth = w; return *this; }
    FDockPanelStyle& contentPadding(const FMargin& m) { ContentPadding = m; return *this; }
    FDockPanelStyle& doubleClickThreshold(uint64_t ms) { DoubleClickThreshold = ms; return *this; }
};

// ============================================================================
// FDockSpaceStyle - Dock space container
// ============================================================================
// Tab Bar Style
// ============================================================================
struct FTabBarStyle {
    float TabHeight = 24.0f;
    glm::vec4 Background = {0.15f, 0.15f, 0.17f, 1.0f};
    glm::vec4 TabNormal = {0.2f, 0.2f, 0.22f, 1.0f};
    glm::vec4 TabHovered = {0.25f, 0.25f, 0.28f, 1.0f};
    glm::vec4 TabActive = {0.3f, 0.3f, 0.35f, 1.0f};
    glm::vec4 TextColor = {0.9f, 0.9f, 0.9f, 1.0f};
    float TabPadding = 8.0f;
    float TabMinWidth = 80.0f;
    float MaxTabWidth = 150.0f;
    float CloseButtonSize = 16.0f;
    float CloseButtonPadding = 4.0f;
};

// ============================================================================
struct FDockSpaceStyle {
    glm::vec4 Background = {0.12f, 0.12f, 0.14f, 1.0f};
    glm::vec4 SplitterColor = {0.25f, 0.25f, 0.28f, 1.0f};
    glm::vec4 SplitterHoverColor = {0.4f, 0.4f, 0.45f, 1.0f};
    glm::vec4 SplitterActiveColor = {0.5f, 0.6f, 0.9f, 1.0f};
    glm::vec4 DropHighlight = {0.3f, 0.5f, 0.8f, 0.3f};
    float SplitterSize = 4.0f;
    float MinPanelSize = 100.0f;
    float DragThreshold = 20.0f;
    FTabBarStyle TabStyle;
    
    FDockSpaceStyle& background(const glm::vec4& c) { Background = c; return *this; }
    FDockSpaceStyle& splitterColor(const glm::vec4& c) { SplitterColor = c; return *this; }
    FDockSpaceStyle& splitterHoverColor(const glm::vec4& c) { SplitterHoverColor = c; return *this; }
    FDockSpaceStyle& splitterActiveColor(const glm::vec4& c) { SplitterActiveColor = c; return *this; }
    FDockSpaceStyle& dropHighlight(const glm::vec4& c) { DropHighlight = c; return *this; }
    FDockSpaceStyle& splitterSize(float s) { SplitterSize = s; return *this; }
    FDockSpaceStyle& minPanelSize(float s) { MinPanelSize = s; return *this; }
    FDockSpaceStyle& dragThreshold(float t) { DragThreshold = t; return *this; }
};

} // namespace Engivix::UI

