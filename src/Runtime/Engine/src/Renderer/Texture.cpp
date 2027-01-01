#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/TextureCompression.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include <stb_image.h>
#include "Engivix/Core/Log.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/VFS.h"
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <limits>
#include <nlohmann/json.hpp>
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <stb_image_resize2.h>

namespace Engivix {

    namespace {
        uint32_t GetMaxResolutionFromMeta(const std::string& path) {
            if (path.empty()) return 0;
            const std::string metaPath = path + ".meta";
            nlohmann::json meta;
            std::error_code ec;
            if (std::filesystem::exists(metaPath, ec)) {
                try {
                    std::ifstream file(metaPath);
                    if (file.is_open()) file >> meta;
                } catch (...) { return 0; }
            } else if (VFS::Exists(metaPath)) {
                try {
                    auto bytes = VFS::ReadFile(metaPath);
                    if (!bytes.empty()) meta = nlohmann::json::parse(bytes.begin(), bytes.end());
                } catch (...) { return 0; }
            }
            if (meta.contains("MaxResolution") && meta["MaxResolution"].is_number_unsigned()) {
                return meta["MaxResolution"].get<uint32_t>();
            }
            if (meta.contains("MaxResolution") && meta["MaxResolution"].is_number_integer()) {
                const auto value = meta["MaxResolution"].get<int64_t>();
                return value > 0 ? static_cast<uint32_t>(value) : 0;
            }
            return 0;
        }

        stbi_uc* ResizePixelsToMaxDimension(stbi_uc* sourcePixels, int& width, int& height,
                                            int channels, uint32_t maxDimension) {
            if (!sourcePixels || width <= 0 || height <= 0 || (channels != 3 && channels != 4) ||
                maxDimension == 0 || (static_cast<uint32_t>(width) <= maxDimension &&
                                     static_cast<uint32_t>(height) <= maxDimension)) {
                return sourcePixels;
            }
            const double scale = static_cast<double>(maxDimension) / static_cast<double>(std::max(width, height));
            const int resizedWidth = std::max(1, static_cast<int>(std::lround(width * scale)));
            const int resizedHeight = std::max(1, static_cast<int>(std::lround(height * scale)));
            const size_t byteCount = static_cast<size_t>(resizedWidth) * resizedHeight * channels;
            std::vector<stbi_uc> resized(static_cast<size_t>(byteCount));
            const stbir_pixel_layout layout = channels == 4 ? STBIR_RGBA : STBIR_RGB;
            if (!stbir_resize_uint8_srgb(sourcePixels, width, height, 0, resized.data(), resizedWidth,
                                         resizedHeight, 0, layout)) {
                stbi_image_free(sourcePixels);
                return nullptr;
            }
            auto* result = static_cast<stbi_uc*>(std::malloc(byteCount));
            if (!result) {
                stbi_image_free(sourcePixels);
                return nullptr;
            }
            std::memcpy(result, resized.data(), byteCount);
            stbi_image_free(sourcePixels);
            width = resizedWidth;
            height = resizedHeight;
            return result;
        }

        bool IsPixelArtOrUIPath(const std::string& path) {
            if (path.empty()) return false;

            // Check for .meta file (disk or VFS/pak)
            std::string metaPath = path + ".meta";
            std::error_code ec;
            nlohmann::json metaJson;
            bool hasMeta = false;
            if (std::filesystem::exists(metaPath, ec)) {
                try {
                    std::ifstream metaFile(metaPath);
                    if (metaFile.is_open()) {
                        metaJson = nlohmann::json::parse(metaFile);
                        hasMeta = true;
                    }
                } catch (...) {}
            } else if (VFS::Exists(metaPath)) {
                try {
                    auto bytes = VFS::ReadFile(metaPath);
                    if (!bytes.empty()) {
                        metaJson = nlohmann::json::parse(bytes.begin(), bytes.end());
                        hasMeta = true;
                    }
                } catch (...) {}
            }
            if (hasMeta) {
                if (metaJson.contains("FilterMode") && metaJson["FilterMode"] == "Nearest") return true;
                if (metaJson.contains("GenerateMipmaps") && metaJson["GenerateMipmaps"].is_boolean()) {
                    if (!metaJson["GenerateMipmaps"].get<bool>()) return true;
                    else return false;
                }
                if (metaJson.contains("Type")) {
                    std::string t = metaJson["Type"].get<std::string>();
                    if (t == "UI" || t == "PixelArt" || t == "Sprite") return true;
                }
            }

            // Fallback: check path string
            std::string lowerPath = path;
            std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), ::tolower);
            if (lowerPath.find("/ui/") != std::string::npos || lowerPath.find("\\ui\\") != std::string::npos ||
                lowerPath.find("pixelart") != std::string::npos || lowerPath.find("pixel_art") != std::string::npos ||
                lowerPath.find("/sprites/") != std::string::npos || lowerPath.find("\\sprites\\") != std::string::npos) {
                return true;
            }

