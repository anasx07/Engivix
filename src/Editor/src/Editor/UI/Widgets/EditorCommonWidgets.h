#pragma once
#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Theming/Style.h"

namespace editor {
    struct EditorColors {
        static inline glm::vec4 TextPrimary = glm::vec4(0.88f, 0.88f, 0.88f, 1.0f);        // UE5 Slate Off-White Text (#E0E0E0)
        static inline glm::vec4 TextSecondary = glm::vec4(0.58f, 0.58f, 0.58f, 1.0f);      // UE5 Slate Secondary Text (#949494)
        static inline glm::vec4 TextDisabled = glm::vec4(0.35f, 0.35f, 0.35f, 1.0f);       // UE5 Slate Disabled Text (#595959)
        static inline glm::vec4 BackgroundLight = glm::vec4(0.145f, 0.145f, 0.145f, 1.0f); // UE5 Header/Tab/Strip Background (#252525)
        static inline glm::vec4 PanelBackground = glm::vec4(0.118f, 0.118f, 0.118f, 1.0f); // UE5 Main Panel Surface Background (#1E1E1E)
        static inline glm::vec4 BackgroundDark = glm::vec4(0.086f, 0.086f, 0.086f, 1.0f);  // UE5 Inset/Canvas Background (#161616)
        static inline glm::vec4 PrimaryBlue = glm::vec4(0.0f, 0.44f, 0.88f, 1.0f);         // UE5 Signature Slate Selection Blue (#0070E0)
        static inline glm::vec4 BorderSubtle = glm::vec4(0.17f, 0.17f, 0.17f, 1.0f);       // UE5 1px Panel Outlines (#2B2B2B)
    };

    struct EditorStyles {
        static inline Engivix::UI::FButtonStyle IconButton() {
            Engivix::UI::FButtonStyle s;
            s.Normal = Engivix::UI::FBrush::Color(0.0f, 0.0f, 0.0f, 0.0f);
            s.Hovered = Engivix::UI::FBrush::Color(1.0f, 1.0f, 1.0f, 0.08f);
            s.Pressed = Engivix::UI::FBrush::Color(1.0f, 1.0f, 1.0f, 0.15f);
            s.Disabled = Engivix::UI::FBrush::Color(0.0f, 0.0f, 0.0f, 0.0f);
            s.Border = Engivix::UI::FBrush::None();
            s.BorderHovered = Engivix::UI::FBrush::None();
            s.BorderPressed = Engivix::UI::FBrush::None();
            s.BorderWidth = 0.0f;
            s.CornerConfig.uniform(3.0f);
            s.ContentPadding = Engivix::UI::FMargin(3.0f, 3.0f);
            s.NormalPadding = s.ContentPadding;
            s.HoveredPadding = s.ContentPadding;
            s.PressedPadding = s.ContentPadding;
            s.TextColor = EditorColors::TextPrimary;
            return s;
        }

        static inline Engivix::UI::FButtonStyle SecondaryButton() {
            Engivix::UI::FButtonStyle s;
            s.Normal = Engivix::UI::FBrush::Color(0.18f, 0.19f, 0.20f, 0.90f);
            s.Hovered = Engivix::UI::FBrush::Color(0.26f, 0.27f, 0.29f, 1.0f);
            s.Pressed = Engivix::UI::FBrush::Color(0.13f, 0.14f, 0.15f, 1.0f);
            s.Disabled = Engivix::UI::FBrush::Color(0.12f, 0.12f, 0.13f, 0.4f);
            s.Border = Engivix::UI::FBrush::Color(0.28f, 0.29f, 0.31f, 0.75f);
            s.BorderHovered = Engivix::UI::FBrush::Color(0.38f, 0.40f, 0.44f, 1.0f);
            s.BorderPressed = Engivix::UI::FBrush::Color(0.22f, 0.23f, 0.25f, 1.0f);
            s.BorderDisabled = Engivix::UI::FBrush::Color(0.20f, 0.20f, 0.22f, 0.3f);
            s.BorderWidth = 1.0f;
            s.CornerConfig.uniform(3.0f);
            s.ContentPadding = Engivix::UI::FMargin(8.0f, 2.0f);
            s.NormalPadding = s.ContentPadding;
            s.HoveredPadding = s.ContentPadding;
            s.PressedPadding = s.ContentPadding;
            s.TextColor = EditorColors::TextPrimary;
            return s;
        }

