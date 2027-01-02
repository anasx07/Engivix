#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIFileSystem.h"
#include <nlohmann/json.hpp>
#include <fstream>

#include <lunasvg.h>
#include <iostream>
#include <filesystem>
#include <cmath>
#include <algorithm>
#include <vector>
#include <map>

#ifdef _WIN32
#define STBIWDEF extern "C" __declspec(dllexport)
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#include <stb_image.h>
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <stb_image_resize2.h>

namespace Engivix::UI {

namespace fs = std::filesystem;

static IconLibrary::IconProgressCallback s_IconProgressCallback = nullptr;

void IconLibrary::setProgressCallback(IconProgressCallback cb) {
    s_IconProgressCallback = std::move(cb);
}

void IconLibrary::reportProgress(float progress, const std::string& status) {
    if (s_IconProgressCallback) {
        s_IconProgressCallback(progress, status);
    }
}

IconLibrary& IconLibrary::get() {
    static IconLibrary instance;
    return instance;
}

IconLibrary::IconLibrary() {}

IconLibrary::~IconLibrary() {
    shutdown();
}

void IconLibrary::shutdown() {
    for (auto& [size, atlas] : m_atlases) {
        atlas.texture = 0;
        atlas.rawPixels.clear();
    }
    m_atlases.clear(); 
}

std::string IconLibrary::getCachePath(const std::string& name, int size) const {
    std::string theme = m_darkTheme ? "dark" : "light";
    return "cache/icons/" + name + "_" + std::to_string(size) + "_" + theme + ".png";
}

bool IconLibrary::init(const std::vector<int>& sizes) {
    m_availableSizes = sizes;
    std::sort(m_availableSizes.begin(), m_availableSizes.end());

    // Create cache directory
    fs::create_directories("cache/icons");

    // 1. Scan for Icons - probe multiple candidate directories via VFS
    std::vector<std::string> searchDirs = {
        "UIIcons",
        "Resources/Icons",
        "EngineContent/UIIcons",
        "EngineContent/icons",
        "assets/icons",
        "build/bin/Debug/UIIcons",
        "build/bin/Release/UIIcons"
    };

    std::string rootDir;
    for (const auto& dir : searchDirs) {
        std::string resolved = GetUIFileSystem().Resolve(dir);
        if (!resolved.empty() && fs::exists(resolved)) {
            rootDir = fs::absolute(resolved).lexically_normal().string();
            UILogger::info("IconLibrary: Found icons at: " + rootDir);
            break;
        } else if (fs::exists(dir)) {
            rootDir = fs::absolute(dir).lexically_normal().string();
            UILogger::info("IconLibrary: Found icons at (direct): " + rootDir);
            break;
        }
    }

    std::map<std::string, std::string> iconSourceMap;

    if (!rootDir.empty()) {
        for (const auto& entry : fs::recursive_directory_iterator(rootDir)) {
            if (entry.is_regular_file()) {
                auto ext = entry.path().extension().string();
                std::string name = entry.path().stem().string();
                std::string path = entry.path().string();

                if (ext == ".png") {
                    iconSourceMap[name] = path; // PNGs ALWAYS win
                } else if (ext == ".svg") {
                    if (iconSourceMap.find(name) == iconSourceMap.end() || path.find("lucid_icons") != std::string::npos) {
                        iconSourceMap[name] = path; // Lucid icons win
                    }
                }
            }
        }
    } else {
        UILogger::warn("IconLibrary: No icon directory found in any search path");
    }

    if (iconSourceMap.empty()) {
        UILogger::warn("No icons found in search paths");
        return true; 
    }

    {
        char scanBuf[128];
        snprintf(scanBuf, sizeof(scanBuf), "Discovered %zu UI Icons. Building Atlases...", iconSourceMap.size());
        reportProgress(0.25f, scanBuf);
    }

    // 2. Build or load a dedicated icon atlas for each size
    for (int size : m_availableSizes) {
        AtlasInfo atlas;
        atlas.iconSize = size;

        std::string theme = m_darkTheme ? "dark" : "light";
        std::string pngFileName = "atlas_" + std::to_string(size) + "_" + theme + ".png";
        std::string metaFileName = "atlas_" + std::to_string(size) + "_" + theme + ".meta";

        std::vector<fs::path> candidateCacheDirs = {
            "cache/icons",
            "build/bin/Debug/cache/icons",
            "build/bin/Release/cache/icons"
        };
        if (!rootDir.empty()) {
            candidateCacheDirs.push_back(fs::path(rootDir).parent_path() / "cache" / "icons");
        }
        std::string resolvedCache = GetUIFileSystem().Resolve("cache/icons");
        if (!resolvedCache.empty()) {
            candidateCacheDirs.push_back(resolvedCache);
        }

        std::string atlasPngPath;
        std::string atlasMetaPath;
        for (const auto& cdir : candidateCacheDirs) {
            fs::path pPng = cdir / pngFileName;
            fs::path pMeta = cdir / metaFileName;
            if (fs::exists(pPng) && fs::exists(pMeta)) {
                atlasPngPath = pPng.string();
                atlasMetaPath = pMeta.string();
                break;
            }
        }
        if (atlasPngPath.empty()) {
            atlasPngPath = "cache/icons/" + pngFileName;
            atlasMetaPath = "cache/icons/" + metaFileName;
        }

        // Fast path: load pre-baked full atlas image and metadata if available
        bool loadedFromCache = false;
        if (fs::exists(atlasPngPath) && fs::exists(atlasMetaPath)) {
            int w = 0, h = 0, ch = 0;
            unsigned char* pixels = stbi_load(atlasPngPath.c_str(), &w, &h, &ch, 4);
            if (pixels) {
                std::ifstream metaFile(atlasMetaPath);
                if (metaFile.is_open()) {
                    try {
                        nlohmann::json metaJson;
                        metaFile >> metaJson;
                        for (auto& [name, iconJ] : metaJson.items()) {
                            IconData data;
                            data.width = iconJ.value("w", size);
                            data.height = iconJ.value("h", size);
                            data.uvMin = glm::vec2(iconJ["uMin"][0], iconJ["uMin"][1]);
                            data.uvMax = glm::vec2(iconJ["uMax"][0], iconJ["uMax"][1]);
                            data.isValid = true;
                            atlas.icons[name] = data;
                        }

                        atlas.texture = 0x80000000 | static_cast<uint32_t>(size);
                        atlas.width = w;
                        atlas.height = h;
                        if (pixels && w > 0 && h > 0) {
                            atlas.rawPixels.assign(pixels, pixels + (w * h * 4));
                        }

                        m_atlases[size] = std::move(atlas);
                        stbi_image_free(pixels);
                        loadedFromCache = true;
                        UILogger::info("IconLibrary: Fast-loaded " + std::to_string(size) + "px atlas from cache (" + std::to_string(w) + "x" + std::to_string(h) + ")");
                    } catch (...) {
                        stbi_image_free(pixels);
                    }
                } else {
                    stbi_image_free(pixels);
                }
            }
        }

        if (loadedFromCache) {
            float cachedP = (size == 20 ? 0.32f : (size == 32 ? 0.42f : 0.52f));
            char cacheBuf[128];
            snprintf(cacheBuf, sizeof(cacheBuf), "Fast-loaded %dpx UI Icon Atlas from cache...", size);
            reportProgress(cachedP, cacheBuf);
            continue;
        }

        // Slow path (first run / cache miss): build atlas and save full atlas cache
        int count = static_cast<int>(iconSourceMap.size());
        int atlasCols = static_cast<int>(std::ceil(std::sqrt(count)));
        int atlasRows = static_cast<int>(std::ceil(static_cast<float>(count) / atlasCols));
        int atlasWidth = std::max(64, atlasCols * size);
        int atlasHeight = std::max(64, atlasRows * size);
        std::vector<unsigned char> atlasData(atlasWidth * atlasHeight * 4, 0);

        nlohmann::json metaJson;

        int i = 0;
        for (auto const& [name, srcPath] : iconSourceMap) {
            if (i % 120 == 0 || i == count - 1) {
                float baseP = (size == 20 ? 0.26f : (size == 32 ? 0.38f : 0.48f));
                float rangeP = (size == 20 ? 0.11f : (size == 32 ? 0.09f : 0.06f));
                float currentP = baseP + rangeP * ((float)(i + 1) / (float)count);
                char msgBuf[128];
                snprintf(msgBuf, sizeof(msgBuf), "Rasterizing %dpx Icons (%d/%d)...", size, i + 1, count);
                reportProgress(currentP, msgBuf);
            }

            std::vector<unsigned char> iconData;
            if (loadAndRasterize(srcPath, size, iconData)) {
                int col = i % atlasCols;
                int row = i / atlasCols;
                int offX = col * size;
                int offY = row * size;

                for (int y = 0; y < size; ++y) {
                    for (int x = 0; x < size; ++x) {
                        int srcIdx = (y * size + x) * 4;
                        int dstIdx = ((offY + y) * atlasWidth + (offX + x)) * 4;
                        if (srcIdx + 3 < iconData.size() && dstIdx + 3 < atlasData.size()) {
                            atlasData[dstIdx + 0] = iconData[srcIdx + 0];
                            atlasData[dstIdx + 1] = iconData[srcIdx + 1];
                            atlasData[dstIdx + 2] = iconData[srcIdx + 2];
                            atlasData[dstIdx + 3] = iconData[srcIdx + 3];
                        }
                    }
                }

                // Register IconData
                IconData data;
                data.width = size;
                data.height = size;
                data.uvMin = glm::vec2((float)offX / atlasWidth, (float)offY / atlasHeight);
                data.uvMax = glm::vec2((float)(offX + size) / atlasWidth, (float)(offY + size) / atlasHeight);
                data.isValid = true;
                atlas.icons[name] = data;

                metaJson[name] = {
                    { "w", size },
                    { "h", size },
                    { "uMin", { data.uvMin.x, data.uvMin.y } },
                    { "uMax", { data.uvMax.x, data.uvMax.y } }
                };
            }
            i++;
        }

        // Upload Atlas ID (DynamicUIAtlas / NVRHI will pack and upload rawPixels)
        atlas.texture = 0x80000000 | static_cast<uint32_t>(size);
        atlas.width = atlasWidth;
        atlas.height = atlasHeight;
        if (!atlasData.empty()) {
            atlas.rawPixels = atlasData;
        }

        // Save full atlas image and metadata cache
        stbi_write_png(atlasPngPath.c_str(), atlasWidth, atlasHeight, 4, atlasData.data(), atlasWidth * 4);
        std::ofstream metaOut(atlasMetaPath);
        if (metaOut.is_open()) {
            metaOut << metaJson.dump();
        }

        m_atlases[size] = std::move(atlas);
        UILogger::info("IconLibrary: Built " + std::to_string(size) + "px atlas (" + std::to_string(atlasWidth) + "x" + std::to_string(atlasHeight) + ")");

        {
            float finishP = (size == 20 ? 0.37f : (size == 32 ? 0.47f : 0.55f));
            char finishBuf[128];
            snprintf(finishBuf, sizeof(finishBuf), "Generated %dpx Icon Atlas (%dx%d)", size, atlasWidth, atlasHeight);
            reportProgress(finishP, finishBuf);
        }
    }

    return true;
}

bool IconLibrary::loadAndRasterize(const std::string& path, int size, std::vector<unsigned char>& outData) {
    std::string name = fs::path(path).stem().string();
    std::string cachePath = getCachePath(name, size);
    
    // Try load from cache
    if (fs::exists(cachePath) && fs::exists(path)) {
        if (fs::last_write_time(cachePath) >= fs::last_write_time(path)) {
            int w, h, ch;
            unsigned char* pixels = stbi_load(cachePath.c_str(), &w, &h, &ch, 4);
            if (pixels) {
                if (w == size && h == size) {
                    outData.resize(size * size * 4);
                    memcpy(outData.data(), pixels, outData.size());
                    stbi_image_free(pixels);
                    return true;
                }
                stbi_image_free(pixels);
            }
        }
    }

    // Read asset via IUIFileSystem (Engivix::VFS in Engine, StdUIFileSystem standalone)
    auto buffer = GetUIFileSystem().ReadFile(path);
    if (buffer.empty()) {
        std::string resolved = GetUIFileSystem().Resolve(path);
        if (resolved != path) {
            buffer = GetUIFileSystem().ReadFile(resolved);
        }
    }

    auto ext = fs::path(path).extension().string();
    if (ext == ".svg" && !buffer.empty()) {
        auto document = lunasvg::Document::loadFromData(reinterpret_cast<const char*>(buffer.data()), buffer.size());
        if (document) {
            auto bitmap = document->renderToBitmap(size, size);
            if (bitmap.valid()) {
                bitmap.convertToRGBA();
                outData.resize(size * size * 4);
                memcpy(outData.data(), bitmap.data(), outData.size());
                
                // Force white RGB so the shader can tint it correctly
                for (size_t i = 0; i < outData.size(); i += 4) {
                    if (outData[i + 3] > 0) { // If there is any alpha
                        outData[i] = 255;     // R
                        outData[i + 1] = 255; // G
                        outData[i + 2] = 255; // B
                    }
                }

                return true;
            }
        }
    } else if (ext == ".png" && !buffer.empty()) {
        int w, h, ch;
        unsigned char* pixels = stbi_load_from_memory(buffer.data(), static_cast<int>(buffer.size()), &w, &h, &ch, 4);
        if (pixels) {
            outData.resize(size * size * 4);
            if (w == size && h == size) {
                memcpy(outData.data(), pixels, outData.size());
            } else {
                stbir_resize_uint8_srgb(pixels, w, h, 0, outData.data(), size, size, 0, STBIR_RGBA);
            }
            stbi_image_free(pixels);
            return true;
        }
    }

    // Fallback: Magenta Checkerboard
    outData.resize(size * size * 4);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            int idx = (y * size + x) * 4;
            bool check = ((x / (size / 4)) + (y / (size / 4))) % 2 == 0;
            if (check) {
                outData[idx + 0] = 255; outData[idx + 1] = 0; outData[idx + 2] = 255; outData[idx + 3] = 255;
            } else {
                outData[idx + 0] = 0; outData[idx + 1] = 0; outData[idx + 2] = 0; outData[idx + 3] = 255;
            }
        }
    }
    return true;
}

