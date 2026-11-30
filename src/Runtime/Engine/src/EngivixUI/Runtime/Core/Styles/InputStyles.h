#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

// ============================================================================
// FEditableTextStyle - Single-line text input
// ============================================================================
struct FEditableTextStyle {
    FBrush Background = FBrush::Color({0.16f, 0.15f, 0.14f, 1.0f});
    FBrush BackgroundFocused = FBrush::Color({0.21f, 0.20f, 0.19f, 1.0f});
    FBrush BorderColor = FBrush::Color({0.45f, 0.44f, 0.43f, 1.0f});
    FBrush BorderFocusedColor = FBrush::Color({0.3f, 0.6f, 0.9f, 1.0f}); // Keep distinct focus color
    FBrush CursorColor = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    FBrush SelectionColor = FBrush::Color({0.2f, 0.4f, 0.8f, 0.5f});
    FBrush TextBrush = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    FBrush PlaceholderBrush = FBrush::Color({0.5f, 0.5f, 0.5f, 1.0f});
    float BorderWidth = 1.0f;
    CornerSpec Corners = CornerSpec(4.0f);
    FMargin Padding = FMargin(6, 4);

    FEditableTextStyle& background(const FBrush& v) { Background = v; return *this; }
    FEditableTextStyle& backgroundFocused(const FBrush& v) { BackgroundFocused = v; return *this; }
    FEditableTextStyle& borderColor(const FBrush& v) { BorderColor = v; return *this; }
    FEditableTextStyle& borderFocusedColor(const FBrush& v) { BorderFocusedColor = v; return *this; }
    FEditableTextStyle& cursorColor(const FBrush& v) { CursorColor = v; return *this; }
    FEditableTextStyle& selectionColor(const FBrush& v) { SelectionColor = v; return *this; }
    FEditableTextStyle& textBrush(const FBrush& v) { TextBrush = v; return *this; }
    FEditableTextStyle& placeholderBrush(const FBrush& v) { PlaceholderBrush = v; return *this; }
    FEditableTextStyle& borderWidth(float v) { BorderWidth = v; return *this; }
    FEditableTextStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FEditableTextStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; } // Backward compat
    FEditableTextStyle& padding(const FMargin& v) { Padding = v; return *this; }

    template<typename Func>
    FEditableTextStyle& Mixin(Func&& func) { func(*this); return *this; }
};

// ============================================================================
// FMultiLineTextStyle - Multi-line text area
// ============================================================================
struct FMultiLineTextStyle {
    FBrush Background = FBrush::Color({0.13f, 0.12f, 0.11f, 1.0f});
    FBrush BackgroundFocused = FBrush::Color({0.16f, 0.15f, 0.14f, 1.0f});
    FBrush BorderColor = FBrush::Color({0.35f, 0.34f, 0.33f, 1.0f});
    FBrush BorderFocusedColor = FBrush::Color({0.3f, 0.6f, 0.9f, 1.0f});
    FBrush CursorColor = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    FBrush SelectionColor = FBrush::Color({0.2f, 0.4f, 0.8f, 0.5f});
    FBrush LineNumberBg = FBrush::Color({0.08f, 0.08f, 0.1f, 1.0f});
    glm::vec4 TextColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 PlaceholderColor = {0.5f, 0.5f, 0.5f, 1.0f};
    glm::vec4 LineNumberColor = {0.5f, 0.5f, 0.6f, 1.0f};
    float BorderWidth = 1.0f;
    CornerSpec Corners = CornerSpec(4.0f);
    FMargin Padding = FMargin(8, 6);
    bool ShowLineNumbers = false;

