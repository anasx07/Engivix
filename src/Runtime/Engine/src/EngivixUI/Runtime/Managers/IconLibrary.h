#pragma once

#include "Engivix/Core.h"

#include <string>
#include <unordered_map>
#include <glm/glm.hpp>
#include <vector>
#include <functional>

namespace Engivix::UI {

struct IconData {
    glm::vec2 uvMin = {0, 0};
    glm::vec2 uvMax = {1, 1};
    int width = 0;
    int height = 0;
    bool isValid = false;
};

class ENG_UI_CORE_API IconLibrary {
public:
    using IconProgressCallback = std::function<void(float progress, const std::string& status)>;
    static void setProgressCallback(IconProgressCallback cb);
    static void reportProgress(float progress, const std::string& status);

    static IconLibrary& get();

    IconLibrary();
    ~IconLibrary();

    // Delete copy
    IconLibrary(const IconLibrary&) = delete;
    IconLibrary& operator=(const IconLibrary&) = delete;

    // Initialize the icon library with multiple target sizes
    bool init(const std::vector<int>& sizes = {32, 128});
    
    // Shutdown
    void shutdown();

    // Get icon data by name for a specific resolution
    const IconData& getIcon(const std::string& name, int size = 32) const;

    // Available initialized atlas resolutions
    const std::vector<int>& getAvailableSizes() const { return m_availableSizes; }
    bool hasAtlas(int size) const { return m_atlases.find(size) != m_atlases.end(); }

    // Ensure an individual icon cached PNG exists on disk, extracting from atlas if needed
    std::string ensureCachedPNG(const std::string& name, int size = 128);

    // Theme switching
    void setDarkTheme(bool dark);
    bool isDarkTheme() const { return m_darkTheme; }

    // GL Texture Access for a specific size
    unsigned int getAtlasTexture(int size = 32) const;
    const uint8_t* getRawAtlasPixels(int size, int& outWidth, int& outHeight) const;

private:
    struct AtlasInfo {
        unsigned int texture = 0;
        std::unordered_map<std::string, IconData> icons;
        int iconSize = 0;
        std::vector<uint8_t> rawPixels;
        int width = 0;
        int height = 0;
    };

    bool loadAndRasterize(const std::string& path, int size, std::vector<unsigned char>& outData);
    std::string getCachePath(const std::string& name, int size) const;
    void saveCachedPNG(const std::string& pngPath, unsigned char* data, int width, int height);

    bool m_darkTheme = true;

    std::unordered_map<int, AtlasInfo> m_atlases;
    std::vector<int> m_availableSizes;
};

} // namespace Engivix::UI
