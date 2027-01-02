#include "MSDFFontRenderer.h"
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
#include <algorithm>

#include <msdf-atlas-gen/msdf-atlas-gen.h>

namespace Engivix::UI {

    using namespace msdf_atlas;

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

    MSDFFontRenderer::MSDFFontRenderer() {
        std::string fontPath = findFontFile("Roboto-Medium.ttf");
        if (fontPath.empty()) fontPath = findFontFile("DroidSans.ttf");
        if (fontPath.empty()) fontPath = findFontFile("Karla-Regular.ttf");

        if (!fontPath.empty()) {
            auto fontData = GetUIFileSystem().ReadFile(fontPath);
            if (!fontData.empty()) {
                loadFromTTF(fontData.data(), (int)fontData.size(), 20.0f);
                return;
            }
        }

        ENG_CORE_WARN("[MSDFFontRenderer] WARNING: No .ttf font found! Falling back.");
        createFallback();
    }

    MSDFFontRenderer::~MSDFFontRenderer() {
        m_atlasTexture = 0;
        m_atlasPixels.clear();
    }

    void MSDFFontRenderer::loadFromTTF(const unsigned char* fontData, int dataSize, float fontSize) {
        msdfgen::FreetypeHandle* ft = msdfgen::initializeFreetype();
        if (!ft) {
            ENG_CORE_ERROR("[MSDFFontRenderer] Failed to initialize FreeType");
            createFallback();
            return;
        }

        msdfgen::FontHandle* font = msdfgen::loadFontData(ft, fontData, dataSize);
        if (!font) {
            ENG_CORE_ERROR("[MSDFFontRenderer] Failed to load font data with FreeType");
            msdfgen::deinitializeFreetype(ft);
            createFallback();
            return;
        }

        std::vector<GlyphGeometry> glyphs;
        FontGeometry fontGeometry(&glyphs);

        // Load comprehensive UTF-8 charset (Basic Latin, Latin-1, Extended-A/B, Punctuation, Symbols, Arrows, Math, Shapes)
        Charset charset;
        for (uint32_t cp = 32; cp <= 126; ++cp) charset.add(cp);
        for (uint32_t cp = 160; cp <= 255; ++cp) charset.add(cp);
        for (uint32_t cp = 0x0100; cp <= 0x024F; ++cp) charset.add(cp);
        for (uint32_t cp = 0x2000; cp <= 0x206F; ++cp) charset.add(cp);
        for (uint32_t cp = 0x20A0; cp <= 0x20CF; ++cp) charset.add(cp);
        for (uint32_t cp = 0x2100; cp <= 0x218F; ++cp) charset.add(cp);
        for (uint32_t cp = 0x2190; cp <= 0x22FF; ++cp) charset.add(cp);
        for (uint32_t cp = 0x2300; cp <= 0x23FF; ++cp) charset.add(cp);
        for (uint32_t cp = 0x25A0; cp <= 0x25FF; ++cp) charset.add(cp);
        for (uint32_t cp = 0x2700; cp <= 0x27BF; ++cp) charset.add(cp);

        fontGeometry.loadCharset(font, 1.0, charset, true, true);

        // Apply edge coloring for MSDF
        double maxCornerAngle = 3.0;
        for (GlyphGeometry& glyph : glyphs) {
            glyph.edgeColoring(msdfgen::edgeColoringInkTrap, maxCornerAngle, 0);
        }

        // Pack atlas
        TightAtlasPacker packer;
        packer.setDimensionsConstraint(DimensionsConstraint::POWER_OF_TWO_SQUARE);
        packer.setPixelRange(4.0);
        packer.setMiterLimit(1.0);
        packer.setSpacing(2);
        packer.setScale(fontSize * 2.0); // 2x scale for crisp distance field
        packer.pack(glyphs.data(), (int)glyphs.size());

        int atlasWidth = 0, atlasHeight = 0;
        packer.getDimensions(atlasWidth, atlasHeight);

        if (atlasWidth <= 0 || atlasHeight <= 0) {
            ENG_CORE_ERROR("[MSDFFontRenderer] Failed to calculate atlas dimensions");
            msdfgen::destroyFont(font);
            msdfgen::deinitializeFreetype(ft);
            createFallback();
            return;
        }

        // Generate MTSDF Atlas (4 channels: RGB = MSDF, A = SDF alpha)
        ImmediateAtlasGenerator<
            float, 4,
            mtsdfGenerator,
            BitmapAtlasStorage<msdf_atlas::byte, 4>
        > generator(atlasWidth, atlasHeight);

        GeneratorAttributes config;
        generator.setAttributes(config);
        generator.setThreadCount(4);
        generator.generate(glyphs.data(), (int)glyphs.size());

        msdfgen::BitmapConstRef<msdf_atlas::byte, 4> bitmap = (msdfgen::BitmapConstRef<msdf_atlas::byte, 4>)generator.atlasStorage();

        // Get font metrics from FreeType/FontGeometry
        const auto& metrics = fontGeometry.getMetrics();
        m_ascent = (float)(metrics.ascenderY * fontSize);
        m_descent = (float)(metrics.descenderY * fontSize);
        m_lineHeight = (float)(metrics.lineHeight * fontSize);
        m_fontSize = fontSize;

        m_charMap.clear();
        m_kerningMap.clear();
        for (const GlyphGeometry& glyph : glyphs) {
            uint32_t codepoint = glyph.getCodepoint();
            if (codepoint == 0) continue;
            
            double pl, pb, pr, pt;
            glyph.getQuadPlaneBounds(pl, pb, pr, pt);
            
            double al, ab, ar, at;
            glyph.getQuadAtlasBounds(al, ab, ar, at);

            CharData cd;
            cd.x0 = (float)(pl * fontSize);
            cd.y0 = -(float)(pt * fontSize);
            cd.x1 = (float)(pr * fontSize);
            cd.y1 = -(float)(pb * fontSize);
            
            cd.u0 = (float)al / (float)atlasWidth;
            cd.v0 = (float)at / (float)atlasHeight;
            cd.u1 = (float)ar / (float)atlasWidth;
            cd.v1 = (float)ab / (float)atlasHeight;
            
            cd.xAdvance = (float)(glyph.getAdvance() * fontSize);

            m_charMap[codepoint] = cd;
        }

        // Extract Kerning table from FreeType FontGeometry
        for (const auto& [pair, kernAdvance] : fontGeometry.getKerning()) {
            const GlyphGeometry* g1 = fontGeometry.getGlyph(msdfgen::GlyphIndex(pair.first));
            const GlyphGeometry* g2 = fontGeometry.getGlyph(msdfgen::GlyphIndex(pair.second));
            if (g1 && g2 && g1->getCodepoint() && g2->getCodepoint()) {
                uint64_t key = (static_cast<uint64_t>(g1->getCodepoint()) << 32) | static_cast<uint64_t>(g2->getCodepoint());
                m_kerningMap[key] = static_cast<float>(kernAdvance * fontSize);
            }
        }

        m_atlasWidth = atlasWidth;
        m_atlasHeight = atlasHeight;
        if (bitmap.pixels && atlasWidth > 0 && atlasHeight > 0) {
            size_t totalBytes = static_cast<size_t>(atlasWidth * atlasHeight * 4);
            m_atlasPixels.assign(reinterpret_cast<const uint8_t*>(bitmap.pixels), reinterpret_cast<const uint8_t*>(bitmap.pixels) + totalBytes);
        }

        // Atlas identifier (DynamicUIAtlas / NVRHI uploads m_atlasPixels to native NVRHI texture)
        m_atlasTexture = 0x8000FF00;

        m_initialized = true;

        msdfgen::destroyFont(font);
        msdfgen::deinitializeFreetype(ft);

        ENG_CORE_INFO("[MSDFFontRenderer] Loaded MSDF font atlas {}x{} for {} glyphs", atlasWidth, atlasHeight, glyphs.size());
    }