    FMultiLineTextStyle& background(const FBrush& v) { Background = v; return *this; }
    FMultiLineTextStyle& backgroundFocused(const FBrush& v) { BackgroundFocused = v; return *this; }
    FMultiLineTextStyle& borderColor(const FBrush& v) { BorderColor = v; return *this; }
    FMultiLineTextStyle& borderFocusedColor(const FBrush& v) { BorderFocusedColor = v; return *this; }
    FMultiLineTextStyle& cursorColor(const FBrush& v) { CursorColor = v; return *this; }
    FMultiLineTextStyle& selectionColor(const FBrush& v) { SelectionColor = v; return *this; }
    FMultiLineTextStyle& lineNumberBg(const FBrush& v) { LineNumberBg = v; return *this; }
    FMultiLineTextStyle& textColor(const glm::vec4& v) { TextColor = v; return *this; }
    FMultiLineTextStyle& placeholderColor(const glm::vec4& v) { PlaceholderColor = v; return *this; }
    FMultiLineTextStyle& lineNumberColor(const glm::vec4& v) { LineNumberColor = v; return *this; }
    FMultiLineTextStyle& borderWidth(float v) { BorderWidth = v; return *this; }
    FMultiLineTextStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FMultiLineTextStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; }
    FMultiLineTextStyle& padding(const FMargin& v) { Padding = v; return *this; }
    FMultiLineTextStyle& showLineNumbers(bool v) { ShowLineNumbers = v; return *this; }

    template<typename Func>
    FMultiLineTextStyle& Mixin(Func&& func) { func(*this); return *this; }
};

// ============================================================================
// FCheckboxStyle - Checkbox control
// ============================================================================
struct FCheckboxStyle {
    FBrush UncheckedNormal = FBrush::Color({0.3f, 0.3f, 0.3f, 1.0f});
    FBrush UncheckedHovered = FBrush::Color({0.4f, 0.4f, 0.4f, 1.0f});
    FBrush CheckedNormal = FBrush::Color({0.2f, 0.6f, 0.8f, 1.0f});
    FBrush CheckedHovered = FBrush::Color({0.3f, 0.7f, 0.9f, 1.0f});
    FBrush CheckmarkColor = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    float BoxSize = 18.0f;
    CornerSpec Corners = CornerSpec(3.0f);

    FCheckboxStyle& uncheckedNormal(const FBrush& v) { UncheckedNormal = v; return *this; }
    FCheckboxStyle& uncheckedHovered(const FBrush& v) { UncheckedHovered = v; return *this; }
    FCheckboxStyle& checkedNormal(const FBrush& v) { CheckedNormal = v; return *this; }
    FCheckboxStyle& checkedHovered(const FBrush& v) { CheckedHovered = v; return *this; }
    FCheckboxStyle& checkmarkColor(const FBrush& v) { CheckmarkColor = v; return *this; }
    FCheckboxStyle& boxSize(float v) { BoxSize = v; return *this; }
    FCheckboxStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FCheckboxStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; }
};

// ============================================================================
// FSliderStyle - Slider control
// ============================================================================
struct FSliderStyle {
    FBrush TrackColor = FBrush::Color({0.2f, 0.2f, 0.2f, 1.0f});
    FBrush FillColor = FBrush::Color({0.2f, 0.6f, 0.8f, 1.0f});
    FBrush ThumbColor = FBrush::Color({0.9f, 0.9f, 0.9f, 1.0f});
    FBrush ThumbHoveredColor = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    float TrackHeight = 4.0f;
    float ThumbSize = 16.0f;
    CornerSpec Corners = CornerSpec(2.0f);

    FSliderStyle& trackColor(const FBrush& v) { TrackColor = v; return *this; }
    FSliderStyle& fillColor(const FBrush& v) { FillColor = v; return *this; }
    FSliderStyle& thumbColor(const FBrush& v) { ThumbColor = v; return *this; }
    FSliderStyle& thumbHoveredColor(const FBrush& v) { ThumbHoveredColor = v; return *this; }
    FSliderStyle& trackHeight(float v) { TrackHeight = v; return *this; }
    FSliderStyle& thumbSize(float v) { ThumbSize = v; return *this; }
    FSliderStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FSliderStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; }
};

// ============================================================================
// FRangeSliderStyle - Range slider with min/max
// ============================================================================
struct FRangeSliderStyle {
    FBrush Track = FBrush::Color({0.2f, 0.2f, 0.2f, 1.0f});
    FBrush Range = FBrush::Color({0.2f, 0.6f, 0.9f, 1.0f});
    FBrush Thumb = FBrush::Color({0.9f, 0.9f, 0.9f, 1.0f});
    float Height = 4.0f;
    float ThumbSize = 12.0f;

    FRangeSliderStyle& track(const FBrush& v) { Track = v; return *this; }
    FRangeSliderStyle& range(const FBrush& v) { Range = v; return *this; }
    FRangeSliderStyle& thumb(const FBrush& v) { Thumb = v; return *this; }
    FRangeSliderStyle& height(float v) { Height = v; return *this; }
    FRangeSliderStyle& thumbSize(float v) { ThumbSize = v; return *this; }
};

