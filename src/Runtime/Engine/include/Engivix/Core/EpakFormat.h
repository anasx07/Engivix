#pragma once

#include <zlib.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace Engivix {

    constexpr uint32_t EPAK_VERSION_V1 = 1;
    constexpr uint32_t EPAK_VERSION_V2 = 2;

    constexpr uint32_t EPAK_FLAG_COMPRESSED = 1u << 0;
    // Legacy on-disk flag name. This enables reversible obfuscation only; it is not encryption.
    constexpr uint32_t EPAK_FLAG_PROTECTED  = 1u << 1;

    struct PakHeaderV2 {
        char Magic[4] = { 'E', 'P', 'A', 'K' };
        uint32_t Version = EPAK_VERSION_V2;
        uint32_t FileCount = 0;
        uint32_t Flags = 0;
        uint64_t TocOffset = 0;
        uint64_t TocCompressedSize = 0;
        uint64_t TocUncompressedSize = 0;
        uint32_t TocCrc32 = 0;
        uint32_t ArchiveSalt = 0;
    };

    namespace EpakDetail {
        inline uint64_t SplitMix64(uint64_t& state) {
            uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return z ^ (z >> 31);
        }

        // Deterministic XOR obfuscation against casual inspection, not cryptographic protection.
        // The embedded key is recoverable from the binary; this provides no confidentiality or
        // integrity and must not be used to protect secrets or trusted content.
        inline void EpakObfuscateBuffer(uint8_t* data, size_t size, uint32_t salt, uint64_t contextId) {
            if (!data || size == 0) return;

            // Deterministic engine key mixed with per-archive salt and per-entry contextId
            static constexpr uint64_t kKey0 = 0x454E47565850414BULL; // "ENGVXPAK"
            static constexpr uint64_t kKey1 = 0xA3D91F47C80B2E65ULL;
            static constexpr uint64_t kKey2 = 0x5B7E151628AED2A6ULL;

            uint64_t s1 = kKey0 ^ (static_cast<uint64_t>(salt) * 0xD6E8FEB86659FD93ULL) ^ (contextId * 0x9E3779B97F4A7C15ULL);
            uint64_t s2 = kKey1 ^ ((contextId ^ 0xA5A5A5A5A5A5A5A5ULL) * 0xBF58476D1CE4E5B9ULL) ^ (static_cast<uint64_t>(salt) << 17);
            uint64_t state = kKey2 ^ SplitMix64(s1) ^ SplitMix64(s2);

            size_t i = 0;
            while (i + 8 <= size) {
                uint64_t ks = SplitMix64(state);
                uint64_t block = 0;
                std::memcpy(&block, data + i, 8);
                block ^= ks;
                std::memcpy(data + i, &block, 8);
                i += 8;
            }
            if (i < size) {
                uint64_t ks = SplitMix64(state);
                for (; i < size; ++i) {
                    data[i] ^= static_cast<uint8_t>(ks & 0xFFu);
                    ks >>= 8;
                }
            }
        }

        inline uint32_t ComputeCrc32(const uint8_t* data, size_t size) {
            uLong crc = ::crc32(0L, Z_NULL, 0);
            if (data && size > 0) {
                crc = ::crc32(crc, reinterpret_cast<const Bytef*>(data), static_cast<uInt>(size));
            }
            return static_cast<uint32_t>(crc);
        }

        inline bool CompressZlib(const std::vector<uint8_t>& raw, std::vector<uint8_t>& outCompressed) {
            if (raw.empty()) {
                outCompressed.clear();
                return false;
            }
            uLongf bound = ::compressBound(static_cast<uLong>(raw.size()));
            outCompressed.resize(bound);
            uLongf destLen = bound;
            int res = ::compress2(outCompressed.data(), &destLen, raw.data(), static_cast<uLong>(raw.size()), Z_DEFAULT_COMPRESSION);
            if (res != Z_OK || destLen >= raw.size()) {
                outCompressed.clear();
                return false;
            }
            outCompressed.resize(destLen);
            return true;
        }

        inline bool DecompressZlib(const uint8_t* compressed, size_t compressedSize, size_t uncompressedSize, std::vector<uint8_t>& outRaw) {
            outRaw.resize(uncompressedSize);
            if (uncompressedSize == 0) return true;
            uLongf destLen = static_cast<uLongf>(uncompressedSize);
            int res = ::uncompress(outRaw.data(), &destLen, compressed, static_cast<uLong>(compressedSize));
            if (res != Z_OK || destLen != uncompressedSize) {
                outRaw.clear();
                return false;
            }
            return true;
        }

        inline void AppendUInt32(std::vector<uint8_t>& dst, uint32_t v) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
            dst.insert(dst.end(), p, p + sizeof(v));
        }

        inline void AppendUInt64(std::vector<uint8_t>& dst, uint64_t v) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
            dst.insert(dst.end(), p, p + sizeof(v));
        }

        inline bool ReadUInt32(const uint8_t* src, size_t total, size_t& offset, uint32_t& outV) {
            if (offset + sizeof(uint32_t) > total) return false;
            std::memcpy(&outV, src + offset, sizeof(uint32_t));
            offset += sizeof(uint32_t);
            return true;
        }

        inline bool ReadUInt64(const uint8_t* src, size_t total, size_t& offset, uint64_t& outV) {
            if (offset + sizeof(uint64_t) > total) return false;
            std::memcpy(&outV, src + offset, sizeof(uint64_t));
            offset += sizeof(uint64_t);
            return true;
        }
    } // namespace EpakDetail

    struct EpakBuildResult {
        bool Success = false;
        size_t FileCount = 0;
        uint64_t RawBytes = 0;
        uint64_t PackedBytes = 0;
        std::string ErrorMessage;
    };

    inline EpakBuildResult BuildEpakV2Archive(
        const std::filesystem::path& inputDir,
        const std::filesystem::path& outputPakPath,
        bool compress = true,
        bool obfuscate = true
    ) {
        EpakBuildResult result;
        std::error_code ec;
        if (!std::filesystem::exists(inputDir, ec)) {
            result.ErrorMessage = "Input directory does not exist: " + inputDir.string();
            return result;
        }

        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(inputDir, ec)) {
            if (ec) {
                result.ErrorMessage = "Failed enumerating input directory: " + ec.message();
                return result;
            }
            if (entry.is_regular_file(ec)) {
                files.push_back(entry.path());
            }
        }
        std::sort(files.begin(), files.end());

        std::filesystem::create_directories(outputPakPath.parent_path(), ec);
        std::ofstream out(outputPakPath, std::ios::binary);
        if (!out.is_open()) {
            result.ErrorMessage = "Failed to open output archive: " + outputPakPath.string();
            return result;
        }

        // Derive deterministic archive salt from archive path + file count
        uint32_t archiveSalt = EpakDetail::ComputeCrc32(
            reinterpret_cast<const uint8_t*>(outputPakPath.filename().generic_string().data()),
            outputPakPath.filename().generic_string().size()
        );
        archiveSalt ^= static_cast<uint32_t>(files.size() * 2654435761u);
        if (archiveSalt == 0) archiveSalt = 0x5EEDC0DEu;

        PakHeaderV2 header{};
        header.FileCount = static_cast<uint32_t>(files.size());
        header.Flags = (compress ? EPAK_FLAG_COMPRESSED : 0u) | (obfuscate ? EPAK_FLAG_PROTECTED : 0u);
        header.ArchiveSalt = archiveSalt;

        // Reserve header space at offset 0
        out.write(reinterpret_cast<const char*>(&header), sizeof(PakHeaderV2));
        uint64_t currentOffset = sizeof(PakHeaderV2);

        struct TocRecord {
            std::string RelPath;
            uint64_t Offset = 0;
            uint64_t CompressedSize = 0;
            uint64_t UncompressedSize = 0;
            uint32_t Flags = 0;
            uint32_t Crc32 = 0;
        };
        std::vector<TocRecord> tocRecords;
        tocRecords.reserve(files.size());

        for (size_t i = 0; i < files.size(); ++i) {
            std::ifstream in(files[i], std::ios::binary | std::ios::ate);
            if (!in.is_open()) {
                result.ErrorMessage = "Failed to read file for packing: " + files[i].string();
                return result;
            }

            std::streampos pos = in.tellg();
            uint64_t rawSize = (pos > 0) ? static_cast<uint64_t>(pos) : 0;
            in.seekg(0, std::ios::beg);

            std::vector<uint8_t> rawBuf(static_cast<size_t>(rawSize));
            if (rawSize > 0) {
                in.read(reinterpret_cast<char*>(rawBuf.data()), static_cast<std::streamsize>(rawSize));
            }
            in.close();

            result.RawBytes += rawSize;
            uint32_t crc = EpakDetail::ComputeCrc32(rawBuf.data(), rawBuf.size());

            std::vector<uint8_t> payload;
            uint32_t entryFlags = 0;
            if (compress && EpakDetail::CompressZlib(rawBuf, payload)) {
                entryFlags |= EPAK_FLAG_COMPRESSED;
            } else {
                payload = std::move(rawBuf);
            }

            if (obfuscate) {
                EpakDetail::EpakObfuscateBuffer(payload.data(), payload.size(), archiveSalt, static_cast<uint64_t>(i + 1));
                entryFlags |= EPAK_FLAG_PROTECTED;
            }

            if (!payload.empty()) {
                out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
            }

            TocRecord rec;
            rec.RelPath = std::filesystem::relative(files[i], inputDir, ec).generic_string();
            std::replace(rec.RelPath.begin(), rec.RelPath.end(), '\\', '/');
            rec.Offset = currentOffset;
            rec.CompressedSize = static_cast<uint64_t>(payload.size());
            rec.UncompressedSize = rawSize;
            rec.Flags = entryFlags;
            rec.Crc32 = crc;
            tocRecords.push_back(std::move(rec));

            currentOffset += static_cast<uint64_t>(payload.size());
        }

        // Serialize TOC (variable-length paths)
        std::vector<uint8_t> rawToc;
        rawToc.reserve(files.size() * 64);
        for (const auto& rec : tocRecords) {
            uint32_t pathLen = static_cast<uint32_t>(rec.RelPath.size());
            EpakDetail::AppendUInt32(rawToc, pathLen);
            rawToc.insert(rawToc.end(), rec.RelPath.begin(), rec.RelPath.end());
            EpakDetail::AppendUInt64(rawToc, rec.Offset);
            EpakDetail::AppendUInt64(rawToc, rec.CompressedSize);
            EpakDetail::AppendUInt64(rawToc, rec.UncompressedSize);
            EpakDetail::AppendUInt32(rawToc, rec.Flags);
            EpakDetail::AppendUInt32(rawToc, rec.Crc32);
        }

        std::vector<uint8_t> finalToc;
        bool tocCompressed = false;
        if (compress && EpakDetail::CompressZlib(rawToc, finalToc)) {
            tocCompressed = true;
        } else {
            finalToc = rawToc;
        }

        uint32_t tocCrc = EpakDetail::ComputeCrc32(rawToc.data(), rawToc.size());
        if (obfuscate) {
            static constexpr uint64_t kTocContextId = 0x544F4332ULL; // "TOC2"
            EpakDetail::EpakObfuscateBuffer(finalToc.data(), finalToc.size(), archiveSalt, kTocContextId);
        }

        header.TocOffset = currentOffset;
        header.TocUncompressedSize = static_cast<uint64_t>(rawToc.size());
        header.TocCompressedSize = static_cast<uint64_t>(finalToc.size());
        header.TocCrc32 = tocCrc;
        if (tocCompressed) {
            header.Flags |= EPAK_FLAG_COMPRESSED;
        } else {
            // Note: clear archive-level flag bit only for TOC detection? Better track explicitly:
            // Bit 2 marks compressed TOC specifically
            header.Flags &= ~(1u << 2);
        }
        if (tocCompressed) {
            header.Flags |= (1u << 2);
        }

        if (!finalToc.empty()) {
            out.write(reinterpret_cast<const char*>(finalToc.data()), static_cast<std::streamsize>(finalToc.size()));
        }
        uint64_t totalSize = currentOffset + static_cast<uint64_t>(finalToc.size());

        out.seekp(0, std::ios::beg);
        out.write(reinterpret_cast<const char*>(&header), sizeof(PakHeaderV2));
        out.close();

        result.Success = true;
        result.FileCount = files.size();
        result.PackedBytes = totalSize;
        return result;
    }

} // namespace Engivix