        static inline Engivix::UI::FButtonStyle FlatButton() {
            Engivix::UI::FButtonStyle s;
            s.Normal = Engivix::UI::FBrush::Color(0.0f, 0.0f, 0.0f, 0.0f);
            s.Hovered = Engivix::UI::FBrush::Color(1.0f, 1.0f, 1.0f, 0.06f);
            s.Pressed = Engivix::UI::FBrush::Color(1.0f, 1.0f, 1.0f, 0.12f);
            s.Disabled = Engivix::UI::FBrush::Color(0.0f, 0.0f, 0.0f, 0.0f);
            s.Border = Engivix::UI::FBrush::None();
            s.BorderHovered = Engivix::UI::FBrush::None();
            s.BorderPressed = Engivix::UI::FBrush::None();
            s.BorderWidth = 0.0f;
            s.CornerConfig.uniform(3.0f);
            s.ContentPadding = Engivix::UI::FMargin(4.0f, 2.0f);
            s.NormalPadding = s.ContentPadding;
            s.HoveredPadding = s.ContentPadding;
            s.PressedPadding = s.ContentPadding;
            s.TextColor = EditorColors::TextSecondary;
            return s;
        }

        static inline Engivix::UI::FButtonStyle AddButton() {
            Engivix::UI::FButtonStyle s;
            s.Normal = Engivix::UI::FBrush::Color(0.05f, 0.44f, 0.22f, 1.0f);
            s.Hovered = Engivix::UI::FBrush::Color(0.08f, 0.54f, 0.28f, 1.0f);
            s.Pressed = Engivix::UI::FBrush::Color(0.03f, 0.35f, 0.17f, 1.0f);
            s.Disabled = Engivix::UI::FBrush::Color(0.05f, 0.25f, 0.14f, 0.5f);
            s.Border = Engivix::UI::FBrush::Color(0.12f, 0.56f, 0.28f, 0.8f);
            s.BorderHovered = Engivix::UI::FBrush::Color(0.18f, 0.68f, 0.36f, 1.0f);
            s.BorderPressed = Engivix::UI::FBrush::Color(0.08f, 0.46f, 0.22f, 0.8f);
            s.BorderWidth = 1.0f;
            s.CornerConfig.uniform(3.0f);
            s.ContentPadding = Engivix::UI::FMargin(8.0f, 2.0f);
            s.NormalPadding = s.ContentPadding;
            s.HoveredPadding = s.ContentPadding;
            s.PressedPadding = s.ContentPadding;
            s.TextColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
            return s;
        }

        static inline Engivix::UI::FButtonStyle FilterPill(bool isSelected) {
            Engivix::UI::FButtonStyle s;
            if (isSelected) {
                s.Normal = Engivix::UI::FBrush::Color(0.08f, 0.32f, 0.58f, 0.90f);
                s.Hovered = Engivix::UI::FBrush::Color(0.12f, 0.38f, 0.68f, 0.95f);
                s.Pressed = Engivix::UI::FBrush::Color(0.06f, 0.26f, 0.48f, 1.0f);
                s.Border = Engivix::UI::FBrush::Color(0.18f, 0.55f, 0.92f, 0.95f);
                s.BorderHovered = Engivix::UI::FBrush::Color(0.28f, 0.65f, 1.0f, 1.0f);
                s.BorderPressed = Engivix::UI::FBrush::Color(0.15f, 0.48f, 0.82f, 1.0f);
                s.TextColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
            } else {
                s.Normal = Engivix::UI::FBrush::Color(0.14f, 0.145f, 0.155f, 0.75f);
                s.Hovered = Engivix::UI::FBrush::Color(0.20f, 0.21f, 0.23f, 0.95f);
                s.Pressed = Engivix::UI::FBrush::Color(0.11f, 0.115f, 0.125f, 1.0f);
                s.Border = Engivix::UI::FBrush::Color(0.24f, 0.25f, 0.27f, 0.65f);
                s.BorderHovered = Engivix::UI::FBrush::Color(0.35f, 0.37f, 0.40f, 0.9f);
                s.BorderPressed = Engivix::UI::FBrush::Color(0.20f, 0.21f, 0.22f, 0.6f);
                s.TextColor = glm::vec4(0.72f, 0.74f, 0.78f, 0.9f);
            }
            s.BorderWidth = 1.0f;
            s.CornerConfig.uniform(3.0f);
            s.ContentPadding = Engivix::UI::FMargin(8.0f, 2.0f);
            s.NormalPadding = s.ContentPadding;
            s.HoveredPadding = s.ContentPadding;
            s.PressedPadding = s.ContentPadding;
            return s;
        }

