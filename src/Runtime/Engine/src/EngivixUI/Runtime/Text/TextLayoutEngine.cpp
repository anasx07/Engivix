#include "TextLayoutEngine.h"
#include "FontCascade.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Text/TextUtils.h" 
#include <algorithm>

namespace Engivix::UI {

// ============================================================================
// Internal Backends (Stubs for now)
// ============================================================================
class BiDiBackend {
public:
    void Segment(const std::string& text, std::vector<TextRun>& outRuns) {
        // STUB: Assume everything is LTR and single run for now
        // Real implementation would use FriBidi or ICU
        if (text.empty()) return;
        
        TextRun run;
        run.startIndex = 0;
        run.length = text.length();
        run.direction = ETextDirection::LTR;
        run.font = nullptr; // Assigned later
        outRuns.push_back(run);
    }
};

class ShaperBackend {
public:
    void Shape(const std::string& text, TextRun& run, FontCascade* cascade) {
        std::shared_ptr<IFontRenderer> font = run.font;
        if (!font && cascade) font = cascade->getPrimary();
        if (!font) return; 

        float cursorX = 0;
        size_t i = 0;
        uint32_t prevCodepoint = 0;
        while (i < run.length) {
            uint32_t codepoint = 0;
            size_t bytesConsumed = 0;
            
            unsigned char c1 = (unsigned char)text[run.startIndex + i];
            if (c1 < 0x80) {
                codepoint = c1;
                bytesConsumed = 1;
            } else if ((c1 & 0xE0) == 0xC0 && (i + 1 < run.length)) {
                codepoint = (c1 & 0x1F) << 6;
                codepoint |= (text[run.startIndex + i + 1] & 0x3F);
                bytesConsumed = 2;
            } else if ((c1 & 0xF0) == 0xE0 && (i + 2 < run.length)) {
                codepoint = (c1 & 0x0F) << 12;
                codepoint |= (text[run.startIndex + i + 1] & 0x3F) << 6;
                codepoint |= (text[run.startIndex + i + 2] & 0x3F);
                bytesConsumed = 3;
            } else if ((c1 & 0xF8) == 0xF0 && (i + 3 < run.length)) {
                codepoint = (c1 & 0x07) << 18;
                codepoint |= (text[run.startIndex + i + 1] & 0x3F) << 12;
                codepoint |= (text[run.startIndex + i + 2] & 0x3F) << 6;
                codepoint |= (text[run.startIndex + i + 3] & 0x3F);
                bytesConsumed = 4;
            } else {
                codepoint = c1; // Invalid or too short
                bytesConsumed = 1;
            }

            std::shared_ptr<IFontRenderer> glyphFont = font;
            if (cascade) {
                glyphFont = cascade->findFontForChar(codepoint);
            }
            
            if (prevCodepoint != 0 && glyphFont) {
                float kern = glyphFont->getKerning(prevCodepoint, codepoint);
                if (kern != 0.0f) {
                    if (!run.glyphs.empty()) {
                        run.glyphs.back().advance.x += kern;
                    }
                    cursorX += kern;
                }
            }
            prevCodepoint = codepoint;

            const CharData* cd = glyphFont ? glyphFont->getCharData(codepoint) : nullptr;
            
            GlyphInfo g;
            g.codepoint = codepoint;
            g.cluster = (uint32_t)(run.startIndex + i);
            g.isVisible = (codepoint != ' ' && codepoint != '\n' && codepoint != '\t');
            
            if (cd) {
                g.advance = { cd->xAdvance, 0.0f };
                g.position = { 0.0f, 0.0f }; 
            } else {
                g.advance = { 8.0f, 0.0f };
                g.position = { 0.0f, 0.0f };
            }
            
            run.glyphs.push_back(g);
            cursorX += g.advance.x;
            i += bytesConsumed;
        }
        run.width = cursorX;
        run.font = font; 
    }
};

// ============================================================================
// Engine Implementation
// ============================================================================

TextLayoutEngine::TextLayoutEngine() {
    m_bidiBackend = new BiDiBackend();
    m_shaperBackend = new ShaperBackend();
}

TextLayoutEngine::~TextLayoutEngine() {
    delete m_bidiBackend;
    delete m_shaperBackend;
}

TextLayoutEngine& TextLayoutEngine::get() {
    static TextLayoutEngine instance;
    return instance;
}

FShapedText TextLayoutEngine::ShapeText(const std::string& text, FontCascade* fontCascade) {
    FShapedText result;
    result.originalText = text;
    
    // 1. Segment into Runs (BiDi)
    SegmentBiDi(text, result.runs);
    
    // 2. Shape each run
    ShapeRuns(text, result.runs, fontCascade);
    
    // 3. Scan for newlines: record line breaks, zero their advances
    float lineHeight = 20.0f;
    if (fontCascade && fontCascade->getPrimary()) {
        lineHeight = fontCascade->getPrimary()->getLineHeight();
    }

    uint32_t globalGlyphIndex = 0;
    for (auto& run : result.runs) {
        for (auto& glyph : run.glyphs) {
            if (glyph.cluster < text.size() && text[glyph.cluster] == '\n') {
                glyph.isVisible = false;
                glyph.advance = {0.0f, 0.0f};
                result.lineBreakGlyphIndices.push_back(globalGlyphIndex);
            }
            ++globalGlyphIndex;
        }
    }

    // 4. Compute multiline bounds
    {
        float maxLineWidth = 0;
        float currentLineWidth = 0;
        uint32_t glyphIdx = 0;
        size_t breakIdx = 0;

        for (auto& run : result.runs) {
            for (auto& glyph : run.glyphs) {
                currentLineWidth += glyph.advance.x;
                if (breakIdx < result.lineBreakGlyphIndices.size() &&
                    glyphIdx == result.lineBreakGlyphIndices[breakIdx]) {
                    maxLineWidth = std::max(maxLineWidth, currentLineWidth);
                    currentLineWidth = 0;
                    ++breakIdx;
                }
                ++glyphIdx;
            }
        }
        maxLineWidth = std::max(maxLineWidth, currentLineWidth);

        result.totalBounds = {
            maxLineWidth,
            lineHeight * (float)result.lineCount()
        };
    }

    return result;
}

void TextLayoutEngine::SegmentBiDi(const std::string& text, std::vector<TextRun>& outRuns) {
    m_bidiBackend->Segment(text, outRuns);
}

void TextLayoutEngine::ShapeRuns(const std::string& fullText, std::vector<TextRun>& runs, FontCascade* fontCascade) {
    for (auto& run : runs) {
        // Assign font if not set
        if (!run.font && fontCascade) {
            run.font = fontCascade->getPrimary();
        }
        
        m_shaperBackend->Shape(fullText, run, fontCascade);
    }
}

} // namespace Engivix::UI



