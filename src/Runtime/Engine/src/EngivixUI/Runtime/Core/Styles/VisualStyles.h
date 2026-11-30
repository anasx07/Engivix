#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

// ============================================================================
// FCardStyle - Card container
// ============================================================================
// ============================================================================
// FCardStyle - Card container
// ============================================================================
struct FCardStyle {
    glm::vec4 BackgroundColor = {0.20f, 0.19f, 0.18f, 1.0f}; // Warm
    glm::vec4 HeaderColor = {0.24f, 0.23f, 0.22f, 1.0f};
    glm::vec4 FooterColor = {0.17f, 0.16f, 0.15f, 1.0f};
    glm::vec4 BorderColor = {0.35f, 0.34f, 0.33f, 1.0f};
    float CornerRadius = 6.0f;
    float BorderThickness = 1.0f;
    FMargin Padding = FMargin(12, 10);
    
    FCardStyle& background(const glm::vec4& c) { BackgroundColor = c; return *this; }
    FCardStyle& header(const glm::vec4& c) { HeaderColor = c; return *this; }
    FCardStyle& footer(const glm::vec4& c) { FooterColor = c; return *this; }
    FCardStyle& border(const glm::vec4& c) { BorderColor = c; return *this; }
    FCardStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FCardStyle& borderThickness(float t) { BorderThickness = t; return *this; }
    FCardStyle& padding(const FMargin& m) { Padding = m; return *this; }
};

// ============================================================================
// FAvatarStyle - Avatar display
// ============================================================================
struct FAvatarStyle {
    glm::vec4 BackgroundColor = {0.35f, 0.55f, 0.8f, 1.0f}; // Keep blue for Avatar default? Or make warmer?
    // Let's keep accent blue for now, or maybe shift slightly teal/purple? 
    // Actually user said "colors look cold", maybe avatars SHOULD be warm?
    // No, blue is fine for accent. Using standard blue.
    glm::vec4 TextColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 BorderColor = {0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 OnlineIndicator = {0.3f, 0.85f, 0.4f, 1.0f};
    glm::vec4 OfflineIndicator = {0.5f, 0.5f, 0.5f, 1.0f};
    glm::vec4 BusyIndicator = {0.9f, 0.3f, 0.3f, 1.0f};
    
    float BorderWidth = 0.0f;
    float IndicatorSize = 0.3f;
    
    FAvatarStyle& background(const glm::vec4& c) { BackgroundColor = c; return *this; }
    FAvatarStyle& textColor(const glm::vec4& c) { TextColor = c; return *this; }
    FAvatarStyle& border(const glm::vec4& c) { BorderColor = c; return *this; }
    FAvatarStyle& onlineIndicator(const glm::vec4& c) { OnlineIndicator = c; return *this; }
    FAvatarStyle& offlineIndicator(const glm::vec4& c) { OfflineIndicator = c; return *this; }
    FAvatarStyle& busyIndicator(const glm::vec4& c) { BusyIndicator = c; return *this; }
    FAvatarStyle& borderWidth(float w) { BorderWidth = w; return *this; }
    FAvatarStyle& indicatorSize(float s) { IndicatorSize = s; return *this; }
};

// ============================================================================
// FNotificationStyle - Toast/notification styling
// ============================================================================
struct FNotificationStyle {
    glm::vec4 InfoColor = {0.3f, 0.5f, 0.8f, 1.0f};
    glm::vec4 SuccessColor = {0.3f, 0.7f, 0.4f, 1.0f};
    glm::vec4 WarningColor = {0.9f, 0.7f, 0.2f, 1.0f};
    glm::vec4 ErrorColor = {0.8f, 0.3f, 0.3f, 1.0f};
    float CornerRadius = 6.0f;
    FMargin Padding = FMargin(12, 10);
    
    FNotificationStyle& infoColor(const glm::vec4& c) { InfoColor = c; return *this; }
    FNotificationStyle& successColor(const glm::vec4& c) { SuccessColor = c; return *this; }
    FNotificationStyle& warningColor(const glm::vec4& c) { WarningColor = c; return *this; }
    FNotificationStyle& errorColor(const glm::vec4& c) { ErrorColor = c; return *this; }
    FNotificationStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FNotificationStyle& padding(const FMargin& m) { Padding = m; return *this; }
};

// ============================================================================
// FSkeletonStyle - Loading placeholder
// ============================================================================
struct FSkeletonStyle {
    glm::vec4 BaseColor = {0.2f, 0.2f, 0.22f, 1.0f};
    glm::vec4 ShimmerColor = {0.28f, 0.28f, 0.3f, 1.0f};
    
    float CornerRadius = 4.0f;
    float ShimmerSpeed = 1.5f;
    float ShimmerWidth = 0.3f;
    
    FSkeletonStyle& baseColor(const glm::vec4& c) { BaseColor = c; return *this; }
    FSkeletonStyle& shimmerColor(const glm::vec4& c) { ShimmerColor = c; return *this; }
    FSkeletonStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FSkeletonStyle& shimmerSpeed(float s) { ShimmerSpeed = s; return *this; }
    FSkeletonStyle& shimmerWidth(float w) { ShimmerWidth = w; return *this; }
};


// ============================================================================
// FCarouselStyle - Carousel styling
// ============================================================================
struct FCarouselStyle {
    float ContentHeight = 200.0f;
    float NavButtonWidth = 40.0f;
    float NavSpacerWidth = 20.0f;
    float DotSize = 10.0f;
    float DotCornerRadius = 5.0f;
    float Spacing = 10.0f;
    FMargin ControlsPadding = FMargin(10, 5);
    glm::vec4 ControlsBackgroundColor = {0.1f, 0.1f, 0.1f, 0.5f};
    std::string PrevIcon = "chevron-left";
    std::string NextIcon = "chevron-right";
    FButtonStyle ButtonStyle;
    glm::vec4 ActiveDotColor = {1,1,1,1};
    glm::vec4 InactiveDotColor = {0.5f,0.5f,0.5f,0.5f};
    glm::vec4 BackgroundColor = {0,0,0,0};
    
    FCarouselStyle& contentHeight(float h) { ContentHeight = h; return *this; }
    FCarouselStyle& navButtonWidth(float w) { NavButtonWidth = w; return *this; }
    FCarouselStyle& dotSize(float s) { DotSize = s; return *this; }
    FCarouselStyle& spacing(float s) { Spacing = s; return *this; }
};

// ============================================================================
// FRatingStarsStyle - Star rating colors
// ============================================================================
struct FRatingStarsStyle {
    glm::vec4 FilledColor = {1.0f, 0.9f, 0.2f, 1.0f};   // Yellow
    glm::vec4 EmptyColor = {0.3f, 0.3f, 0.35f, 1.0f};   // Gray
    glm::vec4 HoverColor = {1.0f, 0.95f, 0.4f, 1.0f};   // Bright yellow
    
    FRatingStarsStyle& filledColor(const glm::vec4& c) { FilledColor = c; return *this; }
    FRatingStarsStyle& emptyColor(const glm::vec4& c) { EmptyColor = c; return *this; }
    FRatingStarsStyle& hoverColor(const glm::vec4& c) { HoverColor = c; return *this; }
};

} // namespace Engivix::UI

