#pragma once

#include "Engivix/Core.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <unordered_map>
#include <vector>
#include <string>
#include <cstdint>

namespace Engivix::UI {

    class ENG_UI_CORE_API MSDFFontRenderer : public IFontRenderer {
    public:
        MSDFFontRenderer();
        virtual ~MSDFFontRenderer();

        virtual const CharData* getCharData(uint32_t codepoint) const override;
        virtual const CharData* getCharData(char c) const override;
        virtual float getKerning(uint32_t codepoint1, uint32_t codepoint2) const override;
        virtual FontTextureHandle getAtlasTexture() const override;
        virtual float getAscent() const override { return m_ascent; }
        virtual float getDescent() const override { return m_descent; }
        virtual float getLineHeight() const override { return m_lineHeight; }
        virtual bool isInitialized() const override { return m_initialized; }
        virtual bool isSDF() const override { return true; }  // MTSDF vector font
        virtual float getFontSize() const override { return m_fontSize; }

        const uint8_t* getRawAtlasPixels(int& outWidth, int& outHeight) const {
            outWidth = m_atlasWidth;
            outHeight = m_atlasHeight;
            return m_atlasPixels.empty() ? nullptr : m_atlasPixels.data();
        }

        bool load(const std::string& path, float fontSize);

    private:
        void loadFromTTF(const unsigned char* fontData, int dataSize, float fontSize);
        void createFallback();

        bool m_initialized = false;
        unsigned int m_atlasTexture = 0;
        void* m_nvrhiAtlasTexture = nullptr;
        std::vector<uint8_t> m_atlasPixels;
        int m_atlasWidth = 0;
        int m_atlasHeight = 0;
        std::unordered_map<uint32_t, CharData> m_charMap;
        std::unordered_map<uint64_t, float> m_kerningMap;

        float m_ascent = 14.0f;
        float m_descent = -4.0f;
        float m_lineHeight = 18.0f;
        float m_fontSize = 20.0f;
    };

}
