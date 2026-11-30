#pragma once

//=============================================================================
// IFontRenderer.h - Abstract interface for font rendering
//
// Backend-agnostic interface used by both OpenGL and Vulkan renderers.
//=============================================================================

#include <string>
#include <cstdint>

namespace Engivix::UI {

struct CharData {
    float x0, y0, x1, y1; // Quad coords (screen space offset)
    float u0, v0, u1, v1; // Texture coords
    float xAdvance;       // Horizontal advance
};

// Backend-agnostic texture handle
// OpenGL: cast to/from GLuint (unsigned int)
using FontTextureHandle = void*;

class IFontRenderer {
public:
    virtual ~IFontRenderer() = default;

    virtual const CharData* getCharData(uint32_t codepoint) const = 0;
    virtual const CharData* getCharData(char c) const {
        return getCharData(static_cast<uint32_t>(static_cast<unsigned char>(c)));
    }
    virtual float getKerning(uint32_t /*codepoint1*/, uint32_t /*codepoint2*/) const { return 0.0f; }
    
    // Returns backend-specific texture handle
    // Cast to GLuint for OpenGL
    virtual FontTextureHandle getAtlasTexture() const = 0;
    
    virtual float getAscent() const = 0;
    virtual float getDescent() const = 0;
    virtual float getLineHeight() const = 0;
    
    virtual bool isInitialized() const = 0;
    virtual bool isSDF() const = 0;

    virtual float getFontSize() const = 0;
};

} // namespace Engivix::UI