// ============================================================================
// FSwitchStyle - Toggle switch
// ============================================================================
struct FSwitchStyle {
    FBrush TrackOff = FBrush::None();  // Use Theme.BackgroundTertiary if None
    FBrush TrackOn = FBrush::None();   // Use Theme.AccentPrimary if None
    FBrush Thumb = FBrush::None();     // Use Theme.ForegroundPrimary if None
    float Width = 40.0f;
    float Height = 20.0f;
    float ThumbPadding = 2.0f;

    FSwitchStyle& trackOff(const FBrush& v) { TrackOff = v; return *this; }
    FSwitchStyle& trackOn(const FBrush& v) { TrackOn = v; return *this; }
    FSwitchStyle& thumb(const FBrush& v) { Thumb = v; return *this; }
    FSwitchStyle& width(float v) { Width = v; return *this; }
    FSwitchStyle& height(float v) { Height = v; return *this; }
    FSwitchStyle& thumbPadding(float v) { ThumbPadding = v; return *this; }
};

// ============================================================================
// FSpinBoxStyle - Numeric input with buttons
// ============================================================================
struct FSpinBoxStyle {
    FBrush Background = FBrush::Color({0.15f, 0.15f, 0.17f, 1.0f});
    FBrush BackgroundHovered = FBrush::Color({0.18f, 0.18f, 0.2f, 1.0f});
    FBrush Border = FBrush::Color({0.35f, 0.35f, 0.38f, 1.0f});
    FBrush BorderFocused = FBrush::Color({0.4f, 0.6f, 0.9f, 1.0f});
    FBrush Text = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    FBrush Button = FBrush::Color({0.25f, 0.25f, 0.28f, 1.0f});
    FBrush ButtonHovered = FBrush::Color({0.35f, 0.35f, 0.4f, 1.0f});
    FBrush ButtonPressed = FBrush::Color({0.2f, 0.2f, 0.22f, 1.0f});
    FBrush Arrow = FBrush::Color({0.7f, 0.7f, 0.7f, 1.0f});
    FMargin Padding = FMargin(8, 4);
    CornerSpec Corners = CornerSpec(4.0f);
    float ButtonWidth = 28.0f;

    FSpinBoxStyle& background(const FBrush& v) { Background = v; return *this; }
    FSpinBoxStyle& backgroundHovered(const FBrush& v) { BackgroundHovered = v; return *this; }
    FSpinBoxStyle& border(const FBrush& v) { Border = v; return *this; }
    FSpinBoxStyle& borderFocused(const FBrush& v) { BorderFocused = v; return *this; }
    FSpinBoxStyle& text(const FBrush& v) { Text = v; return *this; }
    FSpinBoxStyle& button(const FBrush& v) { Button = v; return *this; }
    FSpinBoxStyle& buttonHovered(const FBrush& v) { ButtonHovered = v; return *this; }
    FSpinBoxStyle& buttonPressed(const FBrush& v) { ButtonPressed = v; return *this; }
    FSpinBoxStyle& arrow(const FBrush& v) { Arrow = v; return *this; }
    FSpinBoxStyle& padding(const FMargin& v) { Padding = v; return *this; }
    FSpinBoxStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FSpinBoxStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; }
    FSpinBoxStyle& buttonWidth(float v) { ButtonWidth = v; return *this; }
};

// ============================================================================
// FComboBoxStyle - Dropdown selection
// ============================================================================
struct FComboBoxStyle {
    FBrush Background = FBrush::Color({0.18f, 0.18f, 0.2f, 1.0f});
    FBrush BackgroundHovered = FBrush::Color({0.22f, 0.22f, 0.25f, 1.0f});
    FBrush Border = FBrush::Color({0.35f, 0.35f, 0.38f, 1.0f});
    FBrush Text = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    FBrush Placeholder = FBrush::Color({0.5f, 0.5f, 0.5f, 1.0f});
    FBrush Arrow = FBrush::Color({0.7f, 0.7f, 0.7f, 1.0f});
    FBrush DropdownBackground = FBrush::Color({0.15f, 0.15f, 0.17f, 1.0f});
    FBrush DropdownBorder = FBrush::Color({0.4f, 0.4f, 0.45f, 1.0f});
    FBrush ItemHovered = FBrush::Color({0.3f, 0.5f, 0.8f, 1.0f});
    FBrush ItemSelected = FBrush::Color({0.25f, 0.45f, 0.75f, 1.0f});
    FMargin Padding = FMargin(10, 6);
    CornerSpec Corners = CornerSpec(4.0f);
    float DropdownMaxHeight = 200.0f;

