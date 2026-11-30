#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include <glm/glm.hpp>
#include <vector>
#include <functional>
#include <cstdint>

namespace Engivix::UI {

class FSlateWindowElementList;

/**
 * @brief Slate Draw Element Types.
 * Directly reverse-engineered from Unreal Engine 5.8 Slate (UnrealEditor-SlateCore.dll).
 */
enum class ESlateElementType : uint8_t {
    Box = 0,            // Solid or rounded rectangle, border, shadow
    TexturedBox = 1,    // Textured quad with UVs, tint, and corner radii
    Text = 2,           // SDF / MSDF font glyph quad with text effects
    Lines = 3,          // Polyline / 2D line segments
    Gradient = 4,       // Linear or box gradient quad
    Custom = 5,         // Viewport framebuffer or custom rendering callback
    PostProcess = 6     // Blur or post-processing filter pass
};

/**
 * @brief Recorded Slate Draw Element.
 * Immutable lightweight representation of a visual primitive emitted by widgets during OnPaint.
 * In UE5 Slate, widgets DO NOT draw directly to the GPU; they emit FSlateDrawElement items
 * into an FSlateWindowElementList, which is subsequently batched, sorted, and rendered.
 */
struct ENG_UI_CORE_API FSlateDrawElement {
    ESlateElementType Type = ESlateElementType::Box;
    uint32_t LayerId = 0;
    
    // Bounds & Geometry (Absolute coordinates)
    glm::vec4 Rect = { 0.0f, 0.0f, 0.0f, 0.0f }; // x, y, width, height
    glm::vec4 UVRect = { 0.0f, 0.0f, 1.0f, 1.0f };
    
    // Visual Appearance
    TextureHandle Texture = nullptr;
    glm::vec4 TintColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    CornerSpec Corners = {};
    float BorderWidth = 0.0f;
    glm::vec4 BorderColor = { 0.0f, 0.0f, 0.0f, 0.0f };
    float ShadowBlur = 0.0f;
    glm::vec2 ShadowOffset = { 0.0f, 0.0f };
    glm::vec4 ShadowColor = { 0.0f, 0.0f, 0.0f, 0.0f };
    float Rotation = 0.0f;

    // Clipping State at time of recording
    glm::vec4 ClipRect = { -1.0f, -1.0f, -1.0f, -1.0f };
    glm::vec4 ClipCornerRadii = { 0.0f, 0.0f, 0.0f, 0.0f };

    // Text & Effect Data
    FTextEffectsBase TextEffects = {};

    // Vector Lines Data
    std::vector<glm::vec2> LinePoints = {};
    float LineWidth = 1.0f;

    // Custom Callback
    std::function<void(IUIRenderer&)> CustomCallback = nullptr;

    // --- Static UE 5.8 Slate Factory Methods ---

    static void MakeBox(
        FSlateWindowElementList& ElementList,
        uint32_t LayerId,
        const Geometry& PaintGeometry,
        const glm::vec4& Tint,
        const CornerSpec& Corners = {},
        float BorderWidth = 0.0f,
        const glm::vec4& BorderColor = {}
    );

    static void MakeBox(
        FSlateWindowElementList& ElementList,
        uint32_t LayerId,
        const glm::vec4& Rect,
        const glm::vec4& Tint,
        const CornerSpec& Corners = {},
        float BorderWidth = 0.0f,
        const glm::vec4& BorderColor = {}
    );

    static void MakeTexturedBox(
        FSlateWindowElementList& ElementList,
        uint32_t LayerId,
        const glm::vec4& Rect,
        TextureHandle Texture,
        const glm::vec4& UVRect = { 0.0f, 0.0f, 1.0f, 1.0f },
        const glm::vec4& Tint = { 1.0f, 1.0f, 1.0f, 1.0f },
        const CornerSpec& Corners = {}
    );

    static void MakeText(
        FSlateWindowElementList& ElementList,
        uint32_t LayerId,
        const glm::vec4& Rect,
        TextureHandle FontAtlas,
        const glm::vec4& UVRect,
        const glm::vec4& Tint,
        const FTextEffectsBase& Effects = {}
    );

    static void MakeLines(
        FSlateWindowElementList& ElementList,
        uint32_t LayerId,
        const std::vector<glm::vec2>& Points,
        const glm::vec4& Color,
        float LineWidth = 1.0f
    );

    static void MakeGradient(
        FSlateWindowElementList& ElementList,
        uint32_t LayerId,
        const glm::vec4& Rect,
        const glm::vec4& StartColor,
        const glm::vec4& EndColor,
        int Orientation = 0,
        CornerSpec Corners = CornerSpec()
    );

    static void MakeCustom(
        FSlateWindowElementList& ElementList,
        uint32_t LayerId,
        const glm::vec4& Rect,
        std::function<void(IUIRenderer&)> CustomCallback
    );
};

} // namespace Engivix::UI
