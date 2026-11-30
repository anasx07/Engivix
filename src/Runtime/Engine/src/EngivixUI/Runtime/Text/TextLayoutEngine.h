#pragma once

#include "Engivix/Core.h"
#include "TextLayoutTypes.h"
#include <memory>
#include <string>

namespace Engivix::UI {

class IFontRenderer;
class FontCascade;

// Abstract interface for platform-specific Backend logic
class ShaperBackend;
class BiDiBackend;

class ENG_UI_CORE_API TextLayoutEngine {
public:
    static TextLayoutEngine& get();

    // Main API: Shape a string into visual glyphs
    // If fontCascade is null, uses a default fallback chain
    FShapedText ShapeText(const std::string& text, FontCascade* fontCascade);

private:
     TextLayoutEngine();
    ~TextLayoutEngine();

    // Internal phases
    void SegmentBiDi(const std::string& text, std::vector<TextRun>& outRuns);
    void ShapeRuns(const std::string& fullText, std::vector<TextRun>& runs, FontCascade* fontCascade);
    
    // Abstracted backends
    class BiDiBackend* m_bidiBackend = nullptr;
    class ShaperBackend* m_shaperBackend = nullptr;
};

}
