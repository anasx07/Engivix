#pragma once

#include "Engivix/Core.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <map>
#include <vector>

namespace Engivix::UI {

    class ENG_UI_CORE_API BitmapFontRenderer : public IFontRenderer {
    public:
        BitmapFontRenderer();
        virtual ~BitmapFontRenderer();

        virtual const CharData* getCharData(uint32_t codepoint) const override;
        virtual const CharData* getCharData(char c) const override;
        virtual FontTextureHandle getAtlasTexture() const override;
        virtual float getAscent() const override { return m_ascent; }
        virtual float getDescent() const override { return m_descent; }
        virtual float getLineHeight() const override { return m_lineHeight; }
        virtual bool isInitialized() const override { return m_initialized; }
        virtual bool isSDF() const override { return false; }  // bitmap, not SDF
        virtual float getFontSize() const override { return m_fontSize; }

        bool load(const std::string& path, float fontSize);
        const std::vector<unsigned char>& getRawAtlasBitmap() const { return m_rawAtlasBitmap; }
        void updateAtlasTexture(unsigned int unifiedTexId, float scaleX, float scaleY);

    private:
        void loadFromTTF(const unsigned char* fontData, int dataSize, float fontSize);
        void createFallback();

        bool m_initialized = false;
        unsigned int m_atlasTexture = 0;
        std::map<char, CharData> m_charMap;
        std::vector<unsigned char> m_rawAtlasBitmap;

        float m_ascent = 14.0f;
        float m_descent = -4.0f;
        float m_lineHeight = 18.0f;
        float m_fontSize = 20.0f;
    };

}
