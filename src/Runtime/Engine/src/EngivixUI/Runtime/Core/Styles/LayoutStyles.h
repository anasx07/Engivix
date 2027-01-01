#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "EngivixUI/Runtime/Core/Styles/ButtonStyles.h"

namespace Engivix::UI {

// ============================================================================
// FTabViewStyle - Tab container styling
// ============================================================================
// ============================================================================
// FTabViewStyle - Tab container styling
// ============================================================================
struct FTabViewStyle {
    // Tab button colors
    glm::vec4 TabNormal    = {0.0f, 0.0f, 0.0f, 0.0f};     // Transparent inactive
    glm::vec4 TabActive    = {0.18f, 0.18f, 0.20f, 1.0f};   // Active surface
    glm::vec4 TabHovered   = {1.0f, 1.0f, 1.0f, 0.06f};     // Hover glow
    glm::vec4 TabPressed   = {1.0f, 1.0f, 1.0f, 0.10f};     // Press flash

    // Accent underline (UE5 signature)
    glm::vec4 AccentColor  = {0.15f, 0.45f, 0.85f, 1.0f};   // Blue accent
    float AccentHeight     = 2.0f;

    // Text colors
    glm::vec4 TextActive   = {1.0f, 1.0f, 1.0f, 0.95f};     // Bright
    glm::vec4 TextInactive = {0.65f, 0.65f, 0.65f, 1.0f};    // Muted

    // Bar & content
    glm::vec4 BarBg        = {0.12f, 0.12f, 0.14f, 1.0f};   // Tab bar background
    glm::vec4 ContentBg    = {0.15f, 0.15f, 0.18f, 1.0f};   // Content background
    glm::vec4 SeparatorColor = {0.08f, 0.08f, 0.10f, 1.0f}; // Separator line
    float SeparatorHeight  = 1.0f;

    // Sizing
    float TabHeight        = 30.0f;
    float CornerRadius     = 0.0f;
    float IconSize         = 14.0f;
    float FontSize         = 11.5f;
    FMargin TabPadding     = FMargin(10, 6);
    float TabSpacing       = 0.0f;
    float IconLabelSpacing = 5.0f;

    // Fluent setters
    FTabViewStyle& tabNormal(const glm::vec4& c)    { TabNormal = c; return *this; }
    FTabViewStyle& tabActive(const glm::vec4& c)    { TabActive = c; return *this; }
    FTabViewStyle& tabHovered(const glm::vec4& c)   { TabHovered = c; return *this; }
    FTabViewStyle& tabPressed(const glm::vec4& c)   { TabPressed = c; return *this; }
    FTabViewStyle& accentColor(const glm::vec4& c)  { AccentColor = c; return *this; }
    FTabViewStyle& accentHeight(float h)             { AccentHeight = h; return *this; }
    FTabViewStyle& textActive(const glm::vec4& c)   { TextActive = c; return *this; }
    FTabViewStyle& textInactive(const glm::vec4& c) { TextInactive = c; return *this; }
    FTabViewStyle& barBg(const glm::vec4& c)        { BarBg = c; return *this; }
    FTabViewStyle& contentBg(const glm::vec4& c)    { ContentBg = c; return *this; }
    FTabViewStyle& separatorColor(const glm::vec4& c) { SeparatorColor = c; return *this; }
    FTabViewStyle& tabHeight(float h)                { TabHeight = h; return *this; }
    FTabViewStyle& cornerRadius(float r)             { CornerRadius = r; return *this; }
    FTabViewStyle& iconSize(float s)                 { IconSize = s; return *this; }
    FTabViewStyle& fontSize(float s)                 { FontSize = s; return *this; }
    FTabViewStyle& tabPadding(const FMargin& m)      { TabPadding = m; return *this; }
    FTabViewStyle& tabSpacing(float s)               { TabSpacing = s; return *this; }
};

// ============================================================================
// FAccordionStyle - Collapsible sections
// ============================================================================
struct FAccordionStyle {
    glm::vec4 HeaderColor = {0.18f, 0.18f, 0.2f, 1.0f};
    glm::vec4 HeaderHovered = {0.22f, 0.22f, 0.25f, 1.0f};
    glm::vec4 ContentColor = {0.14f, 0.14f, 0.16f, 1.0f};
    glm::vec4 BorderColor = {0.3f, 0.3f, 0.33f, 1.0f};
    glm::vec4 TextColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 ArrowColor = {0.6f, 0.6f, 0.65f, 1.0f};
    