        static inline Engivix::UI::FButtonStyle DangerButton() {
            Engivix::UI::FButtonStyle s;
            s.Normal = Engivix::UI::FBrush::Color(0.58f, 0.12f, 0.12f, 0.95f);
            s.Hovered = Engivix::UI::FBrush::Color(0.72f, 0.16f, 0.16f, 1.0f);
            s.Pressed = Engivix::UI::FBrush::Color(0.42f, 0.08f, 0.08f, 1.0f);
            s.Disabled = Engivix::UI::FBrush::Color(0.28f, 0.10f, 0.10f, 0.4f);
            s.Border = Engivix::UI::FBrush::Color(0.80f, 0.22f, 0.22f, 0.85f);
            s.BorderHovered = Engivix::UI::FBrush::Color(0.92f, 0.30f, 0.30f, 1.0f);
            s.BorderPressed = Engivix::UI::FBrush::Color(0.60f, 0.15f, 0.15f, 0.9f);
            s.BorderDisabled = Engivix::UI::FBrush::Color(0.35f, 0.12f, 0.12f, 0.3f);
            s.BorderWidth = 1.0f;
            s.CornerConfig.uniform(3.0f);
            s.ContentPadding = Engivix::UI::FMargin(8.0f, 3.0f);
            s.NormalPadding = s.ContentPadding;
            s.HoveredPadding = s.ContentPadding;
            s.PressedPadding = s.ContentPadding;
            s.TextColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
            return s;
        }

        static inline Engivix::UI::FButtonStyle PrimaryButton() {
            Engivix::UI::FButtonStyle s;
            s.Normal = Engivix::UI::FBrush::Color(0.08f, 0.38f, 0.68f, 0.95f);
            s.Hovered = Engivix::UI::FBrush::Color(0.12f, 0.48f, 0.82f, 1.0f);
            s.Pressed = Engivix::UI::FBrush::Color(0.06f, 0.30f, 0.55f, 1.0f);
            s.Disabled = Engivix::UI::FBrush::Color(0.12f, 0.20f, 0.30f, 0.4f);
            s.Border = Engivix::UI::FBrush::Color(0.20f, 0.55f, 0.92f, 0.85f);
            s.BorderHovered = Engivix::UI::FBrush::Color(0.30f, 0.68f, 1.0f, 1.0f);
            s.BorderPressed = Engivix::UI::FBrush::Color(0.15f, 0.45f, 0.80f, 0.9f);
            s.BorderDisabled = Engivix::UI::FBrush::Color(0.15f, 0.25f, 0.35f, 0.3f);
            s.BorderWidth = 1.0f;
            s.CornerConfig.uniform(3.0f);
            s.ContentPadding = Engivix::UI::FMargin(8.0f, 3.0f);
            s.NormalPadding = s.ContentPadding;
            s.HoveredPadding = s.ContentPadding;
            s.PressedPadding = s.ContentPadding;
            s.TextColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
            return s;
        }

        static inline Engivix::UI::FSplitterStyle SplitterStyle() { return Engivix::UI::FSplitterStyle(); }
        
        static inline Engivix::UI::FTreeViewStyle TreeStyle() { 
            return Engivix::UI::FTreeViewStyle()
                .selectedColor({0.0f, 0.44f, 0.88f, 0.85f}); 
        }
        
        static inline Engivix::UI::FTreeViewStyle OutlinerStyle() { 
            return Engivix::UI::FTreeViewStyle()
                .showOutlinerColumns(true)
                .selectedColor({0.0f, 0.44f, 0.88f, 0.85f}); 
        }
    };
}
