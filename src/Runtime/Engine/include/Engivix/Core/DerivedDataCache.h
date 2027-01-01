#pragma once

#include "Engivix/Core.h"
#include <cstdint>
#include <string>
#include <vector>

namespace Engivix {

    // Content-addressed Hash Derived Data Cache (DDC) — UE5 / Frostbite pattern.
    // Stores cooked binary blobs keyed by (bucket, 64-bit FNV-1a content hash) so
    // unchanged shaders, textures, meshes, and animations skip re-cooking instantly.
    class ENGIVIX_API DerivedDataCache {
    public:
        struct Stats {
            uint64_t Hits = 0;
            uint64_t Misses = 0;
            uint64_t BytesRead = 0;
            uint64_t BytesWritten = 0;
        };

        // Configure root directory for cached blobs (defaults to ".engivix_ddc").
        static void SetCacheDirectory(const std::string& dirPath);
        static std::string GetCacheDirectory();

        // Deterministic 64-bit FNV-1a hash helpers.
        static uint64_t ComputeHash(const void* data, size_t size, uint64_t seed = 14695981039346656037ULL);
        static uint64_t ComputeStringHash(const std::string& str, uint64_t seed = 14695981039346656037ULL);
        static uint64_t ComputeFileHash(const std::string& filePath, uint64_t seed = 14695981039346656037ULL);

        // Cache operations (atomic write via temp file + rename).
        static bool Contains(const std::string& bucket, uint64_t contentHash);
        static bool Store(const std::string& bucket, uint64_t contentHash, const void* data, size_t size);
        static bool TryLoad(const std::string& bucket, uint64_t contentHash, std::vector<uint8_t>& outBytes);
        static uint64_t ClearBucket(const std::string& bucket);

        static Stats GetStats();
        static void ResetStats();
    };

}
