#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Styles/StyleTheme.h"
#include "EngivixUI/Runtime/Core/Styles/ButtonStyles.h"
#include "EngivixUI/Runtime/Core/Styles/WindowStyles.h"
#include "EngivixUI/Runtime/Core/Styles/LayoutStyles.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"
#include "EngivixUI/Runtime/Core/Styles/VisualStyles.h"
#include "EngivixUI/Runtime/Core/Styles/TextStyles.h"
#include <functional>
#include <vector>
#include <algorithm>
#include <memory>
#include <cmath>

namespace Engivix::UI {

// Forward declarations of style structs (if needed for older code, but we include headers above)
class FStyleTheme;

// ============================================================================
// Theme - Centralized theme singleton with static style accessors
// ============================================================================
class ENG_UI_CORE_API Theme {
public:
    //-------------------------------------------------------------------------
    // Singleton Access
    //-------------------------------------------------------------------------
    
    /// Get the active style registry
    static FStyleTheme& get();
    
    //-------------------------------------------------------------------------
    // Palette Colors (Delegates to Active Theme's Palette)
    //-------------------------------------------------------------------------
    
    static const glm::vec4& backgroundPrimary()   { return get().getPalette().Background; }
    static const glm::vec4& backgroundSecondary() { return get().getPalette().Surface; }
    static const glm::vec4& backgroundTertiary()  { return get().getPalette().SurfaceVariant; }
    static const glm::vec4& foregroundPrimary()   { return get().getPalette().OnBackground; }
    static const glm::vec4& foregroundSecondary() { return get().getPalette().OnSurface; }
    static const glm::vec4& foregroundDisabled()  { return get().getPalette().Outline; } 
    static const glm::vec4& accentPrimary()       { return get().getPalette().Primary; }
    static const glm::vec4& accentHover()         { return get().getPalette().PrimaryVariant; }
    static const glm::vec4& accentPressed()       { return get().getPalette().Secondary; } 
    static const glm::vec4& borderColor()         { return get().getPalette().Outline; }
    static const glm::vec4& errorColor()          { return get().getPalette().Error; }
    static const glm::vec4& successColor()        { return get().getPalette().Success; }
    static const glm::vec4& warningColor()        { return get().getPalette().Warning; }
    
    //-------------------------------------------------------------------------
    // Common Metrics (convenience accessors)
    //-------------------------------------------------------------------------
    
    static float cornerRadiusSmall()  { return get().getFloat("CornerRadius.Small", 2.0f); }
    static float cornerRadiusMedium() { return get().getFloat("CornerRadius.Medium", 4.0f); }
    static float cornerRadiusLarge()  { return get().getFloat("CornerRadius.Large", 8.0f); }
    static float borderWidth()        { return 1.0f; } 
    static float spacingSmall()       { return get().getFloat("Spacing.Small", 4.0f); }
    static float spacingMedium()      { return get().getFloat("Spacing.Medium", 8.0f); }
    static float spacingLarge()       { return get().getFloat("Spacing.Large", 16.0f); }
    
    //-------------------------------------------------------------------------
    // Animation Constants
    //-------------------------------------------------------------------------
    
    static float cursorBlinkSpeed() { return 8.0f; }
    
    static float getCursorPulseAlpha(float time) {
         return 0.65f + 0.35f * std::sin(time * cursorBlinkSpeed());
    }
    
    //-------------------------------------------------------------------------
    // Widget Styles (Registry Lookups with Default Fallbacks)
    //-------------------------------------------------------------------------
    
    static const FButtonStyle& buttonStyle() { 
        return get().getStyleValid<FButtonStyle>("Button"); 
    }
    
    static const FModalDialogStyle& modalStyle() {
        return get().getStyleValid<FModalDialogStyle>("ModalDialog");
    }
    
    static const FFloatingPanelStyle& floatingPanelStyle() {
        return get().getStyleValid<FFloatingPanelStyle>("FloatingPanel");
    }
    
    static const FDockSpaceStyle& dockSpaceStyle() {
        return get().getStyleValid<FDockSpaceStyle>("DockSpace");
    }

    static const FDockPanelStyle& dockPanelStyle() {
        return get().getStyleValid<FDockPanelStyle>("DockPanel");
    }

    static const FWindowStyle& windowStyle() {
        return get().getStyleValid<FWindowStyle>("Window");
    }

    static const FTitleBarStyle& titleBarStyle() {
        return get().getStyleValid<FTitleBarStyle>("TitleBar");
    }
    
    static const FSplitterStyle& splitterStyle() {
        return get().getStyleValid<FSplitterStyle>("Splitter");
    }
    
    static const FTabViewStyle& tabViewStyle() {
        return get().getStyleValid<FTabViewStyle>("TabView");
    }
    
