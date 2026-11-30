#pragma once

#include "Engivix/Core.h"
#include <cstdint>
#include <string>
#include <vector>

namespace Engivix {

    enum class ETextureCompressFormat : uint32_t {
        Unknown = 0,
        RGBA8_UNORM,
        RGBA8_UNORM_SRGB,
        BC1_UNORM,
        BC1_UNORM_SRGB,
        BC3_UNORM,
        BC3_UNORM_SRGB,
        BC4_UNORM,
        BC5_UNORM,
        BC7_UNORM,
        BC7_UNORM_SRGB
    };

    struct DDSMipLevel {
        uint32_t Width = 0;
        uint32_t Height = 0;
        uint32_t RowPitch = 0;
        uint32_t SlicePitch = 0;
        uint32_t DataOffset = 0;
        uint32_t DataSize = 0;
    };

    struct ENGIVIX_API DDSImageData {
        uint32_t Width = 0;
        uint32_t Height = 0;
        uint32_t MipCount = 0;
        ETextureCompressFormat Format = ETextureCompressFormat::Unknown;
        bool IsSRGB = false;
        std::vector<DDSMipLevel> Mips;
        std::vector<uint8_t> Payload; // Concatenated mip payloads

        bool IsValid() const {
            return Width > 0 && Height > 0 && MipCount > 0 &&
                   Format != ETextureCompressFormat::Unknown &&
                   Mips.size() == MipCount && !Payload.empty();
        }
    };

    /**
     * Pure C++ GPU Texture Compressor & DX10 .dds Container Codec.
     * Supports BC7 (RGBA/sRGB), BC5 (2-channel RG normals), and BC4 (1-channel grayscale)
     * with automatic mipmap chain generation and CPU decode fallback for UI thumbnails.
     */
    class ENGIVIX_API TextureCompression {
    public:
        static bool IsDDSFile(const std::string& path);
        static bool IsDDSBytes(const uint8_t* data, size_t size);

        // Compresses raw RGBA8 pixels (row-major, top-to-bottom) into a DX10 .dds container in memory
        static bool CompressRGBAToDDSMemory(
            const uint8_t* rgbaPixels,
            uint32_t width,
            uint32_t height,
            ETextureCompressFormat targetFormat,
            bool generateMipmaps,
            std::vector<uint8_t>& outDDSBytes
        );

        // Compresses an existing image file (.png, .jpg, .tga, .bmp) into a DX10 .dds file on disk
        static bool CompressImageFileToDDS(
            const std::string& sourceImagePath,
            const std::string& outputDDSPath,
            ETextureCompressFormat targetFormat,
            bool generateMipmaps = true
        );

        // Parses a DX10/legacy DDS byte buffer into structured mips & compressed blocks
        static bool ParseDDSFromMemory(const uint8_t* bytes, size_t byteSize, DDSImageData& outImage);
        static bool ParseDDSFile(const std::string& path, DDSImageData& outImage);

        // Decodes mip 0 of a parsed DDS (or DDS file) back to RGBA8 for CPU inspection, tests, or thumbnails
        static bool DecodeDDSToRGBA(const DDSImageData& dds, std::vector<uint8_t>& outRGBA, uint32_t& outWidth, uint32_t& outHeight);
        static bool LoadDDSAsRGBA(const std::string& path, std::vector<uint8_t>& outRGBA, uint32_t& outWidth, uint32_t& outHeight);

        static uint32_t GetBlockBytes(ETextureCompressFormat fmt);
        static bool IsBlockCompressed(ETextureCompressFormat fmt);
        static const char* FormatToString(ETextureCompressFormat fmt);
    };

}