const IconData& IconLibrary::getIcon(const std::string& name, int size) const {
    static IconData dummy;
    
    // Find closest size atlas
    int bestSize = 32;
    int minDiff = 1000000;
    for (int s : m_availableSizes) {
        int diff = std::abs(s - size);
        if (diff < minDiff) {
            minDiff = diff;
            bestSize = s;
        }
    }

    auto it = m_atlases.find(bestSize);
    if (it != m_atlases.end()) {
        auto iconIt = it->second.icons.find(name);
        if (iconIt != it->second.icons.end()) return iconIt->second;

        // Fallback aliases
        if (name == "close") {
            auto aliasIt = it->second.icons.find("x");
            if (aliasIt != it->second.icons.end()) return aliasIt->second;
        } else if (name == "cube") {
            auto aliasIt = it->second.icons.find("box");
            if (aliasIt != it->second.icons.end()) return aliasIt->second;
        }
    }
    return dummy;
}

unsigned int IconLibrary::getAtlasTexture(int size) const {
    // Find closest size atlas
    int bestSize = 32;
    int minDiff = 1000000;
    for (int s : m_availableSizes) {
        int diff = std::abs(s - size);
        if (diff < minDiff) {
            minDiff = diff;
            bestSize = s;
        }
    }

    auto it = m_atlases.find(bestSize);
    if (it != m_atlases.end()) return it->second.texture;
    return 0;
}

