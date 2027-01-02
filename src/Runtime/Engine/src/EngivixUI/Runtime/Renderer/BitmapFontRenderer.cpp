#include "BitmapFontRenderer.h"
#include "Engivix/Core/Log.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIFileSystem.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <vector>
#include <iostream>
#include <filesystem>

// stb_truetype implementation
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace Engivix::UI {

    static std::string findFontFile(const std::string& filename) {
        ENG_CORE_INFO("[FontSearch] Searching for font file via VFS: '{}'", filename);

        std::vector<std::string> searchPaths = {
            "Fonts/" + filename,
            "EngineContent/Fonts/" + filename,
            "assets/Fonts/" + filename,
            filename
        };

        for (const auto& candidate : searchPaths) {
            auto buffer = GetUIFileSystem().ReadFile(candidate);
            if (!buffer.empty()) {
                ENG_CORE_INFO("[FontSearch] FOUND via VFS: '{}'", candidate);
                return candidate;
            }
            ENG_CORE_TRACE("[FontSearch] VFS Not found at: '{}'", candidate);
        }

        ENG_CORE_WARN("[FontSearch] FAILED: '{}' not found in any VFS search path!", filename);
        return "";
    }

    // Constants
    static constexpr int ATLAS_WIDTH = 1024;
    static constexpr int ATLAS_HEIGHT = 1024;
    static constexpr float DEFAULT_FONT_SIZE = 20.0f;  // Pixel height
    static constexpr int FIRST_CHAR = 32;   // Space
    static constexpr int NUM_CHARS = 224;    // ASCII 32-255 (covers Latin-1 Supplement like é, à, etc.)

    BitmapFontRenderer::BitmapFontRenderer() {
        // Try to load a real font via VFS
        std::string fontPath = findFontFile("Roboto-Medium.ttf");
        if (fontPath.empty()) {
            fontPath = findFontFile("DroidSans.ttf");
        }
        if (fontPath.empty()) {
            fontPath = findFontFile("Karla-Regular.ttf");
        }

        if (!fontPath.empty()) {
            auto fontData = GetUIFileSystem().ReadFile(fontPath);
            if (!fontData.empty()) {
                loadFromTTF(fontData.data(), (int)fontData.size(), DEFAULT_FONT_SIZE);
                return;
            }
        }

        // Fallback: create dummy data if no font file found
        ENG_CORE_WARN("[BitmapFontRenderer] WARNING: No .ttf font found! Text will not render.");
        createFallback();
    }

    void BitmapFontRenderer::loadFromTTF(const unsigned char* fontData, int dataSize, float fontSize) {
        // Bake bitmap using stb_truetype
        std::vector<unsigned char> atlasBitmap(ATLAS_WIDTH * ATLAS_HEIGHT, 0);
        stbtt_bakedchar bakedChars[NUM_CHARS];

        int result = stbtt_BakeFontBitmap(
            fontData, 0,        // font data, font index
            fontSize,           // pixel height
            atlasBitmap.data(), ATLAS_WIDTH, ATLAS_HEIGHT,
            FIRST_CHAR, NUM_CHARS,
            bakedChars
        );

        if (result <= 0) {
            ENG_CORE_ERROR("[BitmapFontRenderer] stbtt_BakeFontBitmap failed (result={})", result);
            createFallback();
            return;
        }

        // Get font metrics
        stbtt_fontinfo info;
        if (!stbtt_InitFont(&info, fontData, 0)) {
            ENG_CORE_ERROR("[BitmapFontRenderer] stbtt_InitFont failed");
            createFallback();
            return;
        }

        float scale = stbtt_ScaleForPixelHeight(&info, fontSize);
        int ascent_i, descent_i, lineGap_i;
        stbtt_GetFontVMetrics(&info, &ascent_i, &descent_i, &lineGap_i);

        m_ascent = ascent_i * scale;
        m_descent = descent_i * scale;
        m_lineHeight = (ascent_i - descent_i + lineGap_i) * scale;
        m_fontSize = fontSize;

        // Populate CharData map from baked chars
        m_charMap.clear();
        for (int i = 0; i < NUM_CHARS; ++i) {
            char c = (char)(FIRST_CHAR + i);
            const stbtt_bakedchar& bc = bakedChars[i];

            CharData cd;
            cd.x0 = (float)bc.xoff;
            cd.y0 = (float)bc.yoff;
            cd.x1 = cd.x0 + (float)(bc.x1 - bc.x0);
            cd.y1 = cd.y0 + (float)(bc.y1 - bc.y0);
            cd.u0 = (float)bc.x0 / (float)ATLAS_WIDTH;
            cd.v0 = (float)bc.y0 / (float)ATLAS_HEIGHT;
            cd.u1 = (float)bc.x1 / (float)ATLAS_WIDTH;
            cd.v1 = (float)bc.y1 / (float)ATLAS_HEIGHT;
            cd.xAdvance = bc.xadvance;

            m_charMap[c] = cd;
        }

        // Atlas texture identifier stub
        m_atlasTexture = 0x8000FE00;

        m_initialized = true;
        m_rawAtlasBitmap = atlasBitmap;
        ENG_CORE_INFO("[BitmapFontRenderer] Loaded font atlas {}x{} (fontSize={}, ascent={})", ATLAS_WIDTH, ATLAS_HEIGHT, fontSize, m_ascent);
    }

    void BitmapFontRenderer::createFallback() {
        m_atlasTexture = 0x8000FE00;
        
        m_initialized = true;

        for (int i = 0; i < 256; ++i) {
            CharData cd;
            cd.x0 = 0; cd.y0 = -12; cd.x1 = 8; cd.y1 = 0;
            cd.u0 = 0; cd.v0 = 0; cd.u1 = 1; cd.v1 = 1;
            cd.xAdvance = 8;
            m_charMap[(char)i] = cd;
        }
    }

    BitmapFontRenderer::~BitmapFontRenderer() {
        m_atlasTexture = 0;
        m_rawAtlasBitmap.clear();
    }

    const CharData* BitmapFontRenderer::getCharData(uint32_t codepoint) const {
        if (codepoint < 256) {
            auto it = m_charMap.find(static_cast<char>(codepoint));
            if (it != m_charMap.end()) {
                return &it->second;
            }
        }
        return nullptr;
    }

    const CharData* BitmapFontRenderer::getCharData(char c) const {
        return getCharData(static_cast<uint32_t>(static_cast<unsigned char>(c)));
    }

    FontTextureHandle BitmapFontRenderer::getAtlasTexture() const {
        return reinterpret_cast<FontTextureHandle>(static_cast<uintptr_t>(m_atlasTexture));
    }

    bool BitmapFontRenderer::load(const std::string& path, float fontSize) {
        auto fontData = GetUIFileSystem().ReadFile(path);
        if (fontData.empty()) return false;

        // Clean up old texture
        m_atlasTexture = 0;
        m_rawAtlasBitmap.clear();
        m_charMap.clear();

        loadFromTTF(fontData.data(), (int)fontData.size(), fontSize);
        return m_initialized;
    }

    void BitmapFontRenderer::updateAtlasTexture(unsigned int unifiedTexId, float scaleX, float scaleY) {
        m_atlasTexture = unifiedTexId;

        for (auto& [c, cd] : m_charMap) {
            cd.u0 *= scaleX;
            cd.v0 *= scaleY;
            cd.u1 *= scaleX;
            cd.v1 *= scaleY;
        }
        ENG_CORE_INFO("[BitmapFontRenderer] Re-mapped character UVs to unified atlas (scaleX={}, scaleY={})", scaleX, scaleY);
    }

}
