#pragma once

#ifdef Q
#undef Q
#endif

#include <glm/glm.hpp>
#include <vector>
#include "EngivixUI/Runtime/Core/Styles/CornerShape.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"


namespace Engivix::UI {

//-----------------------------------------------------------------------------
struct RendererConstants {
    static constexpr int DefaultRoundedSegments = 16;
    static constexpr int DefaultCircleSegments = 32;
    static constexpr uint32_t InitialVertexCapacity = 32768;
    static constexpr uint32_t InitialIndexCapacity = 65536;
};

//-----------------------------------------------------------------------------
struct UIVertex {
    glm::vec2 pos;
    glm::vec2 uv;
    glm::vec4 color;
    
    UIVertex() = default;
    UIVertex(const glm::vec2& p, const glm::vec2& u, const glm::vec4& c) 
        : pos(p), uv(u), color(c) {}
};

//-----------------------------------------------------------------------------
// UNIFIED UI EFFECTS LAYOUT
// IMPORTANT: Both structs must maintain identical size for SSBO compatibility.
// Use static_assert below to catch layout mismatches at compile time.
//-----------------------------------------------------------------------------

// Effect struct size constant - update if struct layout changes
// This is shared between CPU and GPU via the shader
constexpr size_t EFFECT_STRUCT_SIZE = 176;

struct TextEffects {
    uint32_t enabled = 0;      // 0
    float smoothing = 4.0f;    // 4  (pxRange)
    float fontMode = 1.0f;     // 8  (1.0 = MTSDF)
    float outlineWidth = 0.0f; // 12
    
    glm::vec4 outlineColor = {0,0,0,1}; // 16
    
    float glowWidth = 0.0f;    // 32
    float _glowPad[3] = {0,0,0};// 36
    
    glm::vec4 glowColor = {1,1,1,0.5f}; // 48
    
    uint32_t shadowEnabled = 0; // 64
    float shadowSoftness = 0.1f; // 68
    glm::vec2 shadowOffset = {2,2}; // 72
    
    glm::vec4 shadowColor = {0,0,0,0.5f}; // 80
    
    float _pad_to_clip[8] = {0}; // 96 -> 128
    
    uint32_t clipEnabled = 0; // 128
    float _clipPad[3] = {0};  // 132
    glm::vec4 clipRect = {0,0,0,0}; // 144
    glm::vec4 clipRadii = {0,0,0,0};// 160

    bool operator==(const TextEffects& other) const {
        return enabled == other.enabled &&
               smoothing == other.smoothing &&
               fontMode == other.fontMode &&
               outlineWidth == other.outlineWidth &&
               outlineColor == other.outlineColor &&
               glowWidth == other.glowWidth &&
               glowColor == other.glowColor &&
               shadowEnabled == other.shadowEnabled &&
               shadowSoftness == other.shadowSoftness &&
               shadowOffset == other.shadowOffset &&
               shadowColor == other.shadowColor &&
               clipEnabled == other.clipEnabled &&
               clipRect == other.clipRect &&
               clipRadii == other.clipRadii;
    }
};

struct AdvancedEffects {
    glm::vec4 rectBase = {0,0,0,0};      // 0
    glm::vec4 cornerRadii = {0,0,0,0};   // 16
    glm::vec4 color = {1,1,1,1};         // 32
    
    uint32_t shadowEnabled = 0; // 48
    float shadowBlur = 0.0f;    // 52
    glm::vec2 shadowOffset = {0,0}; // 56
    
    glm::vec4 shadowColor = {0,0,0,0.5f}; // 64
    
    float borderWidth = 0.0f;   // 80
    uint32_t shadowInset = 0;   // 84
    uint32_t shadowBleed = 0;   // 88
    float _borderPad = 0.0f;    // 92
    
    glm::vec4 borderColor = {0,0,0,1}; // 96
    
    float _pad_to_clip[4] = {0}; // 112 -> 128
    
    uint32_t clipEnabled = 0; // 128
    float _clipPad[3] = {0};  // 132
    glm::vec4 clipRect = {0,0,0,0}; // 144
    glm::vec4 clipRadii = {0,0,0,0};// 160

    bool operator==(const AdvancedEffects& other) const {
        return rectBase == other.rectBase &&
               cornerRadii == other.cornerRadii &&
               color == other.color &&
               shadowEnabled == other.shadowEnabled &&
               shadowBlur == other.shadowBlur &&
               shadowOffset == other.shadowOffset &&
               shadowColor == other.shadowColor &&
               borderWidth == other.borderWidth &&
               shadowInset == other.shadowInset &&
               shadowBleed == other.shadowBleed &&
               borderColor == other.borderColor &&
               clipEnabled == other.clipEnabled &&
               clipRect == other.clipRect &&
               clipRadii == other.clipRadii;
    }
};

// Compile-time size verification - catches layout mismatches immediately
static_assert(sizeof(TextEffects) == EFFECT_STRUCT_SIZE, 
    "TextEffects size mismatch! Update EFFECT_STRUCT_SIZE or check struct padding.");
static_assert(sizeof(AdvancedEffects) == EFFECT_STRUCT_SIZE, 
    "AdvancedEffects size mismatch! Update EFFECT_STRUCT_SIZE or check struct padding.");

// Ensure both structs have identical size for SSBO compatibility
static_assert(sizeof(TextEffects) == sizeof(AdvancedEffects), 
    "TextEffects and AdvancedEffects must have identical sizes for SSBO storage.");

//-----------------------------------------------------------------------------
struct DrawCommand {
    TextureHandle texture = nullptr;
    
    // Bitfield Compression for Flags
    uint8_t scissorEnabled : 1 = 0;
    uint8_t useSDF : 1 = 0;
    uint8_t useAdvanced : 1 = 0;
    uint8_t clipShapeEnabled : 1 = 0;
    uint8_t padding : 4 = 0;
    
    RenderLayer layer = RenderLayer::Content;
    uint32_t zOrder = 0;
    uint32_t vertexStart = 0;
    uint32_t vertexCount = 0;
    uint32_t indexStart = 0;
    uint32_t indexCount = 0;
    
    // SSBO Index (Primary data source now)
    uint32_t effectIndex = 0;

    // Legacy/Fallback Structs (Keep for now if accessed directly, but could be removed if fully SSBO driven)
    TextEffects effects;
    AdvancedEffects advEffects;
    
    glm::vec4 scissorRect = {0,0,0,0};
    glm::vec4 clipRect = {0,0,0,0};
    glm::vec4 clipRadii = {0,0,0,0};
};

} // namespace Engivix::UI




