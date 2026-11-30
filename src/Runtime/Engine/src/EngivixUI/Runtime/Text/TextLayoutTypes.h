#pragma once
#include <vector>
#include <string>
#include <memory>
#include <glm/glm.hpp>

namespace Engivix::UI {

class IFontRenderer;

// Represents a single visual glyph (after shaping)
struct GlyphInfo {
    uint32_t codepoint;      // Index in the font atlas (not unicode char code!)
    uint32_t cluster;        // Original character index in source string
    glm::vec2 position;      // Render offset (x, y) relative to pen
    glm::vec2 advance;       // Advance to next glyph (x, y)
    bool isVisible = true;   // False for zero-width spaces etc.
};

enum class ETextDirection : uint8_t {
    LTR,
    RTL
};

// A contiguous run of text with same font/direction/script/bi-di level
struct TextRun {
    size_t startIndex;       // Start index in original string
    size_t length;           // Length in original string
    ETextDirection direction;
    std::shared_ptr<IFontRenderer> font;     // Font used for this run (resolved via fallback)
    std::vector<GlyphInfo> glyphs;
    float width = 0.0f;      // Total width of this run
};

// Final result of shaping separate text runs
struct FShapedText {
    std::vector<TextRun> runs;
    glm::vec2 totalBounds;
    std::string originalText;

    // Indices into the flattened glyph stream where line breaks (\n) occur.
    // Used by consumers to reset penX and advance penY during rendering.
    std::vector<uint32_t> lineBreakGlyphIndices;

    int lineCount() const { return (int)lineBreakGlyphIndices.size() + 1; }
};

}