    float HeaderHeight = 36.0f;
    float CornerRadius = 4.0f;
    float SectionSpacing = 2.0f;
    FMargin ContentPadding = FMargin(12, 8);
    
    FAccordionStyle& headerColor(const glm::vec4& c) { HeaderColor = c; return *this; }
    FAccordionStyle& headerHovered(const glm::vec4& c) { HeaderHovered = c; return *this; }
    FAccordionStyle& contentColor(const glm::vec4& c) { ContentColor = c; return *this; }
    FAccordionStyle& borderColor(const glm::vec4& c) { BorderColor = c; return *this; }
    FAccordionStyle& textColor(const glm::vec4& c) { TextColor = c; return *this; }
    FAccordionStyle& arrowColor(const glm::vec4& c) { ArrowColor = c; return *this; }
    FAccordionStyle& headerHeight(float h) { HeaderHeight = h; return *this; }
    FAccordionStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FAccordionStyle& sectionSpacing(float s) { SectionSpacing = s; return *this; }
    FAccordionStyle& contentPadding(const FMargin& m) { ContentPadding = m; return *this; }
};

// ============================================================================
// FStepWizardStyle - Step wizard navigation
// ============================================================================
struct FStepWizardStyle {
    glm::vec4 StepActiveColor = {0.3f, 0.6f, 0.9f, 1.0f};
    glm::vec4 StepDoneColor = {0.3f, 0.8f, 0.4f, 1.0f};
    glm::vec4 StepPendingColor = {0.3f, 0.3f, 0.35f, 1.0f};
    glm::vec4 LineColor = {0.4f, 0.4f, 0.45f, 1.0f};
    
    FButtonStyle ButtonStyle;
    
    FStepWizardStyle& stepActiveColor(const glm::vec4& c) { StepActiveColor = c; return *this; }
    FStepWizardStyle& stepDoneColor(const glm::vec4& c) { StepDoneColor = c; return *this; }
    FStepWizardStyle& stepPendingColor(const glm::vec4& c) { StepPendingColor = c; return *this; }
    FStepWizardStyle& lineColor(const glm::vec4& c) { LineColor = c; return *this; }
    FStepWizardStyle& buttonStyle(const FButtonStyle& s) { ButtonStyle = s; return *this; }
};

// ============================================================================
// FBreadcrumbStyle - Navigation breadcrumbs
// ============================================================================
struct FBreadcrumbStyle {
    glm::vec4 TextColor = {0.8f, 0.8f, 0.8f, 1.0f};
    glm::vec4 TextHovered = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 ActiveColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 SeparatorColor = {0.5f, 0.5f, 0.5f, 1.0f};
    glm::vec4 BackgroundHovered = {0.3f, 0.3f, 0.35f, 0.5f};
    
    std::string separator = " / ";
    float itemPadding = 6.0f;
    float height = 28.0f;
    
    FBreadcrumbStyle& textColor(const glm::vec4& c) { TextColor = c; return *this; }
    FBreadcrumbStyle& textHovered(const glm::vec4& c) { TextHovered = c; return *this; }
    FBreadcrumbStyle& activeColor(const glm::vec4& c) { ActiveColor = c; return *this; }
    FBreadcrumbStyle& separatorColor(const glm::vec4& c) { SeparatorColor = c; return *this; }
    FBreadcrumbStyle& backgroundHovered(const glm::vec4& c) { BackgroundHovered = c; return *this; }
    FBreadcrumbStyle& separatorText(const std::string& s) { separator = s; return *this; }
    FBreadcrumbStyle& itemPaddingVal(float p) { itemPadding = p; return *this; }
    FBreadcrumbStyle& heightVal(float h) { height = h; return *this; }
};

// ============================================================================
// FPaginationStyle - Page navigation
// ============================================================================
struct FPaginationStyle {
    glm::vec4 ButtonColor = {0.2f, 0.2f, 0.22f, 1.0f};
    glm::vec4 ButtonHovered = {0.3f, 0.3f, 0.35f, 1.0f};
    glm::vec4 ButtonActive = {0.35f, 0.55f, 0.85f, 1.0f};
    glm::vec4 ButtonDisabled = {0.15f, 0.15f, 0.17f, 0.5f};
    glm::vec4 TextColor = {0.9f, 0.9f, 0.9f, 1.0f};
    glm::vec4 TextDisabled = {0.5f, 0.5f, 0.5f, 1.0f};
    glm::vec4 ArrowColor = {0.7f, 0.7f, 0.7f, 1.0f};
    
