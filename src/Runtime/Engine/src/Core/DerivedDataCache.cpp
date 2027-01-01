#include "Engivix/Core/DerivedDataCache.h"
#include "Engivix/Core/Log.h"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>

namespace Engivix {

    namespace {
        std::mutex s_CacheMutex;
        std::string s_CacheRoot = ".engivix_ddc";
        std::atomic<uint64_t> s_Hits{ 0 };
        std::atomic<uint64_t> s_Misses{ 0 };
        std::atomic<uint64_t> s_BytesRead{ 0 };
        std::atomic<uint64_t> s_BytesWritten{ 0 };

        std::string FormatHashHex(uint64_t hash) {
            std::ostringstream oss;
            oss << std::hex << std::setfill('0') << std::setw(16) << hash;
            return oss.str();
        }

        std::filesystem::path BuildEntryPath(const std::string& bucket, uint64_t contentHash) {
            const std::string hex = FormatHashHex(contentHash);
            // Shard into 2-char hex prefix folders to avoid huge flat directories.
            std::lock_guard<std::mutex> lock(s_CacheMutex);
            return std::filesystem::path(s_CacheRoot) / bucket / hex.substr(0, 2) / (hex + ".ddc");
        }
    }

    void DerivedDataCache::SetCacheDirectory(const std::string& dirPath) {
        std::lock_guard<std::mutex> lock(s_CacheMutex);
        s_CacheRoot = dirPath.empty() ? ".engivix_ddc" : dirPath;
    }

    std::string DerivedDataCache::GetCacheDirectory() {
        std::lock_guard<std::mutex> lock(s_CacheMutex);
        return s_CacheRoot;
    }

    uint64_t DerivedDataCache::ComputeHash(const void* data, size_t size, uint64_t seed) {
        constexpr uint64_t kPrime = 1099511628211ULL;
        uint64_t h = seed;
        const auto* bytes = static_cast<const uint8_t*>(data);
        if (bytes) {
            for (size_t i = 0; i < size; ++i) {
                h ^= static_cast<uint64_t>(bytes[i]);
                h *= kPrime;
            }
        }
        return h;
    }

    uint64_t DerivedDataCache::ComputeStringHash(const std::string& str, uint64_t seed) {
        return ComputeHash(str.data(), str.size(), seed);
    }

    uint64_t DerivedDataCache::ComputeFileHash(const std::string& filePath, uint64_t seed) {
        std::ifstream file(filePath, std::ios::binary);
        if (!file.is_open()) {
            return 0;
        }
        uint64_t h = seed;
        char buffer[16384];
        while (file.read(buffer, sizeof(buffer)) || file.gcount() > 0) {
            h = ComputeHash(buffer, static_cast<size_t>(file.gcount()), h);
        }
        return h;
    }

    bool DerivedDataCache::Contains(const std::string& bucket, uint64_t contentHash) {
        if (bucket.empty() || contentHash == 0) return false;
        std::error_code ec;
        return std::filesystem::exists(BuildEntryPath(bucket, contentHash), ec);
    }

    bool DerivedDataCache::Store(const std::string& bucket, uint64_t contentHash, const void* data, size_t size) {
        if (bucket.empty() || contentHash == 0 || (!data && size > 0)) return false;

        const std::filesystem::path targetPath = BuildEntryPath(bucket, contentHash);
        const std::filesystem::path parentDir = targetPath.parent_path();
        std::error_code ec;
        std::filesystem::create_directories(parentDir, ec);
        if (ec) {
            ENG_CORE_WARN("[DDC] Failed to create directory '{}': {}", parentDir.string(), ec.message());
            return false;
        }

        const std::filesystem::path tempPath = targetPath.string() + ".tmp";
        {
            std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
            if (!out.is_open()) return false;
            if (size > 0) {
                out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
            }
            if (!out.good()) {
                out.close();
                std::filesystem::remove(tempPath, ec);
                return false;
            }
        }

        std::filesystem::rename(tempPath, targetPath, ec);
        if (ec) {
            std::filesystem::remove(targetPath, ec);
            ec.clear();
            std::filesystem::rename(tempPath, targetPath, ec);
            if (ec) {
                std::filesystem::remove(tempPath, ec);
                return false;
            }
        }

        s_BytesWritten.fetch_add(static_cast<uint64_t>(size), std::memory_order_relaxed);
        return true;
    }

    bool DerivedDataCache::TryLoad(const std::string& bucket, uint64_t contentHash, std::vector<uint8_t>& outBytes) {
        outBytes.clear();
        if (bucket.empty() || contentHash == 0) {
            s_Misses.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        const std::filesystem::path targetPath = BuildEntryPath(bucket, contentHash);
        std::ifstream in(targetPath, std::ios::binary | std::ios::ate);
        if (!in.is_open()) {
            s_Misses.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        const std::streamsize fileSize = in.tellg();
        if (fileSize < 0) {
            s_Misses.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        in.seekg(0, std::ios::beg);
        outBytes.resize(static_cast<size_t>(fileSize));
        if (fileSize > 0 && !in.read(reinterpret_cast<char*>(outBytes.data()), fileSize)) {
            outBytes.clear();
            s_Misses.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        s_Hits.fetch_add(1, std::memory_order_relaxed);
        s_BytesRead.fetch_add(static_cast<uint64_t>(fileSize), std::memory_order_relaxed);
        return true;
    }

    uint64_t DerivedDataCache::ClearBucket(const std::string& bucket) {
        if (bucket.empty()) return 0;
        std::filesystem::path bucketPath;
        {
            std::lock_guard<std::mutex> lock(s_CacheMutex);
            bucketPath = std::filesystem::path(s_CacheRoot) / bucket;
        }
        std::error_code ec;
        if (!std::filesystem::exists(bucketPath, ec)) return 0;
        return static_cast<uint64_t>(std::filesystem::remove_all(bucketPath, ec));
    }

    DerivedDataCache::Stats DerivedDataCache::GetStats() {
        Stats s{};
        s.Hits = s_Hits.load(std::memory_order_relaxed);
        s.Misses = s_Misses.load(std::memory_order_relaxed);
        s.BytesRead = s_BytesRead.load(std::memory_order_relaxed);
        s.BytesWritten = s_BytesWritten.load(std::memory_order_relaxed);
        return s;
    }

    void DerivedDataCache::ResetStats() {
        s_Hits.store(0, std::memory_order_relaxed);
        s_Misses.store(0, std::memory_order_relaxed);
        s_BytesRead.store(0, std::memory_order_relaxed);
        s_BytesWritten.store(0, std::memory_order_relaxed);
    }

}
