#include "NVRHIShaderSources.h"
#include "Engivix/Core/VFS.h"
#include "EmbeddedShaders.h"
#include <stb_image.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace Engivix {

    std::string LoadNVRHIHLSLSource(const char* vfsRelPath, const char* embeddedFallback) {
        if (VFS::Exists(vfsRelPath)) {
            std::vector<uint8_t> vfsBytes = VFS::ReadFile(vfsRelPath);
            if (!vfsBytes.empty()) {
                return std::string(vfsBytes.begin(), vfsBytes.end());
            }
        }

        std::vector<std::string> searchPaths = {
            vfsRelPath,
            std::string("../") + vfsRelPath,
            std::string("../../") + vfsRelPath
        };
        std::string vfsPath = VFS::Resolve(vfsRelPath);
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }
        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string content = buffer.str();
                if (!content.empty()) return content;
            }
        }
        return embeddedFallback ? std::string(embeddedFallback) : std::string();
    }

    unsigned char* LoadNVRHITextureRGBA(const std::string& rawPath, int& width, int& height) {
        width = 0;
        height = 0;
        int channels = 0;
        if (rawPath.empty()) return nullptr;

        std::error_code ec;
        std::string resolvedPath = VFS::Resolve(rawPath);
        if (!resolvedPath.empty() && std::filesystem::exists(resolvedPath, ec)) {
            if (stbi_uc* data = stbi_load(resolvedPath.c_str(), &width, &height, &channels, 4)) {
                return data;
            }
        }
        if (std::filesystem::exists(rawPath, ec)) {
            if (stbi_uc* data = stbi_load(rawPath.c_str(), &width, &height, &channels, 4)) {
                return data;
            }
        }

        std::vector<uint8_t> bytes;
        if (VFS::Exists(rawPath)) {
            bytes = VFS::ReadFile(rawPath);
        } else if (!resolvedPath.empty() && VFS::Exists(resolvedPath)) {
            bytes = VFS::ReadFile(resolvedPath);
        }
        if (!bytes.empty()) {
            return stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 4);
        }
        return nullptr;
    }

    std::string LoadStandardPBRSource() {
        return LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/StandardPBR.hlsl", EmbeddedShaders::StandardPBR);
    }

    std::string LoadDeferredShadingSource() {
        std::string source = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/DeferredShading.hlsl", EmbeddedShaders::DeferredShading);
        const std::string marker = "#include \"VirtualShadowMap.hlsli\"";
        const size_t markerPos = source.find(marker);
        if (markerPos != std::string::npos) {
            const std::string vsm = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/VirtualShadowMap.hlsli", EmbeddedShaders::VirtualShadowMap);
            if (!vsm.empty()) source.replace(markerPos, marker.size(), vsm);
            else source.erase(markerPos, marker.size());
        }
        return source;
    }

    std::string LoadPostProcessSource() {
        return LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/PostProcess.hlsl", EmbeddedShaders::PostProcess);
    }

} // namespace Engivix
