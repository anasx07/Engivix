#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Styles/StyleTheme.h"

// Include all style definitions
#include "EngivixUI/Runtime/Core/Styles/ButtonStyles.h"
#include "EngivixUI/Runtime/Core/Styles/LayoutStyles.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "EngivixUI/Runtime/Core/Styles/WindowStyles.h"
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"
#include "EngivixUI/Runtime/Core/Styles/DataStyles.h"
#include "EngivixUI/Runtime/Core/Styles/VisualStyles.h"
#include "EngivixUI/Runtime/Core/Styles/TextStyles.h"

namespace Engivix::UI {

//-----------------------------------------------------------------------------
// ThemeManager Implementation
//-----------------------------------------------------------------------------

ThemeManager::ThemeManager() = default;

ThemeManager& ThemeManager::get() {
    static ThemeManager s_instance;
    return s_instance;
}

void ThemeManager::init() {
    applyDarkPalette();
}

void ThemeManager::setDarkMode() {
    if (m_isDarkMode) return;
    m_isDarkMode = true;
    applyDarkPalette();
    notifyThemeChanged();
}

void ThemeManager::setLightMode() {
    if (!m_isDarkMode) return;
    m_isDarkMode = false;
    applyLightPalette();
    notifyThemeChanged();
}

void ThemeManager::toggleMode() {
    if (m_isDarkMode) setLightMode(); else setDarkMode();
}

void ThemeManager::setCustomPalette(const FGlobalTheme& palette) {
    if (!m_activeTheme) init();
    m_activeTheme->setPalette(palette);
    m_isCustomPalette = true;
    rebuildStandardStyles();
    notifyThemeChanged();
}

FStyleTheme& ThemeManager::theme() {
    if (!m_activeTheme) init();
    return *m_activeTheme;
}

const FStyleTheme& ThemeManager::theme() const {
    if (!m_activeTheme) const_cast<ThemeManager*>(this)->init();
    return *m_activeTheme;
}

size_t ThemeManager::subscribe(ThemeChangedCallback callback) {
    size_t id = m_nextSubscriptionId++;
    m_subscribers.push_back({id, std::move(callback)});
    return id;
}

void ThemeManager::unsubscribe(size_t subscriptionId) {
    m_subscribers.erase(
        std::remove_if(m_subscribers.begin(), m_subscribers.end(),
            [subscriptionId](const Subscription& s) { return s.id == subscriptionId; }),
        m_subscribers.end()
    );
}

void ThemeManager::notifyThemeChanged() {
    for (const auto& sub : m_subscribers) {
        if (sub.callback) sub.callback();
    }
}

FGlobalTheme ThemeManager::makeDarkPalette() { return FGlobalTheme::Dark(); }
FGlobalTheme ThemeManager::makeLightPalette() { return FGlobalTheme::Light(); }

void ThemeManager::applyDarkPalette() {
    if (!m_activeTheme) m_activeTheme = std::make_shared<FStyleTheme>("Dark");
    
    // Unreal Engine 5 Slate Dark Charcoal Theme
    FGlobalTheme p;
    p.Background       = glm::vec4(0.086f, 0.086f, 0.086f, 1.0f); // #161616 (UE5 Deep Canvas)
    p.Surface          = glm::vec4(0.118f, 0.118f, 0.118f, 1.0f); // #1E1E1E (UE5 Panel Surface)
    p.SurfaceVariant   = glm::vec4(0.145f, 0.145f, 0.145f, 1.0f); // #252525 (UE5 Card/Header Inset)
    
    p.Primary          = glm::vec4(0.000f, 0.439f, 0.878f, 1.0f); // #0070E0 (UE5 Signature Slate Blue)
    p.PrimaryVariant   = glm::vec4(0.100f, 0.520f, 0.950f, 1.0f); // #1A85F2 (UE5 Hover Blue)
    p.OnPrimary        = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
    
    p.Secondary        = glm::vec4(0.200f, 0.200f, 0.200f, 1.0f); // #333333
    p.OnSecondary      = glm::vec4(0.88f, 0.88f, 0.88f, 1.0f);
    
    p.OnBackground     = glm::vec4(0.88f, 0.88f, 0.88f, 1.0f);    // #E0E0E0
    p.OnSurface        = glm::vec4(0.88f, 0.88f, 0.88f, 1.0f);    // #E0E0E0
    p.OnSurfaceVariant = glm::vec4(0.58f, 0.58f, 0.58f, 1.0f);    // #949494 (Muted Slate Text)
    
    p.Outline          = glm::vec4(0.170f, 0.170f, 0.170f, 1.0f); // #2B2B2B (Subtle 1px Panel Outlines)
    p.Error            = glm::vec4(0.850f, 0.220f, 0.220f, 1.0f); // #D93838
    p.Success          = glm::vec4(0.000f, 0.750f, 0.350f, 1.0f); // #00C059
    
    p.Disabled         = glm::vec4(0.25f, 0.25f, 0.25f, 0.5f);
    
    m_activeTheme->setPalette(p);
    m_isCustomPalette = false;
    rebuildStandardStyles();
}

void ThemeManager::applyLightPalette() {
    if (!m_activeTheme) m_activeTheme = std::make_shared<FStyleTheme>("Light");
    
    // Premium Light Palette
    FGlobalTheme p;
    p.Background       = glm::vec4(0.98f, 0.98f, 0.99f, 1.0f);
    p.Surface          = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
    p.SurfaceVariant   = glm::vec4(0.94f, 0.94f, 0.95f, 1.0f);
    
    p.Primary          = glm::vec4(0.231f, 0.510f, 0.965f, 1.0f); // Blue 500
    p.PrimaryVariant   = glm::vec4(0.145f, 0.388f, 0.918f, 1.0f); // Blue 600
    p.OnPrimary        = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
    
    p.OnBackground     = glm::vec4(0.09f, 0.09f, 0.11f, 1.0f);
    p.OnSurface        = glm::vec4(0.15f, 0.15f, 0.17f, 1.0f);
    p.OnSurfaceVariant = glm::vec4(0.45f, 0.45f, 0.47f, 1.0f);
    
    p.Outline          = glm::vec4(0.85f, 0.85f, 0.87f, 1.0f);
    
    m_activeTheme->setPalette(p);
    m_isCustomPalette = false;
    rebuildStandardStyles();
}

//-----------------------------------------------------------------------------
// Standard Styles Rebuild
//-----------------------------------------------------------------------------

void ThemeManager::rebuildStandardStyles() {
    if (!m_activeTheme) return;
    
    // Helper to get palette
    const auto& palette = m_activeTheme->getPalette();
    FStyleTheme& theme = *m_activeTheme;
    
    // --- Metrics ---
    theme.set("CornerRadius.Small", 2.0f);  // Sharper
    theme.set("CornerRadius.Medium", 4.0f);
    theme.set("CornerRadius.Large", 8.0f);
    theme.set("Spacing.Small", 3.0f);
    theme.set("Spacing.Medium", 6.0f);
    theme.set("Spacing.Large", 12.0f);
    
    // --- Specific Metrics ---
    theme.set("Toolbar.Padding", 4.0f);
    theme.set("Toolbar.ButtonSpacing", 2.0f);
    theme.set("ContentBrowser.BreadcrumbHeight", 26.0f);
    
    // --- Button Styles ---
    {
        FButtonStyle button;
        // Subtle gradient or solid? Solid is cleaner for Editors.
        button.Normal = FBrush::Color(palette.SurfaceVariant).cornerRadius(4.0f);
        button.Hovered = FBrush::Color(palette.PrimaryVariant).cornerRadius(4.0f); // Bright blue hover
        button.Pressed = FBrush::Color(palette.Primary).cornerRadius(4.0f);
        button.Disabled = FBrush::Color(palette.Surface).cornerRadius(4.0f);
        button.ContentPadding = FMargin(10, 5); // More breathing room
        
        button.border(FBrush::Color(palette.Outline)).borderWidth(1.0f);
        
        theme.setStyle("Button", button);
        
        // Primary Button (Prominent)
        FButtonStyle primaryBtn = button;
        primaryBtn.Normal = FBrush::Color(palette.Primary).cornerRadius(4.0f);
        primaryBtn.Hovered = FBrush::Color(palette.PrimaryVariant).cornerRadius(4.0f);
        primaryBtn.Pressed = FBrush::Color(palette.PrimaryVariant);
        primaryBtn.borderWidth(0.0f); // No border for primary
        theme.setStyle("Button.Primary", primaryBtn);

        // Toolbar Button (Standard)
        FButtonStyle toolbarBtn;
        toolbarBtn.Normal = FBrush::Color(glm::vec4(0.0f)); // Transparent
        toolbarBtn.Hovered = FBrush::Color(palette.SurfaceVariant);
        toolbarBtn.Pressed = FBrush::Color(palette.PrimaryVariant * 0.5f);
        toolbarBtn.CornerConfig = CornerSpec(4.0f);
        toolbarBtn.ContentPadding = FMargin(6, 4);
        theme.setStyle("Button.toolbar-btn", toolbarBtn);

        // Toolbar Button (Accent)
        FButtonStyle toolbarBtnAccent = toolbarBtn;
        toolbarBtnAccent.Normal = FBrush::Color(palette.Primary * 0.8f);
        toolbarBtnAccent.Hovered = FBrush::Color(palette.Primary);
        theme.setStyle("Button.toolbar-btn-accent", toolbarBtnAccent);
    }
    
    // Modal Dialog
    {
        FModalDialogStyle style;
        style.Background = palette.Surface; // Zinc 800
        style.TitleBarColor = palette.Background; // Zinc 950
        style.TitleTextColor = palette.OnSurface;
        style.OverlayColor = glm::vec4(0.0f, 0.0f, 0.0f, 0.7f); // Darker overlay
        style.CornerRadius = 8.0f;
        style.ShadowOffset = 12.0f; 
        theme.setStyle("ModalDialog", style);
    }
    
    // Window
    {
        FWindowStyle style;
        style.Background = palette.Background; // Main BG
        style.ContentBackground = palette.Background;
        style.ShadowColor = glm::vec4(0.0f, 0.0f, 0.0f, 0.5f);
        style.ResizeGripColor = palette.Primary;
        theme.setStyle("Window", style);
    }

    // Title Bar
    {
        FTitleBarStyle style;
        style.Background = palette.Background;
        style.TextColor = palette.OnSurface;
        style.CloseButtonColor = palette.Error;
        theme.setStyle("TitleBar", style);
    }
    
    // Floating Panel
    {
        FFloatingPanelStyle style;
        style.Background = palette.Surface;
        style.BorderColor = palette.Outline;
        style.HeaderBackground = palette.SurfaceVariant; // Slightly lighter header
        style.HeaderText = palette.OnSurface;
        style.ShadowColor1 = glm::vec4(0.0f, 0.0f, 0.0f, 0.3f);
        theme.setStyle("FloatingPanel", style);
    }

    // Menu
    {
        FMenuStyle style;
        style.Background = FBrush::Color(palette.Surface);
        style.BorderColor = FBrush::Color(palette.Outline);
        style.CornerRadius = 6.0f;
        theme.setStyle("Menu", style);
    }

    // MenuBar
    {
        FMenuBarStyle style;
        style.Background = FBrush::Color(palette.Background);
        style.TextColor = FBrush::Color(palette.OnSurface);
        style.ItemHovered = FBrush::Color(palette.SurfaceVariant);
        style.ItemActive = FBrush::Color(palette.Primary);
        style.Height = 32.0f;
        theme.setStyle("MenuBar", style);
    }

    // Menu Item
    {
        FMenuItemStyle style;
        style.Background = FBrush::Color(glm::vec4(0.0f)); 
        style.HoveredBackground = FBrush::Color(palette.Primary); // Blue highlight
        style.TextColor = FBrush::Color(palette.OnSurface);
        style.DisabledColor = FBrush::Color(palette.Disabled);
        theme.setStyle("MenuItem", style);
    }

    // Editable Text
    {
        FEditableTextStyle style;
        style.Background = FBrush::Color(palette.Background).cornerRadius(4.0f);
        style.BackgroundFocused = FBrush::Color(palette.Background).cornerRadius(4.0f);
        style.BorderColor = FBrush::Color(palette.Outline);
        style.BorderFocusedColor = FBrush::Color(palette.Primary);
        style.BorderWidth = 1.0f;
        style.TextBrush = FBrush::Color(palette.OnSurface);
        style.SelectionColor = FBrush::Color(palette.PrimaryVariant);
        theme.setStyle("EditableText", style);
    }

    // Checkbox
    {
        FCheckboxStyle style;
        style.UncheckedNormal = FBrush::Color(palette.Background).cornerRadius(3.0f);
        style.UncheckedHovered = FBrush::Color(palette.Background).cornerRadius(3.0f); // Hover effect via renderer or add tint?
        // Actually usually we want hover to be visible.
        style.UncheckedHovered = FBrush::Color(palette.SurfaceVariant).cornerRadius(3.0f);
        
        style.CheckedNormal = FBrush::Color(palette.Primary).cornerRadius(3.0f);
        style.CheckedHovered = FBrush::Color(palette.PrimaryVariant).cornerRadius(3.0f);
        style.CheckmarkColor = FBrush::Color(palette.OnPrimary);
        theme.setStyle("Checkbox", style);
    }

    // Splitter
    {
        FSplitterStyle style;
        style.SplitterColor = glm::vec4(0.0f); 
        style.SplitterHoverColor = palette.Primary;
        style.SplitterDragColor = palette.PrimaryVariant;
        style.SplitterSize = 3.0f; // Thinner UE style
        style.HitPadding = 4.0f;   // But keep hit area generous
        theme.setStyle("Splitter", style);
    }

    // DockPanel
    {
        FDockPanelStyle style;
        style.Background = palette.Surface; 
        style.HeaderBackground = palette.Background; // Darker header for UE look
        style.BorderColor = palette.Outline;
        style.BorderWidth = 1.0f;
        style.HeaderHeight = 24.0f;
        style.HeaderText = palette.OnSurface;
        style.CloseButtonNormal = palette.OnSurfaceVariant;
        style.CloseButtonHovered = palette.Error; 
        theme.setStyle("DockPanel", style);
    }
    
    // --- Layout ---
    {
        // DockSpace (The Root)
        FDockSpaceStyle dock;
        dock.Background = palette.Background; // Zinc 950 (Gaps)
        
        // The Tabs
        dock.TabStyle.Background = palette.Surface; // Tab Bar strip background
        dock.TabStyle.TabNormal = palette.Surface;  // Inactive Tab (matches bar)
        dock.TabStyle.TabActive = palette.SurfaceVariant; // Active Tab (matches content)
        dock.TabStyle.TabHovered = palette.SurfaceVariant; 
        dock.TabStyle.TextColor = palette.OnSurface;
        // dock.TabStyle.ActiveTextColor = palette.Primary; // Removed as FTabViewStyle doesn't support it? 
        // Wait, FTabBarStyle (if used) supports TextColor only?
        // FDockSpaceStyle uses FTabBarStyle.
        // FTabBarStyle has TextColor. It doesn't seem to have ActiveTextColor in WindowStyles.h I viewed?
        // Let's re-check WindowStyles.h content I viewed.
        // FTabBarStyle struct: TabHeight, Background, TabNormal, TabHovered, TabActive, TextColor, TabPadding...
        // No ActiveTextColor. So I should remove that assignment too.
        
        theme.setStyle("DockSpace", dock);
        
        // TabView (Generic)
        FTabViewStyle tab;
        tab.TabNormal = palette.Surface;
        tab.TabActive = palette.SurfaceVariant;
        tab.TabHovered = palette.SurfaceVariant;
        tab.ContentBg = palette.SurfaceVariant;
        theme.setStyle("TabView", tab);
    }

    // --- Others ---
    {
        FTooltipStyle tip;
        tip.Background = FBrush::Color(palette.Surface).cornerRadius(4.0f); // Removed .border()
        tip.TextColor = palette.OnSurface;
        theme.setStyle("Tooltip", tip);
    }

    // --- Toolbar Buttons ---
    {
        FButtonStyle style;
        style.Normal = FBrush::Color({0,0,0,0}).cornerRadius(4.0f);
        style.Hovered = FBrush::Color(palette.Hover).cornerRadius(4.0f);
        style.Pressed = FBrush::Color(palette.Pressed).cornerRadius(4.0f);
        style.TextColor = palette.OnSurface;
        
        style.BorderHovered = FBrush::Color(palette.Outline);
        style.BorderPressed = FBrush::Color(palette.Primary);
        style.BorderWidth = 1.0f;
        
        theme.setStyle("Button.toolbar-btn", style);
    }
    
    {
        FButtonStyle style;
        style.Normal = FBrush::Color(palette.Primary * 0.8f).cornerRadius(4.0f);
        style.Hovered = FBrush::Color(palette.Primary).cornerRadius(4.0f);
        style.Pressed = FBrush::Color(palette.PrimaryVariant).cornerRadius(4.0f);
        style.TextColor = palette.OnPrimary;
        
        style.BorderHovered = FBrush::Color(palette.OnPrimary);
        style.BorderWidth = 1.0f;

        theme.setStyle("Button.toolbar-btn-accent", style);
    }

    // --- Search Box ---
    {
        FSearchBoxStyle style;
        // Inset UE5 Slate Search Field (#101010 background, 4px corners)
        style.Background = FBrush::Color(glm::vec4(0.065f, 0.065f, 0.070f, 1.0f)).cornerRadius(4.0f);
        style.BackgroundFocused = FBrush::Color(glm::vec4(0.045f, 0.045f, 0.050f, 1.0f)).cornerRadius(4.0f);
        
        style.Border = FBrush::Color(glm::vec4(0.18f, 0.18f, 0.19f, 1.0f));
        style.BorderFocused = FBrush::Color(palette.Primary);
        style.BorderWidth = 1.0f; 
        style.Corners = CornerSpec(4.0f);
        style.Padding = FMargin(8.0f, 4.0f);
        style.IconSize = 13.0f;
        style.Gap = 6.0f;

        style.Text = FBrush::Color(palette.OnSurface);
        style.PlaceholderColor = palette.OnSurfaceVariant;
        style.SearchIconColor = palette.OnSurfaceVariant;
        
        theme.setStyle("SearchBox", style);
    }

    // ScrollBox (Restored)
    {
        FScrollBoxStyle style;
        style.TrackBrush = FBrush::Color({0.0f, 0.0f, 0.0f, 0.18f});
        style.ThumbBrush = FBrush::Color({0.55f, 0.58f, 0.65f, 0.48f}).cornerRadius(3.5f);
        style.ThumbHoveredBrush = FBrush::Color({0.72f, 0.76f, 0.84f, 0.78f}).cornerRadius(3.5f);
        style.ThumbDraggingBrush = FBrush::Color(palette.Primary).cornerRadius(3.5f);
        style.Thickness = 7.0f;
        style.ThumbMinSize = 28.0f;
        style.ThumbRoundness = 3.5f;
        theme.setStyle("ScrollBox", style);
    }

    // --- Content Browser Extras ---
    {
        FButtonStyle style;
        style.Normal = FBrush::Color({0,0,0,0}).cornerRadius(2.0f);
        style.Hovered = FBrush::Color(palette.OnSurface, 0.05f).cornerRadius(2.0f);
        style.Pressed = FBrush::Color(palette.OnSurface, 0.1f).cornerRadius(2.0f);
        style.TextColor = palette.OnSurface;
        theme.setStyle("AssetTile", style);
    }
}

//-----------------------------------------------------------------------------
// Theme Implementation
//-----------------------------------------------------------------------------

FStyleTheme& Theme::get() { 
    return ThemeManager::get().theme(); 
}

//-----------------------------------------------------------------------------
// ThemeContext Implementation
//-----------------------------------------------------------------------------

ThemeContext ThemeContext::current() {
    return {&ThemeManager::get().theme(), ThemeManager::get().isDarkMode()};
}

} // namespace Engivix::UI