const uint8_t* IconLibrary::getRawAtlasPixels(int size, int& outWidth, int& outHeight) const {
    int bestSize = 32;
    int minDiff = 1000000;
    for (int s : m_availableSizes) {
        int diff = std::abs(s - size);
        if (diff < minDiff) {
            minDiff = diff;
            bestSize = s;
        }
    }

    auto it = m_atlases.find(bestSize);
    if (it != m_atlases.end() && !it->second.rawPixels.empty()) {
        outWidth = it->second.width;
        outHeight = it->second.height;
        return it->second.rawPixels.data();
    }
    outWidth = 0;
    outHeight = 0;
    return nullptr;
}

void IconLibrary::saveCachedPNG(const std::string& pngPath, unsigned char* data, int width, int height) {
    stbi_write_png(pngPath.c_str(), width, height, 4, data, width * 4);
}

void IconLibrary::setDarkTheme(bool dark) {
    if (m_darkTheme == dark) return;
    m_darkTheme = dark;
}

std::string IconLibrary::ensureCachedPNG(const std::string& name, int size) {
    std::string cachePath = getCachePath(name, size);
    if (fs::exists(cachePath)) {
        return cachePath;
    }

    try {
        fs::create_directories("cache/icons");
    } catch (...) {}

    // Find closest available atlas size
    int bestSize = 32;
    int minDiff = 1000000;
    for (int s : m_availableSizes) {
        int diff = std::abs(s - size);
        if (diff < minDiff) {
            minDiff = diff;
            bestSize = s;
        }
    }

    auto it = m_atlases.find(bestSize);
    if (it != m_atlases.end() && !it->second.rawPixels.empty()) {
        auto iconIt = it->second.icons.find(name);
        if (iconIt != it->second.icons.end() && iconIt->second.isValid) {
            const auto& data = iconIt->second;
            int rawW = it->second.width;
            int rawH = it->second.height;
            int srcX = std::max(0, static_cast<int>(std::round(data.uvMin.x * rawW)));
            int srcY = std::max(0, static_cast<int>(std::round(data.uvMin.y * rawH)));
            int srcW = data.width > 0 ? data.width : bestSize;
            int srcH = data.height > 0 ? data.height : bestSize;
            if (srcX + srcW > rawW) srcW = rawW - srcX;
            if (srcY + srcH > rawH) srcH = rawH - srcY;

            if (srcW > 0 && srcH > 0) {
                std::vector<uint8_t> subPixels(static_cast<size_t>(srcW) * static_cast<size_t>(srcH) * 4);
                for (int y = 0; y < srcH; ++y) {
                    const uint8_t* srcRow = &it->second.rawPixels[((srcY + y) * rawW + srcX) * 4];
                    std::memcpy(&subPixels[y * srcW * 4], srcRow, static_cast<size_t>(srcW) * 4);
                }

                saveCachedPNG(cachePath, subPixels.data(), srcW, srcH);
                return cachePath;
            }
        }
    }

    return cachePath;
}

} // namespace Engivix::UI