    void MSDFFontRenderer::createFallback() {
        m_atlasTexture = 0x8000FF00;
        
        m_initialized = true;

        m_charMap.clear();
        m_kerningMap.clear();
        for (uint32_t i = 0; i < 256; ++i) {
            CharData cd;
            cd.x0 = 0; cd.y0 = -12; cd.x1 = 8; cd.y1 = 0;
            cd.u0 = 0; cd.v0 = 0; cd.u1 = 1; cd.v1 = 1;
            cd.xAdvance = 8;
            m_charMap[i] = cd;
        }
    }

    const CharData* MSDFFontRenderer::getCharData(uint32_t codepoint) const {
        auto it = m_charMap.find(codepoint);
        if (it != m_charMap.end()) {
            return &it->second;
        }
        if (codepoint != '?') {
            auto itQ = m_charMap.find('?');
            if (itQ != m_charMap.end()) {
                return &itQ->second;
            }
        }
        return nullptr;
    }

    const CharData* MSDFFontRenderer::getCharData(char c) const {
        return getCharData(static_cast<uint32_t>(static_cast<unsigned char>(c)));
    }

    float MSDFFontRenderer::getKerning(uint32_t codepoint1, uint32_t codepoint2) const {
        if (codepoint1 == 0 || codepoint2 == 0) return 0.0f;
        uint64_t key = (static_cast<uint64_t>(codepoint1) << 32) | static_cast<uint64_t>(codepoint2);
        auto it = m_kerningMap.find(key);
        if (it != m_kerningMap.end()) {
            return it->second;
        }
        return 0.0f;
    }

    FontTextureHandle MSDFFontRenderer::getAtlasTexture() const {
        return reinterpret_cast<FontTextureHandle>(static_cast<uintptr_t>(m_atlasTexture));
    }

    bool MSDFFontRenderer::load(const std::string& path, float fontSize) {
        auto fontData = GetUIFileSystem().ReadFile(path);
        if (fontData.empty()) return false;

        if (m_atlasTexture) {
            m_atlasTexture = 0;
            m_atlasPixels.clear();
        }
        m_charMap.clear();

        loadFromTTF(fontData.data(), (int)fontData.size(), fontSize);
        return m_initialized;
    }

}