    static const FMenuStyle& menuStyle() {
        return get().getStyleValid<FMenuStyle>("Menu");
    }
    
    static const FMenuItemStyle& menuItemStyle() {
        return get().getStyleValid<FMenuItemStyle>("MenuItem");
    }
    
    static const FToolbarStyle& toolbarStyle() {
        return get().getStyleValid<FToolbarStyle>("Toolbar");
    }
    
    static const FCheckboxStyle& checkboxStyle() {
        return get().getStyleValid<FCheckboxStyle>("Checkbox");
    }
    
    static const FSliderStyle& sliderStyle() {
        return get().getStyleValid<FSliderStyle>("Slider");
    }
    
    static const FSwitchStyle& switchStyle() {
        return get().getStyleValid<FSwitchStyle>("Switch");
    }
    
    static const FEditableTextStyle& editableTextStyle() {
        return get().getStyleValid<FEditableTextStyle>("EditableText");
    }
    
    static const FSearchBoxStyle& searchBoxStyle() {
        return get().getStyleValid<FSearchBoxStyle>("SearchBox");
    }
    
    static const FCardStyle& cardStyle() {
        return get().getStyleValid<FCardStyle>("Card");
    }
    
    static const FTooltipStyle& tooltipStyle() {
        return get().getStyleValid<FTooltipStyle>("Tooltip");
    }
    
    static const FNotificationStyle& notificationStyle() {
        return get().getStyleValid<FNotificationStyle>("Notification");
    }
    
    //-------------------------------------------------------------------------
    // Palette-Aware Style Generation
    //-------------------------------------------------------------------------
    
    /// Generate a button style using current palette
    static FButtonStyle makeButtonStyle() {
        FButtonStyle style;
        style.Normal = FBrush::Color(backgroundSecondary());
        style.Hovered = FBrush::Color(backgroundTertiary());
        style.Pressed = FBrush::Color(accentPressed());
        style.Disabled = FBrush::Color(foregroundDisabled());
        style.cornerRadius(cornerRadiusMedium());
        return style;
    }
    
    /// Generate an accent button style (primary action)
    static FButtonStyle makeAccentButtonStyle() {
        FButtonStyle style;
        style.Normal = FBrush::Color(accentPrimary());
        style.Hovered = FBrush::Color(accentHover());
        style.Pressed = FBrush::Color(accentPressed());
        style.Disabled = FBrush::Color(foregroundDisabled());
        style.cornerRadius(cornerRadiusMedium());
        return style;
    }
    
private:
    Theme() = default; 
};

// ============================================================================
// ThemeManager - Global theme management with reactive updates
// ============================================================================
class ENG_UI_CORE_API ThemeManager {
public:
    using ThemeChangedCallback = std::function<void()>;

    static ThemeManager& get();
    
    //-------------------------------------------------------------------------
    // Mode Switching
    //-------------------------------------------------------------------------
    
    void setDarkMode();
    void setLightMode();
    void toggleMode();
    void setCustomPalette(const FGlobalTheme& palette);
    
    //-------------------------------------------------------------------------
    // State Accessors
    //-------------------------------------------------------------------------
    
    bool isDarkMode() const { return m_isDarkMode; }
    bool isLightMode() const { return !m_isDarkMode; }
    bool isCustomPalette() const { return m_isCustomPalette; }
    
    FStyleTheme& theme();
    const FStyleTheme& theme() const;
    
    //-------------------------------------------------------------------------
    // Reactive Subscriptions
    //-------------------------------------------------------------------------
    
    size_t subscribe(ThemeChangedCallback callback);
    void unsubscribe(size_t subscriptionId);
    void notifyThemeChanged();
    
    //-------------------------------------------------------------------------
    // Preset Palettes
    //-------------------------------------------------------------------------
    
    static FGlobalTheme makeDarkPalette();
    static FGlobalTheme makeLightPalette();
    
private:
    ThemeManager();
    void init();
    void rebuildStandardStyles();
    void applyDarkPalette();
    void applyLightPalette();
    
    struct Subscription {
        size_t id;
        ThemeChangedCallback callback;
    };
    
    bool m_isDarkMode = true;
    bool m_isCustomPalette = false;
    std::shared_ptr<FStyleTheme> m_activeTheme;
    size_t m_nextSubscriptionId = 1;
    std::vector<Subscription> m_subscribers;
};

// ============================================================================
// ThemeContext - For widget context propagation
// ============================================================================
struct ENG_UI_CORE_API ThemeContext {
    FStyleTheme* activeTheme = nullptr;
    bool isDarkMode = true;
    
    static ThemeContext current();
};

} // namespace Engivix::UI