    FComboBoxStyle& background(const FBrush& v) { Background = v; return *this; }
    FComboBoxStyle& backgroundHovered(const FBrush& v) { BackgroundHovered = v; return *this; }
    FComboBoxStyle& border(const FBrush& v) { Border = v; return *this; }
    FComboBoxStyle& text(const FBrush& v) { Text = v; return *this; }
    FComboBoxStyle& placeholder(const FBrush& v) { Placeholder = v; return *this; }
    FComboBoxStyle& arrow(const FBrush& v) { Arrow = v; return *this; }
    FComboBoxStyle& dropdownBackground(const FBrush& v) { DropdownBackground = v; return *this; }
    FComboBoxStyle& dropdownBorder(const FBrush& v) { DropdownBorder = v; return *this; }
    FComboBoxStyle& itemHovered(const FBrush& v) { ItemHovered = v; return *this; }
    FComboBoxStyle& itemSelected(const FBrush& v) { ItemSelected = v; return *this; }
    FComboBoxStyle& padding(const FMargin& v) { Padding = v; return *this; }
    FComboBoxStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FComboBoxStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; }
    FComboBoxStyle& dropdownMaxHeight(float v) { DropdownMaxHeight = v; return *this; }
};

// ============================================================================
// FSearchBoxStyle - Search input with icon
// ============================================================================
struct FSearchBoxStyle {
    FBrush Background = FBrush::Color({0.15f, 0.15f, 0.18f, 1.0f});
    FBrush BackgroundFocused = FBrush::Color({0.18f, 0.18f, 0.22f, 1.0f});
    FBrush Border = FBrush::Color({0.3f, 0.3f, 0.35f, 1.0f});
    FBrush BorderFocused = FBrush::Color({0.4f, 0.6f, 0.9f, 1.0f});
    FBrush Text = FBrush::Color({0.9f, 0.9f, 0.92f, 1.0f});
    FBrush Placeholder = FBrush::Color({0.5f, 0.5f, 0.55f, 0.7f});
    glm::vec4 PlaceholderColor = {0.5f, 0.5f, 0.55f, 0.7f}; // Explicit color
    FBrush Icon = FBrush::Color({0.6f, 0.6f, 0.65f, 1.0f});
    glm::vec4 SearchIconColor = {0.6f, 0.6f, 0.65f, 1.0f}; // Explicit icon color
    CornerSpec Corners = CornerSpec(6.0f);
    float BorderWidth = 1.0f;
    float IconSize = 14.0f;
    float Gap = 8.0f;
    FMargin Padding = FMargin(8, 6);

    FSearchBoxStyle& background(const FBrush& v) { Background = v; return *this; }
    FSearchBoxStyle& backgroundFocused(const FBrush& v) { BackgroundFocused = v; return *this; }
    FSearchBoxStyle& border(const FBrush& v) { Border = v; return *this; }
    FSearchBoxStyle& borderFocused(const FBrush& v) { BorderFocused = v; return *this; }
    FSearchBoxStyle& text(const FBrush& v) { Text = v; return *this; }
    FSearchBoxStyle& placeholder(const FBrush& v) { Placeholder = v; return *this; }
    FSearchBoxStyle& icon(const FBrush& v) { Icon = v; return *this; }
    FSearchBoxStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FSearchBoxStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; }
    FSearchBoxStyle& borderWidth(float v) { BorderWidth = v; return *this; }
    FSearchBoxStyle& iconSize(float v) { IconSize = v; return *this; }
    FSearchBoxStyle& gap(float v) { Gap = v; return *this; }
    FSearchBoxStyle& padding(const FMargin& v) { Padding = v; return *this; }
};

// ============================================================================
// FRatingStyle - Star rating control
// ============================================================================
struct FRatingStyle {
    glm::vec4 FilledColor = {1.0f, 0.8f, 0.2f, 1.0f};
    glm::vec4 EmptyColor = {0.3f, 0.3f, 0.35f, 1.0f};
    glm::vec4 HoverColor = {1.0f, 0.9f, 0.5f, 1.0f};
    float ItemSize = 20.0f;
    float Spacing = 4.0f;
    std::string Symbol = "*";