    float ButtonSize = 32.0f;
    float ButtonSpacing = 4.0f;
    float CornerRadius = 4.0f;
    int MaxVisiblePages = 7;
    
    FPaginationStyle& buttonColor(const glm::vec4& c) { ButtonColor = c; return *this; }
    FPaginationStyle& buttonHovered(const glm::vec4& c) { ButtonHovered = c; return *this; }
    FPaginationStyle& buttonActive(const glm::vec4& c) { ButtonActive = c; return *this; }
    FPaginationStyle& buttonDisabled(const glm::vec4& c) { ButtonDisabled = c; return *this; }
    FPaginationStyle& textColor(const glm::vec4& c) { TextColor = c; return *this; }
    FPaginationStyle& textDisabled(const glm::vec4& c) { TextDisabled = c; return *this; }
    FPaginationStyle& arrowColor(const glm::vec4& c) { ArrowColor = c; return *this; }
    FPaginationStyle& buttonSize(float s) { ButtonSize = s; return *this; }
    FPaginationStyle& buttonSpacing(float s) { ButtonSpacing = s; return *this; }
    FPaginationStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FPaginationStyle& maxVisiblePages(int m) { MaxVisiblePages = m; return *this; }
};

// ============================================================================
// FSplitterStyle - Resizable splitter bar
// ============================================================================
struct FSplitterStyle {
    glm::vec4 SplitterColor = {0.25f, 0.25f, 0.28f, 1.0f};
    glm::vec4 SplitterHoverColor = {0.4f, 0.4f, 0.45f, 1.0f};
    glm::vec4 SplitterDragColor = {0.5f, 0.6f, 0.8f, 1.0f};
    float SplitterSize = 6.0f;
    float HitPadding = 3.0f; // Expand hit area

    FSplitterStyle& splitterColor(const glm::vec4& c) { SplitterColor = c; return *this; }
    FSplitterStyle& splitterHoverColor(const glm::vec4& c) { SplitterHoverColor = c; return *this; }
    FSplitterStyle& splitterDragColor(const glm::vec4& c) { SplitterDragColor = c; return *this; }
    FSplitterStyle& splitterSize(float s) { SplitterSize = s; return *this; }
    FSplitterStyle& hitPadding(float s) { HitPadding = s; return *this; }
};

// ============================================================================
// FScrollBoxStyle - Scrollbar styling
// ============================================================================
struct FScrollBoxStyle {
    FBrush TrackBrush = FBrush::Color({0.0f, 0.0f, 0.0f, 0.18f});
    FBrush ThumbBrush = FBrush::Color({0.55f, 0.58f, 0.65f, 0.48f});
    FBrush ThumbHoveredBrush = FBrush::Color({0.72f, 0.76f, 0.84f, 0.78f});
    FBrush ThumbDraggingBrush = FBrush::Color({0.35f, 0.65f, 0.98f, 0.95f});
    
    float Thickness = 7.0f;
    float ThumbMinSize = 28.0f;
    float ThumbRoundness = 3.5f;
    FMargin TrackPadding = FMargin(0); // Padding around track? Or inside track?
    
    FScrollBoxStyle& trackBrush(const FBrush& b) { TrackBrush = b; return *this; }
    FScrollBoxStyle& thumbBrush(const FBrush& b) { ThumbBrush = b; return *this; }
    FScrollBoxStyle& thumbHoveredBrush(const FBrush& b) { ThumbHoveredBrush = b; return *this; }
    FScrollBoxStyle& thumbDraggingBrush(const FBrush& b) { ThumbDraggingBrush = b; return *this; }
    FScrollBoxStyle& thickness(float t) { Thickness = t; return *this; }
    FScrollBoxStyle& thumbMinSize(float s) { ThumbMinSize = s; return *this; }
    FScrollBoxStyle& thumbRoundness(float r) { ThumbRoundness = r; return *this; }
};

} // namespace Engivix::UI