            return false;
        }

        stbi_uc* LoadStbiPixelsFromPathOrVFS(const std::string& path, int& width, int& height, int& channels) {
            if (TextureCompression::IsDDSFile(path)) {
                std::vector<uint8_t> ddsRgba;
                uint32_t dw = 0, dh = 0;
                if (TextureCompression::LoadDDSAsRGBA(path, ddsRgba, dw, dh) && !ddsRgba.empty()) {
                    width = static_cast<int>(dw);
                    height = static_cast<int>(dh);
                    channels = 4;
                    stbi_uc* outBuf = static_cast<stbi_uc*>(std::malloc(ddsRgba.size()));
                    if (outBuf) {
                        std::memcpy(outBuf, ddsRgba.data(), ddsRgba.size());
                        return outBuf;
                    }
                }
            }

            std::error_code ec;
            if (std::filesystem::exists(path, ec)) {
                return stbi_load(path.c_str(), &width, &height, &channels, 0);
            }
            std::string resolved = VFS::Resolve(path);
            if (!resolved.empty() && std::filesystem::exists(resolved, ec)) {
                return stbi_load(resolved.c_str(), &width, &height, &channels, 0);
            }
            std::vector<uint8_t> bytes = VFS::ReadFile(path);
            if (bytes.empty() && !resolved.empty()) {
                bytes = VFS::ReadFile(resolved);
            }
            if (!bytes.empty()) {
                if (bytes.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
                    ENG_CORE_ERROR("Texture file too large for stbi_load_from_memory: {} ({} bytes)", path, bytes.size());
                    return nullptr;
                }
                return stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 0);
            }
            return nullptr;
        }
    }

    Texture2D::Texture2D(const std::string& path)
        : m_Path(path)
    {
        m_Alive = std::make_shared<bool>(true);

        TaskScheduler::Get().Enqueue([this, path, alive = m_Alive]() {
            int width = 0, height = 0, channels = 0;
            stbi_uc* data = LoadStbiPixelsFromPathOrVFS(path, width, height, channels);

            if (!*alive) {
                if (data) stbi_image_free(data);
                return;
            }

            if (!data) {
                ENG_CORE_ERROR("Failed to load image asynchronously! Path: {0}", path);
                return;
            }

            const uint32_t maxResolution = GetMaxResolutionFromMeta(path);
            if (maxResolution > 0 && (static_cast<uint32_t>(width) > maxResolution ||
                                      static_cast<uint32_t>(height) > maxResolution)) {
                data = ResizePixelsToMaxDimension(data, width, height, channels, maxResolution);
                if (!data) {
                    ENG_CORE_ERROR("Failed to resize texture '{}' to max resolution {}", path, maxResolution);
                    return;
                }
            }

            if (channels != 3 && channels != 4) {
                ENG_CORE_ERROR("Unsupported texture channel count asynchronously: {0} for image: {1}", channels, path);
                stbi_image_free(data);
                return;
            }

            // Manual flip to be thread-safe
            if (width <= 0 || height <= 0) {
                ENG_CORE_ERROR("Invalid texture dimensions ({0}x{1}) for image: {2}", width, height, path);
                stbi_image_free(data);
                return;
            }
            const size_t rowSize = static_cast<size_t>(width) * static_cast<size_t>(channels);
            for (size_t y = 0; y < static_cast<size_t>(height) / 2; ++y) {
                stbi_uc* row1 = data + y * rowSize;
                stbi_uc* row2 = data + (static_cast<size_t>(height) - 1 - y) * rowSize;
                for (size_t x = 0; x < rowSize; ++x) std::swap(row1[x], row2[x]);
            }

            TaskScheduler::Get().EnqueueMainThread([this, data, width, height, channels, alive, path = m_Path]() {
                if (!*alive) {
                    stbi_image_free(data);
                    return;
                }

                m_Width = width;
                m_Height = height;

                uint32_t internalFormat = 0, dataFormat = 0;
                if (channels == 4) {
                    internalFormat = GraphicsAPI::CompressedRGBA;
                    dataFormat = GraphicsAPI::RGBA;
                } else if (channels == 3) {
                    internalFormat = GraphicsAPI::CompressedRGB;
                    dataFormat = GraphicsAPI::RGB;
                }

                m_InternalFormat = internalFormat;
                m_DataFormat = dataFormat;

                bool isPixelArtOrUI = IsPixelArtOrUIPath(path);
                m_MipLevels = 1;
                if (!isPixelArtOrUI && m_Width > 0 && m_Height > 0) {
                    m_MipLevels = static_cast<uint32_t>(std::floor(std::log2(std::max(m_Width, m_Height)))) + 1;
                    if (m_MipLevels == 0) m_MipLevels = 1;
                }

                GraphicsAPI::CreateTextures(GraphicsAPI::Texture2D, 1, &m_RendererID);
                GraphicsAPI::TextureStorage2D(m_RendererID, m_MipLevels, internalFormat, m_Width, m_Height);

                if (isPixelArtOrUI) {
                    GraphicsAPI::TextureParameteri(m_RendererID, GraphicsAPI::TextureMinFilter, GraphicsAPI::Nearest);
                    GraphicsAPI::TextureParameteri(m_RendererID, GraphicsAPI::TextureMagFilter, GraphicsAPI::Nearest);
                } else {
                    GraphicsAPI::TextureParameteri(m_RendererID, GraphicsAPI::TextureMinFilter, m_MipLevels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GraphicsAPI::Linear);
                    GraphicsAPI::TextureParameteri(m_RendererID, GraphicsAPI::TextureMagFilter, GraphicsAPI::Linear);
                }

                GraphicsAPI::TextureParameteri(m_RendererID, GraphicsAPI::TextureWrapS, GraphicsAPI::Repeat);
                GraphicsAPI::TextureParameteri(m_RendererID, GraphicsAPI::TextureWrapT, GraphicsAPI::Repeat);

                GraphicsAPI::TextureSubImage2D(m_RendererID, 0, 0, 0, m_Width, m_Height, dataFormat, GraphicsAPI::UnsignedByte, data);

                if (m_MipLevels > 1) {
                    GraphicsAPI::GenerateTextureMipmap(m_RendererID);
                }

                stbi_image_free(data);
                m_IsLoaded = true;
            });
        });
    }

    Texture2D::Texture2D(uint32_t width, uint32_t height)
        : m_Width(width), m_Height(height)
    {
        GLint maxTexSize = 16384;
        if (glGetIntegerv)
        {
            glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
            if (maxTexSize <= 0) maxTexSize = 16384;
        }
        if (width > (uint32_t)maxTexSize || height > (uint32_t)maxTexSize || width == 0 || height == 0)
        {
            ENG_CORE_ERROR("Invalid texture size ({0}x{1}) or exceeds GL_MAX_TEXTURE_SIZE ({2})!", width, height, maxTexSize);
            m_Width = 0;
            m_Height = 0;
            return;
        }

        m_InternalFormat = GL_RGBA8;
        m_DataFormat = GL_RGBA;

        m_MipLevels = static_cast<uint32_t>(std::floor(std::log2(std::max(m_Width, m_Height)))) + 1;
        if (m_MipLevels == 0) m_MipLevels = 1;

        if (!GraphicsAPI::GetImpl()) return;

        GraphicsAPI::CreateTextures(GL_TEXTURE_2D, 1, &m_RendererID);
        GraphicsAPI::TextureStorage2D(m_RendererID, m_MipLevels, m_InternalFormat, m_Width, m_Height);

        GraphicsAPI::TextureParameteri(m_RendererID, GL_TEXTURE_MIN_FILTER, m_MipLevels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        GraphicsAPI::TextureParameteri(m_RendererID, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        GraphicsAPI::TextureParameteri(m_RendererID, GL_TEXTURE_WRAP_S, GL_REPEAT);
        GraphicsAPI::TextureParameteri(m_RendererID, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }

    Texture2D::Texture2D(uint32_t width, uint32_t height, void* data, uint32_t channels)
        : m_Width(width), m_Height(height)
    {
        if (channels != 3 && channels != 4)
        {
            ENG_CORE_ERROR("Unsupported texture channel count: {0} in buffer constructor", channels);
            m_Width = 0;
            m_Height = 0;
            return;
        }

        GLint maxTexSize = 16384;
        if (glGetIntegerv)
        {
            glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
            if (maxTexSize <= 0) maxTexSize = 16384;
        }
        if (width > (uint32_t)maxTexSize || height > (uint32_t)maxTexSize || width == 0 || height == 0)
        {
            ENG_CORE_ERROR("Invalid texture size ({0}x{1}) or exceeds GL_MAX_TEXTURE_SIZE ({2})!", width, height, maxTexSize);
            m_Width = 0;
            m_Height = 0;
            return;
        }

        m_IsLoaded = true;

        if (channels == 4)
        {
            m_InternalFormat = GL_RGBA8;
            m_DataFormat = GL_RGBA;
        }
        else if (channels == 3)
        {
            m_InternalFormat = GL_RGB8;
            m_DataFormat = GL_RGB;
        }

        m_MipLevels = static_cast<uint32_t>(std::floor(std::log2(std::max(m_Width, m_Height)))) + 1;
        if (m_MipLevels == 0) m_MipLevels = 1;

        if (!GraphicsAPI::GetImpl()) return;

        GraphicsAPI::CreateTextures(GL_TEXTURE_2D, 1, &m_RendererID);
        GraphicsAPI::TextureStorage2D(m_RendererID, m_MipLevels, m_InternalFormat, m_Width, m_Height);

        GraphicsAPI::TextureParameteri(m_RendererID, GL_TEXTURE_MIN_FILTER, m_MipLevels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        GraphicsAPI::TextureParameteri(m_RendererID, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        GraphicsAPI::TextureParameteri(m_RendererID, GL_TEXTURE_WRAP_S, GL_REPEAT);
        GraphicsAPI::TextureParameteri(m_RendererID, GL_TEXTURE_WRAP_T, GL_REPEAT);

        if (data)
        {
            GraphicsAPI::TextureSubImage2D(m_RendererID, 0, 0, 0, m_Width, m_Height, m_DataFormat, GL_UNSIGNED_BYTE, data);
            if (m_MipLevels > 1)
            {
                GraphicsAPI::GenerateTextureMipmap(m_RendererID);
            }
        }
    }

    Texture2D::~Texture2D()
    {
        if (m_Alive) {
            *m_Alive = false;
        }
        if (m_RendererID && GraphicsAPI::GetImpl())
            GraphicsAPI::DeleteTextures(1, &m_RendererID);
    }

    void Texture2D::Bind(uint32_t slot) const
    {
        GraphicsAPI::BindTextureUnit(slot, m_RendererID);
    }

    void Texture2D::SetData(void* data, uint32_t size)
    {
        uint32_t bpp = m_DataFormat == GL_RGBA ? 4 : 3;
        // In a complete implementation we would verify size == m_Width * m_Height * bpp
        GraphicsAPI::TextureSubImage2D(m_RendererID, 0, 0, 0, m_Width, m_Height, m_DataFormat, GL_UNSIGNED_BYTE, data);
        if (m_MipLevels > 1)
        {
            GraphicsAPI::GenerateTextureMipmap(m_RendererID);
        }
    }

    bool Texture2D::ResizeToMaxDimension(uint32_t maxDimension)
    {
        if (maxDimension == 0 || m_Path.empty() || !m_IsLoaded || !m_RendererID || !GraphicsAPI::GetImpl()) {
            return false;
        }
        if (m_Width <= maxDimension && m_Height <= maxDimension) {
            return true;
        }

        int sourceWidth = 0;
        int sourceHeight = 0;
        int channels = 0;
        stbi_uc* sourcePixels = LoadStbiPixelsFromPathOrVFS(m_Path, sourceWidth, sourceHeight, channels);
        if (!sourcePixels || sourceWidth <= 0 || sourceHeight <= 0 || (channels != 3 && channels != 4)) {
            if (sourcePixels) stbi_image_free(sourcePixels);
            ENG_CORE_ERROR("Texture2D::ResizeToMaxDimension: Failed to load source pixels for '{}'", m_Path);
            return false;
        }

        stbi_uc* resizedSource = ResizePixelsToMaxDimension(sourcePixels, sourceWidth, sourceHeight, channels, maxDimension);
        if (!resizedSource) {
            ENG_CORE_ERROR("Texture2D::ResizeToMaxDimension: Failed to resize '{}'", m_Path);
            return false;
        }

        // Match the vertical flip performed by the normal asynchronous texture loader.
        const int rowSize = sourceWidth * channels;
        for (int y = 0; y < sourceHeight / 2; ++y) {
            stbi_uc* row1 = resizedSource + y * rowSize;
            stbi_uc* row2 = resizedSource + (sourceHeight - 1 - y) * rowSize;
            for (int x = 0; x < rowSize; ++x) std::swap(row1[x], row2[x]);
        }

        const uint32_t resizedWidth = static_cast<uint32_t>(sourceWidth);
        const uint32_t resizedHeight = static_cast<uint32_t>(sourceHeight);
        const GLenum resizedDataFormat = channels == 4 ? GraphicsAPI::RGBA : GraphicsAPI::RGB;
        const GLenum resizedInternalFormat = channels == 4 ? GraphicsAPI::CompressedRGBA : GraphicsAPI::CompressedRGB;
        const uint32_t resizedMipLevels = static_cast<uint32_t>(
            std::floor(std::log2(std::max(resizedWidth, resizedHeight)))) + 1;

        GLuint resizedTexture = 0;
        GraphicsAPI::CreateTextures(GraphicsAPI::Texture2D, 1, &resizedTexture);
        if (!resizedTexture) return false;
        GraphicsAPI::TextureStorage2D(resizedTexture, resizedMipLevels, resizedInternalFormat,
            static_cast<GLsizei>(resizedWidth), static_cast<GLsizei>(resizedHeight));
        GraphicsAPI::TextureParameteri(resizedTexture, GraphicsAPI::TextureMinFilter,
            resizedMipLevels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GraphicsAPI::Linear);
        GraphicsAPI::TextureParameteri(resizedTexture, GraphicsAPI::TextureMagFilter, GraphicsAPI::Linear);
        GraphicsAPI::TextureParameteri(resizedTexture, GraphicsAPI::TextureWrapS, GraphicsAPI::Repeat);
        GraphicsAPI::TextureParameteri(resizedTexture, GraphicsAPI::TextureWrapT, GraphicsAPI::Repeat);
        GraphicsAPI::TextureSubImage2D(resizedTexture, 0, 0, 0,
            static_cast<GLsizei>(resizedWidth), static_cast<GLsizei>(resizedHeight),
            resizedDataFormat, GraphicsAPI::UnsignedByte, resizedSource);
        if (resizedMipLevels > 1) GraphicsAPI::GenerateTextureMipmap(resizedTexture);
        stbi_image_free(resizedSource);

        GraphicsAPI::DeleteTextures(1, &m_RendererID);
        m_RendererID = resizedTexture;
        m_Width = resizedWidth;
        m_Height = resizedHeight;
        m_MipLevels = resizedMipLevels;
        m_InternalFormat = resizedInternalFormat;
        m_DataFormat = resizedDataFormat;
        return true;
    }

    uint64_t Texture2D::GetBindlessHandle() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return 0;
        return GraphicsAPI::GetTextureHandle(m_RendererID);
    }

    void Texture2D::MakeResident() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return;
        uint64_t handle = GraphicsAPI::GetTextureHandle(m_RendererID);
        if (handle) GraphicsAPI::MakeTextureHandleResident(handle);
    }

    void Texture2D::MakeNonResident() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return;
        uint64_t handle = GraphicsAPI::GetTextureHandle(m_RendererID);
        if (handle) GraphicsAPI::MakeTextureHandleNonResident(handle);
    }

    // --- TextureCube ---

    TextureCube::TextureCube(const std::vector<std::string>& paths)
        : m_Paths(paths)
    {
        m_Alive = std::make_shared<bool>(true);

        TaskScheduler::Get().Enqueue([this, paths, alive = m_Alive]() {
            struct FaceData {
                stbi_uc* Data = nullptr;
                int Width = 0;
                int Height = 0;
                int Channels = 0;
            };
            std::vector<FaceData> faces(paths.size());

            for (size_t i = 0; i < paths.size(); ++i) {
                int w = 0, h = 0, ch = 0;
                stbi_uc* d = LoadStbiPixelsFromPathOrVFS(paths[i], w, h, ch);
                if (d) {
                    faces[i] = { d, w, h, ch };
                }
            }

            if (!*alive) {
                for (auto& face : faces) {
                    if (face.Data) stbi_image_free(face.Data);
                }
                return;
            }

            TaskScheduler::Get().EnqueueMainThread([this, faces = std::move(faces), alive]() mutable {
                if (!*alive) {
                    for (auto& face : faces) {
                        if (face.Data) stbi_image_free(face.Data);
                    }
                    return;
                }

                GLint maxTexSize = 16384;
                if (glGetIntegerv) {
                    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
                    if (maxTexSize <= 0) maxTexSize = 16384;
                }

                // Validate all 6 faces before proceeding with OpenGL cubemap upload
                bool valid = (faces.size() == 6);
                for (size_t i = 0; i < faces.size(); ++i) {
                    if (!faces[i].Data) {
                        ENG_CORE_ERROR("Failed to load cubemap face asynchronously: {0}", i < m_Paths.size() ? m_Paths[i] : "");
                        valid = false;
                    } else if (faces[i].Channels != 3 && faces[i].Channels != 4) {
                        ENG_CORE_ERROR("Unsupported texture channel count ({0}) for cubemap face: {1}", faces[i].Channels, i < m_Paths.size() ? m_Paths[i] : "");
                        valid = false;
                    } else if (faces[i].Width > maxTexSize || faces[i].Height > maxTexSize || faces[i].Width == 0 || faces[i].Height == 0) {
                        ENG_CORE_ERROR("Cubemap face '{0}' size ({1}x{2}) invalid or exceeds GL_MAX_TEXTURE_SIZE ({3})!", i < m_Paths.size() ? m_Paths[i] : "", faces[i].Width, faces[i].Height, maxTexSize);
                        valid = false;
                    }
                }

                if (!valid) {
                    ENG_CORE_ERROR("TextureCube: Aborting cubemap upload due to missing or invalid faces.");
                    for (auto& face : faces) {
                        if (face.Data) stbi_image_free(face.Data);
                    }
                    return;
                }

                m_Resolution = faces[0].Width;

                GraphicsAPI::GenTextures(1, &m_RendererID);
                GraphicsAPI::BindTexture(GL_TEXTURE_CUBE_MAP, m_RendererID);

                for (uint32_t i = 0; i < faces.size(); ++i) {
                    auto& face = faces[i];
                    GLenum format = (face.Channels == 4) ? GL_RGBA : GL_RGB;
                    GLenum internalFormat = (face.Channels == 4) ? GL_COMPRESSED_RGBA : GL_COMPRESSED_RGB;
                    GraphicsAPI::TexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, internalFormat, face.Width, face.Height, 0, format, GL_UNSIGNED_BYTE, face.Data);
                    stbi_image_free(face.Data);
                    face.Data = nullptr;
                }

                GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            });
        });
    }

    TextureCube::TextureCube(uint32_t resolution, bool isDepth)
        : m_Resolution(resolution)
    {
        GLint maxTexSize = 16384;
        if (glGetIntegerv)
        {
            glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
            if (maxTexSize <= 0) maxTexSize = 16384;
        }
        if (resolution > (uint32_t)maxTexSize || resolution == 0)
        {
            ENG_CORE_ERROR("Invalid cubemap resolution ({0}) or exceeds GL_MAX_TEXTURE_SIZE ({1})!", resolution, maxTexSize);
            m_Resolution = 0;
            return;
        }

        GraphicsAPI::GenTextures(1, &m_RendererID);
        GraphicsAPI::BindTexture(GL_TEXTURE_CUBE_MAP, m_RendererID);

        for (uint32_t i = 0; i < 6; ++i)
        {
            if (isDepth) {
                GraphicsAPI::TexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_DEPTH_COMPONENT, resolution, resolution, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            } else {
                GraphicsAPI::TexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA16F, resolution, resolution, 0, GL_RGBA, GL_FLOAT, nullptr);
            }
        }

        if (isDepth) {
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        } else {
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            // Important: pre-generate mipmaps so the texture is "complete" for sampling later
            if (glGenerateMipmap)
                glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
        }
    }

    TextureCube::~TextureCube()
    {
        if (m_Alive) {
            *m_Alive = false;
        }
        if (m_RendererID && GraphicsAPI::GetImpl())
            GraphicsAPI::DeleteTextures(1, &m_RendererID);
    }

    void TextureCube::Bind(uint32_t slot) const
    {
        GraphicsAPI::BindTextureUnit(slot, m_RendererID);
    }

    uint64_t TextureCube::GetBindlessHandle() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return 0;
        return GraphicsAPI::GetTextureHandle(m_RendererID);
    }

    void TextureCube::MakeResident() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return;
        uint64_t handle = GraphicsAPI::GetTextureHandle(m_RendererID);
        if (handle) GraphicsAPI::MakeTextureHandleResident(handle);
    }

    void TextureCube::MakeNonResident() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return;
        uint64_t handle = GraphicsAPI::GetTextureHandle(m_RendererID);
        if (handle) GraphicsAPI::MakeTextureHandleNonResident(handle);
    }

    // TextureCube streaming constructor — from 6 pre-decoded face buffers
    TextureCube::TextureCube(uint32_t resolution, const std::vector<void*>& faceData, uint32_t channels)
        : m_Resolution(resolution)
    {
        if (resolution == 0 || faceData.size() != 6 || (channels != 3 && channels != 4))
        {
            ENG_CORE_ERROR("TextureCube streaming constructor: invalid arguments (res={0}, faces={1}, ch={2})",
                resolution, (uint32_t)faceData.size(), channels);
            return;
        }

        GLenum format         = (channels == 4) ? GL_RGBA : GL_RGB;
        GLenum internalFormat = (channels == 4) ? GL_COMPRESSED_RGBA : GL_COMPRESSED_RGB;

        GraphicsAPI::GenTextures(1, &m_RendererID);
        GraphicsAPI::BindTexture(GL_TEXTURE_CUBE_MAP, m_RendererID);

        for (uint32_t i = 0; i < 6; ++i)
        {
            GraphicsAPI::TexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, internalFormat,
                resolution, resolution, 0, format, GL_UNSIGNED_BYTE, faceData[i]);
        }

        GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        GraphicsAPI::TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }

    // --- Texture3D ---

    Texture3D::Texture3D(uint32_t width, uint32_t height, uint32_t depth, void* data, uint32_t channels)
        : m_Width(width), m_Height(height), m_Depth(depth)
    {
        if (width == 0 || height == 0 || depth == 0 || (channels != 3 && channels != 4))
        {
            ENG_CORE_ERROR("Texture3D: invalid dimensions ({0}x{1}x{2}) or channel count ({3})",
                width, height, depth, channels);
            m_Width = m_Height = m_Depth = 0;
            return;
        }

        GLenum format         = (channels == 4) ? GL_RGBA : GL_RGB;
        GLenum internalFormat = (channels == 4) ? GL_RGBA8 : GL_RGB8;

        GraphicsAPI::GenTextures(1, &m_RendererID);
        GraphicsAPI::BindTexture(GL_TEXTURE_3D, m_RendererID);
        GraphicsAPI::TexImage3D(GL_TEXTURE_3D, 0, internalFormat, width, height, depth, 0, format, GL_UNSIGNED_BYTE, data);
        GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }

    Texture3D::Texture3D(const std::string& path, uint32_t depth)
        : m_Path(path), m_Depth(depth)
    {
        if (depth == 0)
        {
            ENG_CORE_ERROR("Texture3D: depth must be > 0 for path constructor");
            return;
        }

        m_Alive = std::make_shared<bool>(true);

        TaskScheduler::Get().Enqueue([this, path, depth, alive = m_Alive]() {
            int stripWidth = 0, stripHeight = 0, channels = 0;
            stbi_uc* data = stbi_load(path.c_str(), &stripWidth, &stripHeight, &channels, 0);
            if (!data) {
                ENG_CORE_ERROR("Texture3D: failed to load strip image asynchronously: {0}", path);
                return;
            }

            if (!*alive) {
                stbi_image_free(data);
                return;
            }

            if (channels != 3 && channels != 4) {
                ENG_CORE_ERROR("Texture3D: unsupported channel count asynchronously ({0}) in: {1}", channels, path);
                stbi_image_free(data);
                return;
            }

            if (depth == 0 || stripWidth <= 0 || stripHeight <= 0 ||
                static_cast<uint32_t>(stripWidth) % depth != 0) {
                ENG_CORE_ERROR("Texture3D: invalid strip dimensions ({0}x{1}) for depth ({2})", stripWidth, stripHeight, depth);
                stbi_image_free(data);
                return;
            }

            const uint32_t sliceW = static_cast<uint32_t>(stripWidth) / depth;
            const uint32_t sliceH = static_cast<uint32_t>(stripHeight);

            const size_t slicePixels = static_cast<size_t>(sliceW) * static_cast<size_t>(sliceH) * static_cast<size_t>(channels);
            std::vector<stbi_uc> packed(slicePixels * static_cast<size_t>(depth));
            for (uint32_t z = 0; z < depth; ++z) {
                for (uint32_t row = 0; row < sliceH; ++row) {
                    const stbi_uc* src = data + (static_cast<size_t>(row) * static_cast<size_t>(stripWidth) + static_cast<size_t>(z) * static_cast<size_t>(sliceW)) * static_cast<size_t>(channels);
                    stbi_uc*       dst = packed.data() + (static_cast<size_t>(z) * static_cast<size_t>(sliceH) + static_cast<size_t>(row)) * static_cast<size_t>(sliceW) * static_cast<size_t>(channels);
                    std::memcpy(dst, src, static_cast<size_t>(sliceW) * static_cast<size_t>(channels));
                }
            }
            stbi_image_free(data);

            TaskScheduler::Get().EnqueueMainThread([this, packed = std::move(packed), sliceW, sliceH, depth, channels, alive]() {
                if (!*alive) {
                    return;
                }

                m_Width  = sliceW;
                m_Height = sliceH;

                GLenum format         = (channels == 4) ? GL_RGBA : GL_RGB;
                GLenum internalFormat = (channels == 4) ? GL_RGBA8 : GL_RGB8;

                GraphicsAPI::GenTextures(1, &m_RendererID);
                GraphicsAPI::BindTexture(GL_TEXTURE_3D, m_RendererID);
                GraphicsAPI::TexImage3D(GL_TEXTURE_3D, 0, internalFormat, sliceW, sliceH, depth, 0, format, GL_UNSIGNED_BYTE, packed.data());
                GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                GraphicsAPI::TexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            });
        });
    }

    Texture3D::~Texture3D()
    {
        if (m_Alive) {
            *m_Alive = false;
        }
        if (m_RendererID && GraphicsAPI::GetImpl())
            GraphicsAPI::DeleteTextures(1, &m_RendererID);
    }

    void Texture3D::Bind(uint32_t slot) const
    {
        GraphicsAPI::BindTextureUnit(slot, m_RendererID);
    }

    uint64_t Texture3D::GetBindlessHandle() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return 0;
        return GraphicsAPI::GetTextureHandle(m_RendererID);
    }

    void Texture3D::MakeResident() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return;
        uint64_t handle = GraphicsAPI::GetTextureHandle(m_RendererID);
        if (handle) GraphicsAPI::MakeTextureHandleResident(handle);
    }

    void Texture3D::MakeNonResident() const {
        if (!m_RendererID || !GraphicsAPI::GetImpl()) return;
        uint64_t handle = GraphicsAPI::GetTextureHandle(m_RendererID);
        if (handle) GraphicsAPI::MakeTextureHandleNonResident(handle);
    }

}