    FRatingStyle& filledColor(const glm::vec4& v) { FilledColor = v; return *this; }
    FRatingStyle& emptyColor(const glm::vec4& v) { EmptyColor = v; return *this; }
    FRatingStyle& hoverColor(const glm::vec4& v) { HoverColor = v; return *this; }
    FRatingStyle& itemSize(float v) { ItemSize = v; return *this; }
    FRatingStyle& spacing(float v) { Spacing = v; return *this; }
    FRatingStyle& symbol(const std::string& v) { Symbol = v; return *this; }
};

// ============================================================================
// FColorPickerStyle - Color selection control
// ============================================================================
struct FColorPickerStyle {
    FBrush Background = FBrush::Color({0.15f, 0.15f, 0.17f, 1.0f});
    FBrush Border = FBrush::Color({0.3f, 0.3f, 0.33f, 1.0f});
    FBrush Label = FBrush::Color({0.8f, 0.8f, 0.82f, 1.0f});
    CornerSpec Corners = CornerSpec(4.0f);
    float SliderHeight = 20.0f;
    float PreviewSize = 40.0f;
    float AlphaBarHeight = 12.0f;
    float HueBarWidth = 12.0f;
    float SelectorRadius = 6.0f;

    FColorPickerStyle& background(const FBrush& v) { Background = v; return *this; }
    FColorPickerStyle& border(const FBrush& v) { Border = v; return *this; }
    FColorPickerStyle& label(const FBrush& v) { Label = v; return *this; }
    FColorPickerStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FColorPickerStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; }
    FColorPickerStyle& sliderHeight(float v) { SliderHeight = v; return *this; }
    FColorPickerStyle& previewSize(float v) { PreviewSize = v; return *this; }
    FColorPickerStyle& alphaBarHeight(float v) { AlphaBarHeight = v; return *this; }
    FColorPickerStyle& hueBarWidth(float v) { HueBarWidth = v; return *this; }
    FColorPickerStyle& selectorRadius(float v) { SelectorRadius = v; return *this; }
};

// ============================================================================
// FDatePickerStyle - Date selection control
// ============================================================================
struct FDatePickerStyle {
    FBrush Background = FBrush::Color({0.18f, 0.18f, 0.2f, 1.0f});
    FBrush Header = FBrush::Color({0.15f, 0.15f, 0.17f, 1.0f});
    FBrush Day = FBrush::Color({0.9f, 0.9f, 0.92f, 1.0f});
    FBrush DayHovered = FBrush::Color({0.3f, 0.5f, 0.8f, 1.0f});
    FBrush DaySelected = FBrush::Color({0.2f, 0.5f, 0.9f, 1.0f});
    FBrush DayOutOfMonth = FBrush::Color({0.4f, 0.4f, 0.42f, 0.5f});
    FBrush Today = FBrush::Color({0.3f, 0.6f, 0.4f, 1.0f});
    FBrush Border = FBrush::Color({0.3f, 0.3f, 0.35f, 1.0f});
    FBrush Text = FBrush::Color({1.0f, 1.0f, 1.0f, 1.0f});
    FBrush Arrow = FBrush::Color({0.8f, 0.8f, 0.8f, 1.0f});
    FBrush Weekday = FBrush::Color({0.6f, 0.6f, 0.65f, 1.0f});
    FBrush Selected = FBrush::Color({0.2f, 0.5f, 0.9f, 1.0f});
    FBrush Hovered = FBrush::Color({0.25f, 0.25f, 0.3f, 1.0f});
    
    float CellSize = 32.0f;
    CornerSpec Corners = CornerSpec(4.0f);
    float HeaderHeight = 40.0f;
    float WeekdayHeight = 24.0f;

    FDatePickerStyle& background(const FBrush& v) { Background = v; return *this; }
    FDatePickerStyle& header(const FBrush& v) { Header = v; return *this; }
    FDatePickerStyle& day(const FBrush& v) { Day = v; return *this; }
    FDatePickerStyle& dayHovered(const FBrush& v) { DayHovered = v; return *this; }
    FDatePickerStyle& daySelected(const FBrush& v) { DaySelected = v; return *this; }
    FDatePickerStyle& dayOutOfMonth(const FBrush& v) { DayOutOfMonth = v; return *this; }
    FDatePickerStyle& today(const FBrush& v) { Today = v; return *this; }
    FDatePickerStyle& border(const FBrush& v) { Border = v; return *this; }
    FDatePickerStyle& text(const FBrush& v) { Text = v; return *this; }
    FDatePickerStyle& arrow(const FBrush& v) { Arrow = v; return *this; }
    FDatePickerStyle& weekday(const FBrush& v) { Weekday = v; return *this; }
    FDatePickerStyle& selected(const FBrush& v) { Selected = v; return *this; }
    FDatePickerStyle& hovered(const FBrush& v) { Hovered = v; return *this; }
    FDatePickerStyle& cellSize(float v) { CellSize = v; return *this; }
    FDatePickerStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FDatePickerStyle& cornerRadius(float v) { Corners = CornerSpec(v); return *this; }
    FDatePickerStyle& headerHeight(float v) { HeaderHeight = v; return *this; }
    FDatePickerStyle& weekdayHeight(float v) { WeekdayHeight = v; return *this; }
};


// ============================================================================
// FCurveEditorStyle - Curve / Spline Editor control
// ============================================================================
struct FCurveEditorStyle {
    FBrush Background = FBrush::Color({0.12f, 0.12f, 0.14f, 1.0f});
    FBrush GridMajor = FBrush::Color({0.22f, 0.22f, 0.26f, 0.8f});
    FBrush GridMinor = FBrush::Color({0.16f, 0.16f, 0.19f, 0.5f});
    FBrush ZeroAxis = FBrush::Color({0.35f, 0.35f, 0.42f, 0.9f});
    FBrush Border = FBrush::Color({0.25f, 0.25f, 0.28f, 1.0f});
    glm::vec4 CurveColor = {0.2f, 0.65f, 1.0f, 1.0f};
    glm::vec4 CurveFillColor = {0.2f, 0.65f, 1.0f, 0.15f};
    glm::vec4 KeyColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 KeySelectedColor = {1.0f, 0.75f, 0.2f, 1.0f};
    glm::vec4 TangentLineColor = {0.7f, 0.7f, 0.75f, 0.6f};
    glm::vec4 TangentHandleColor = {1.0f, 0.45f, 0.2f, 1.0f};
    glm::vec4 ScrubberColor = {1.0f, 0.25f, 0.25f, 0.85f};
    glm::vec4 TextColor = {0.6f, 0.6f, 0.65f, 1.0f};
    CornerSpec Corners = CornerSpec(4.0f);
    float CurveThickness = 2.5f;
    float KeyRadius = 5.0f;
    float TangentHandleRadius = 4.0f;
    float BorderWidth = 1.0f;

    FCurveEditorStyle& background(const FBrush& v) { Background = v; return *this; }
    FCurveEditorStyle& curveColor(const glm::vec4& v) { CurveColor = v; return *this; }
    FCurveEditorStyle& curveFillColor(const glm::vec4& v) { CurveFillColor = v; return *this; }
    FCurveEditorStyle& keyColor(const glm::vec4& v) { KeyColor = v; return *this; }
    FCurveEditorStyle& keySelectedColor(const glm::vec4& v) { KeySelectedColor = v; return *this; }
    FCurveEditorStyle& border(const FBrush& v) { Border = v; return *this; }
    FCurveEditorStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FCurveEditorStyle& curveThickness(float v) { CurveThickness = v; return *this; }
};

// ============================================================================
// FGradientRampStyle - Color Gradient Ramp control
// ============================================================================
struct FGradientRampStyle {
    FBrush Background = FBrush::Color({0.14f, 0.14f, 0.16f, 1.0f});
    FBrush Border = FBrush::Color({0.28f, 0.28f, 0.32f, 1.0f});
    glm::vec4 StopBorderColor = {1.0f, 1.0f, 1.0f, 0.9f};
    glm::vec4 StopSelectedBorderColor = {1.0f, 0.8f, 0.2f, 1.0f};
    CornerSpec Corners = CornerSpec(4.0f);
    float RampHeight = 22.0f;
    float StopPinWidth = 10.0f;
    float StopPinHeight = 12.0f;
    float BorderWidth = 1.0f;

    FGradientRampStyle& background(const FBrush& v) { Background = v; return *this; }
    FGradientRampStyle& border(const FBrush& v) { Border = v; return *this; }
    FGradientRampStyle& corners(const CornerSpec& v) { Corners = v; return *this; }
    FGradientRampStyle& rampHeight(float v) { RampHeight = v; return *this; }
};

} // namespace Engivix::UI

