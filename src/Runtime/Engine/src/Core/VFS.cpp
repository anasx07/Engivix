#include "Engivix/Core/VFS.h"
#include "Engivix/Core/EpakFormat.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/TaskScheduler.h"
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <cstring>

namespace Engivix {

    struct VFS::PakFileReader {
        std::ifstream Stream;
        std::mutex ReadMutex;
    };

    namespace {
        struct PakHeaderV1Disk {
            char Magic[4];
            uint32_t Version;
            uint32_t FileCount;
        };

        struct PakEntryV1Disk {
            char Path[256];
            uint64_t Offset;
            uint64_t Size;
        };

        std::string NormalizeSlashes(std::string s) {
            std::replace(s.begin(), s.end(), '\\', '/');
            while (s.size() >= 2 && s[0] == '.' && s[1] == '/') {
                s.erase(0, 2);
            }
            return s;
        }

        std::string ToLowerCopy(std::string s) {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return s;
        }

        std::string StripActiveProjectRootIfPresent(const std::string& rawPath, const std::string& activeProjectRoot) {
            std::string clean = NormalizeSlashes(rawPath);
            if (activeProjectRoot.empty()) return clean;

            std::string rootClean = NormalizeSlashes(activeProjectRoot);
            while (rootClean.size() > 1 && rootClean.back() == '/') {
                rootClean.pop_back();
            }

            std::string cleanLower = ToLowerCopy(clean);
            std::string rootLower = ToLowerCopy(rootClean);
            if (cleanLower.size() > rootLower.size() + 1 &&
                cleanLower.compare(0, rootLower.size(), rootLower) == 0 &&
                cleanLower[rootLower.size()] == '/') {
                return clean.substr(rootLower.size() + 1);
            }
            return clean;
        }
    }

    static bool IsPathWithin(const std::filesystem::path& path, const std::filesystem::path& base) {
        if (base.empty()) return false;
        std::error_code ec;
        auto normalPath = std::filesystem::absolute(path, ec).lexically_normal();
        if (ec) return false;
        auto normalBase = std::filesystem::absolute(base, ec).lexically_normal();
        if (ec) return false;

        auto itPath = normalPath.begin();
        auto itBase = normalBase.begin();

        while (itBase != normalBase.end()) {
            if (itBase->string() == "." && std::next(itBase) == normalBase.end()) {
                break;
            }
            if (itPath == normalPath.end()) {
                return false;
            }
#if defined(_WIN32)
            std::string pComp = ToLowerCopy(itPath->string());
            std::string bComp = ToLowerCopy(itBase->string());
            if (pComp != bComp) {
                return false;
            }
#else
            if (*itPath != *itBase) {
                return false;
            }
#endif
            ++itPath;
            ++itBase;
        }
        return true;
    }
    
    std::unordered_map<std::string, std::string> VFS::s_Mounts;
    std::unordered_map<std::string, std::string> VFS::s_PakMounts;
    std::unordered_map<std::string, std::unordered_map<std::string, PakEntry>> VFS::s_PakEntries;
    std::unordered_map<std::string, std::shared_ptr<VFS::PakFileReader>> VFS::s_PakReaders;
    std::string VFS::s_ActiveProjectRoot;
    std::mutex VFS::s_Mutex;

    void VFS::Init() {
        std::lock_guard<std::mutex> lock(s_Mutex);
        s_ActiveProjectRoot.clear();
    }

    void VFS::SetActiveProjectRoot(const std::string& projectRoot) {
        std::lock_guard<std::mutex> lock(s_Mutex);
        if (projectRoot.empty()) {
            s_ActiveProjectRoot.clear();
            return;
        }
        std::error_code ec;
        s_ActiveProjectRoot = std::filesystem::absolute(projectRoot, ec).lexically_normal().string();
        while (s_ActiveProjectRoot.length() > 1 && (s_ActiveProjectRoot.back() == '/' || s_ActiveProjectRoot.back() == '\\')) {
            s_ActiveProjectRoot.pop_back();
        }
    }

    std::string VFS::GetActiveProjectRoot() {
        std::lock_guard<std::mutex> lock(s_Mutex);
        return s_ActiveProjectRoot;
    }

    void VFS::Mount(const std::string& virtualPath, const std::string& physicalPath) {
        std::lock_guard<std::mutex> lock(s_Mutex);
        std::string cleanPhysical = physicalPath;
        while (cleanPhysical.length() > 1 && (cleanPhysical.back() == '/' || cleanPhysical.back() == '\\')) {
            cleanPhysical.pop_back();
        }
        s_Mounts[virtualPath] = cleanPhysical;
    }

    bool VFS::BuildPak(
        const std::string& inputDir,
        const std::string& outputPakPath,
        bool compress,
        bool obfuscate
    ) {
        auto res = BuildEpakV2Archive(inputDir, outputPakPath, compress, obfuscate);
        if (!res.Success) {
            ENG_CORE_ERROR("VFS::BuildPak failed for '{}' -> '{}': {}", inputDir, outputPakPath, res.ErrorMessage);
            return false;
        }
        ENG_CORE_INFO("VFS: Built EPAK v2 archive '{}' with {} files ({} -> {} bytes).",
            outputPakPath, res.FileCount, res.RawBytes, res.PackedBytes);
        return true;
    }

    void VFS::MountPak(const std::string& virtualPath, const std::string& pakFilePath) {
        std::lock_guard<std::mutex> lock(s_Mutex);

        auto reader = std::make_shared<PakFileReader>();
        std::ifstream& in = reader->Stream;
        in.open(pakFilePath, std::ios::binary);
        if (!in) {
            ENG_CORE_ERROR("VFS: Failed to open pak file {0}", pakFilePath);
            return;
        }

        PakHeaderV1Disk headerV1{};
        in.read(reinterpret_cast<char*>(&headerV1), sizeof(PakHeaderV1Disk));
        if (!in || headerV1.Magic[0] != 'E' || headerV1.Magic[1] != 'P' || headerV1.Magic[2] != 'A' || headerV1.Magic[3] != 'K') {
            ENG_CORE_ERROR("VFS: Invalid pak file signature {0}", pakFilePath);
            return;
        }

        constexpr uint32_t kMaxPakFiles = 1'000'000u;
        constexpr uint64_t kMaxTocBytes = 256ULL * 1024ULL * 1024ULL;
        if (headerV1.FileCount > kMaxPakFiles) {
            ENG_CORE_ERROR("VFS: Pak file count {0} exceeds safety limit in {1}", headerV1.FileCount, pakFilePath);
            return;
        }

        std::unordered_map<std::string, PakEntry> pakMap;
        pakMap.reserve(headerV1.FileCount);

        if (headerV1.Version == EPAK_VERSION_V1) {
            std::vector<PakEntryV1Disk> diskEntries(headerV1.FileCount);
            if (headerV1.FileCount > 0) {
                in.read(reinterpret_cast<char*>(diskEntries.data()), static_cast<std::streamsize>(sizeof(PakEntryV1Disk) * static_cast<size_t>(headerV1.FileCount)));
                if (!in) {
                    ENG_CORE_ERROR("VFS: Truncated EPAK v1 entry table in {0}", pakFilePath);
                    return;
                }
            }
            for (uint32_t i = 0; i < headerV1.FileCount; ++i) {
                PakEntry entry{};
                const char* pathBegin = diskEntries[i].Path;
                const char* pathEnd = std::find(pathBegin, pathBegin + sizeof(diskEntries[i].Path), '\0');
                entry.Path.assign(pathBegin, pathEnd);
                entry.Offset = diskEntries[i].Offset;
                entry.Size = diskEntries[i].Size;
                entry.CompressedSize = diskEntries[i].Size;
                entry.EntryIndex = i;
                entry.Version = EPAK_VERSION_V1;

                std::string key = ToLowerCopy(NormalizeSlashes(entry.Path));
                pakMap[std::move(key)] = entry;
            }
        } else if (headerV1.Version == EPAK_VERSION_V2) {
            PakHeaderV2 headerV2{};
            in.seekg(0, std::ios::beg);
            in.read(reinterpret_cast<char*>(&headerV2), sizeof(PakHeaderV2));
            if (!in) {
                ENG_CORE_ERROR("VFS: Truncated EPAK v2 header in {0}", pakFilePath);
                return;
            }

            if (headerV2.FileCount > kMaxPakFiles || headerV2.TocCompressedSize > kMaxTocBytes || headerV2.TocUncompressedSize > kMaxTocBytes) {
                ENG_CORE_ERROR("VFS: EPAK v2 TOC/file count exceeds safety limits in {0}", pakFilePath);
                return;
            }
            std::vector<uint8_t> tocBuf(static_cast<size_t>(headerV2.TocCompressedSize));
            if (headerV2.TocCompressedSize > 0) {
                in.seekg(static_cast<std::streamoff>(headerV2.TocOffset), std::ios::beg);
                in.read(reinterpret_cast<char*>(tocBuf.data()), static_cast<std::streamsize>(headerV2.TocCompressedSize));
                if (!in) {
                    ENG_CORE_ERROR("VFS: Failed reading EPAK v2 TOC from {0}", pakFilePath);
                    return;
                }
            }

            if ((headerV2.Flags & EPAK_FLAG_PROTECTED) != 0) {
                static constexpr uint64_t kTocContextId = 0x544F4332ULL; // "TOC2"
                EpakDetail::EpakObfuscateBuffer(tocBuf.data(), tocBuf.size(), headerV2.ArchiveSalt, kTocContextId);
            }

            std::vector<uint8_t> rawToc;
            const bool tocCompressed = (headerV2.Flags & (1u << 2)) != 0;
            if (tocCompressed) {
                if (!EpakDetail::DecompressZlib(tocBuf.data(), tocBuf.size(), static_cast<size_t>(headerV2.TocUncompressedSize), rawToc)) {
                    ENG_CORE_ERROR("VFS: Failed decompressing EPAK v2 TOC from {0}", pakFilePath);
                    return;
                }
            } else {
                rawToc = std::move(tocBuf);
            }

            if (EpakDetail::ComputeCrc32(rawToc.data(), rawToc.size()) != headerV2.TocCrc32) {
                ENG_CORE_ERROR("VFS: EPAK v2 TOC CRC mismatch in {0}", pakFilePath);
                return;
            }

            size_t cursor = 0;
            for (uint32_t i = 0; i < headerV2.FileCount; ++i) {
                uint32_t pathLen = 0;
                if (!EpakDetail::ReadUInt32(rawToc.data(), rawToc.size(), cursor, pathLen) || cursor + pathLen > rawToc.size()) {
                    ENG_CORE_ERROR("VFS: Corrupt TOC entry path in {0}", pakFilePath);
                    return;
                }
                std::string relPath(reinterpret_cast<const char*>(rawToc.data() + cursor), pathLen);
                cursor += pathLen;

                PakEntry entry{};
                entry.Path = relPath;
                entry.EntryIndex = i;
                entry.Version = EPAK_VERSION_V2;
                entry.ArchiveSalt = headerV2.ArchiveSalt;

                if (!EpakDetail::ReadUInt64(rawToc.data(), rawToc.size(), cursor, entry.Offset) ||
                    !EpakDetail::ReadUInt64(rawToc.data(), rawToc.size(), cursor, entry.CompressedSize) ||
                    !EpakDetail::ReadUInt64(rawToc.data(), rawToc.size(), cursor, entry.Size) ||
                    !EpakDetail::ReadUInt32(rawToc.data(), rawToc.size(), cursor, entry.Flags) ||
                    !EpakDetail::ReadUInt32(rawToc.data(), rawToc.size(), cursor, entry.Crc32)) {
                    ENG_CORE_ERROR("VFS: Truncated TOC entry metadata in {0}", pakFilePath);
                    return;
                }

                std::string key = ToLowerCopy(NormalizeSlashes(relPath));
                pakMap[std::move(key)] = entry;
            }
        } else {
            ENG_CORE_ERROR("VFS: Unsupported pak version {0} in {1}", headerV1.Version, pakFilePath);
            return;
        }

        if (auto mountedIt = s_PakMounts.find(virtualPath);
            mountedIt != s_PakMounts.end() && mountedIt->second != pakFilePath) {
            const std::string previousPakPath = mountedIt->second;
            const bool previousPakStillMounted = std::any_of(s_PakMounts.begin(), s_PakMounts.end(),
                [&virtualPath, &previousPakPath](const auto& mount) {
                    return mount.first != virtualPath && mount.second == previousPakPath;
                });
            if (!previousPakStillMounted) {
                s_PakEntries.erase(previousPakPath);
                s_PakReaders.erase(previousPakPath);
            }
        }

        s_PakEntries[pakFilePath] = std::move(pakMap);
        s_PakReaders[pakFilePath] = std::move(reader);
        s_PakMounts[virtualPath] = pakFilePath;

        ENG_CORE_INFO("VFS: Mounted Pak {0} (v{1}) to {2} ({3} files)", pakFilePath, headerV1.Version, virtualPath, headerV1.FileCount);
    }

    bool VFS::IsPakMounted(const std::string& virtualPath) {
        std::lock_guard<std::mutex> lock(s_Mutex);
        std::string normTarget = ToLowerCopy(NormalizeSlashes(virtualPath));
        for (const auto& [vpath, pak] : s_PakMounts) {
            if (ToLowerCopy(NormalizeSlashes(vpath)) == normTarget) {
                return true;
            }
        }
        return false;
    }

    std::vector<std::string> VFS::ListFiles(const std::string& virtualDir, const std::string& extensionFilter) {
        std::vector<std::string> results;
        std::string lowerExt = ToLowerCopy(extensionFilter);

        std::lock_guard<std::mutex> lock(s_Mutex);
        std::string cleanDir = StripActiveProjectRootIfPresent(virtualDir, s_ActiveProjectRoot);
        while (!cleanDir.empty() && cleanDir.back() == '/') cleanDir.pop_back();
        std::string lowerDir = ToLowerCopy(cleanDir);

        auto matchesExt = [&](const std::string& rel) {
            if (lowerExt.empty()) return true;
            return rel.size() >= lowerExt.size() &&
                   ToLowerCopy(rel.substr(rel.size() - lowerExt.size())) == lowerExt;
        };

        // 1. Check matching pak mounts
        for (const auto& [vpath, pakPath] : s_PakMounts) {
            std::string vNorm = NormalizeSlashes(vpath);
            std::string vLower = ToLowerCopy(vNorm);
            if (lowerDir == vLower || (lowerDir.size() > vLower.size() && lowerDir.compare(0, vLower.size(), vLower) == 0 && lowerDir[vLower.size()] == '/')) {
                std::string subPrefix = (lowerDir.size() > vLower.size()) ? lowerDir.substr(vLower.size() + 1) : "";
                auto it = s_PakEntries.find(pakPath);
                if (it != s_PakEntries.end()) {
                    for (const auto& [keyLower, entry] : it->second) {
                        if (!subPrefix.empty() &&
                            keyLower.compare(0, subPrefix.size(), subPrefix) != 0) {
                            continue;
                        }
                        if (!subPrefix.empty() && keyLower.size() > subPrefix.size() && keyLower[subPrefix.size()] != '/') {
                            continue;
                        }
                        if (matchesExt(entry.Path)) {
                            results.push_back(vNorm + "/" + std::string(entry.Path));
                        }
                    }
                }
            }
        }
        if (!results.empty()) {
            std::sort(results.begin(), results.end());
            results.erase(std::unique(results.begin(), results.end()), results.end());
            return results;
        }

        // 2. Fallback to physical mounts
        std::error_code ec;
        for (const auto& [vpath, ppath] : s_Mounts) {
            std::string vNorm = NormalizeSlashes(vpath);
            std::string vLower = ToLowerCopy(vNorm);
            if (lowerDir == vLower || (lowerDir.size() > vLower.size() && lowerDir.compare(0, vLower.size(), vLower) == 0 && lowerDir[vLower.size()] == '/')) {
                std::string subPrefix = (cleanDir.size() > vNorm.size()) ? cleanDir.substr(vNorm.size() + 1) : "";
                std::filesystem::path physBase = subPrefix.empty() ? std::filesystem::path(ppath) : (std::filesystem::path(ppath) / subPrefix);
                if (std::filesystem::exists(physBase, ec)) {
                    for (const auto& e : std::filesystem::recursive_directory_iterator(physBase, ec)) {
                        if (ec) break;
                        if (e.is_regular_file(ec)) {
                            std::string rel = std::filesystem::relative(e.path(), ppath, ec).generic_string();
                            if (!ec && matchesExt(rel)) {
                                results.push_back(vNorm + "/" + rel);
                            }
                        }
                    }
                }
            }
        }
        std::sort(results.begin(), results.end());
        results.erase(std::unique(results.begin(), results.end()), results.end());
        return results;
    }

    void VFS::Unmount(const std::string& virtualPath) {
        std::lock_guard<std::mutex> lock(s_Mutex);
        s_Mounts.erase(virtualPath);
        auto it = s_PakMounts.find(virtualPath);
        if (it != s_PakMounts.end()) {
            std::string pakPath = it->second;
            s_PakMounts.erase(it);
            bool inUse = false;
            for (const auto& [v, p] : s_PakMounts) {
                if (p == pakPath) {
                    inUse = true;
                    break;
                }
            }
            if (!inUse) {
                s_PakEntries.erase(pakPath);
                s_PakReaders.erase(pakPath);
            }
        }
    }

    static bool MatchesMount(const std::string& path, const std::string& vpath) {
        if (path.length() < vpath.length()) return false;
        for (size_t i = 0; i < vpath.length(); ++i) {
            if (std::tolower((unsigned char)path[i]) != std::tolower((unsigned char)vpath[i]))
                return false;
        }
        if (path.length() == vpath.length()) return true;
        if (vpath.empty()) return true;
        if (vpath.back() == '/' || vpath.back() == '\\') return true;
        char next = path[vpath.length()];
        return next == '/' || next == '\\';
    }

    static std::string GetSubPath(const std::string& path, const std::string& vpath) {
        std::string rel = path.substr(vpath.length());
        if (!rel.empty() && (rel.front() == '/' || rel.front() == '\\')) {
            rel = rel.substr(1);
        }
        return rel;
    }

    static std::filesystem::path GetProjectRoot() {
        std::error_code ec;
        std::filesystem::path current = std::filesystem::current_path(ec);
        std::filesystem::path fallbackRoot;
        std::filesystem::path candidateRoot = current;
        for (int i = 0; i < 5; ++i) {
            if (std::filesystem::exists(candidateRoot / "CMakeLists.txt", ec)) {
                return std::filesystem::absolute(candidateRoot).lexically_normal();
            }
            if (fallbackRoot.empty() &&
                (std::filesystem::exists(candidateRoot / "EngineContent", ec) ||
                 std::filesystem::exists(candidateRoot / "src", ec))) {
                fallbackRoot = std::filesystem::absolute(candidateRoot).lexically_normal();
            }
            if (!candidateRoot.has_parent_path() || candidateRoot == candidateRoot.parent_path()) {
                break;
            }
            candidateRoot = candidateRoot.parent_path();
        }
        return fallbackRoot.empty()
            ? std::filesystem::absolute(current).lexically_normal()
            : fallbackRoot;
    }

    static bool IsSandboxedPath(const std::filesystem::path& path, const std::vector<std::string>& allowedRoots = {}, const std::string& activeProjectRoot = "") {
        std::error_code ec;
        auto normalPath = std::filesystem::absolute(path, ec).lexically_normal();
        if (ec) return false;

        // 0. Check against Active Project Root
        if (!activeProjectRoot.empty() && IsPathWithin(normalPath, activeProjectRoot)) {
            return true;
        }

        // 1. Check against Project Root
        auto projectRoot = GetProjectRoot();
        if (IsPathWithin(normalPath, projectRoot)) {
            return true;
        }

        // 2. Check against Current Working Directory
        auto cwd = std::filesystem::absolute(std::filesystem::current_path(ec), ec).lexically_normal();
        if (!ec && IsPathWithin(normalPath, cwd)) {
            return true;
        }

        // 3. Check against explicit allowed roots (mounted directories)
        for (const auto& root : allowedRoots) {
            if (!root.empty() && IsPathWithin(normalPath, root)) {
                return true;
            }
        }

        return false;
    }

    static std::string FindFallbackPath(const std::string& path, const std::vector<std::string>& allowedRoots = {}, const std::string& activeProjectRoot = "") {
        if (path.empty()) {
            return "";
        }

        std::filesystem::path inputPath(path);
        std::error_code ec;

        // 1. Direct path check (must be within sandbox)
        if (std::filesystem::exists(inputPath, ec)) {
            if (!IsSandboxedPath(inputPath, allowedRoots, activeProjectRoot)) {
                ENG_CORE_ERROR("VFS: Path traversal attempt blocked in fallback: {0}", path);
                return "";
            }
            return inputPath.lexically_normal().string();
        }

        // 2. Active project search candidates
        if (!activeProjectRoot.empty()) {
            std::filesystem::path projCandidates[] = {
                std::filesystem::path(activeProjectRoot) / inputPath,
                std::filesystem::path(activeProjectRoot) / "Content" / inputPath
            };

            for (const auto& cand : projCandidates) {
                if (std::filesystem::exists(cand, ec)) {
                    auto norm = cand.lexically_normal();
                    if (!IsSandboxedPath(norm, allowedRoots, activeProjectRoot)) {
                        ENG_CORE_ERROR("VFS: Path traversal attempt blocked in project candidate: {0}", path);
                        return "";
                    }
                    return norm.string();
                }
            }
        }

        // 3. Search upward through candidate paths within project hierarchy
        std::filesystem::path current = std::filesystem::current_path(ec);
        for (int i = 0; i < 5; ++i) {
            std::filesystem::path candidates[] = {
                current / inputPath,
                current / "src" / "Engine" / inputPath,
                current / "EngineContent" / inputPath,
                current / "build" / "bin" / "Debug" / inputPath,
                current / "build" / "bin" / "Release" / inputPath
            };

            for (const auto& cand : candidates) {
                if (std::filesystem::exists(cand, ec)) {
                    auto norm = cand.lexically_normal();
                    if (!IsSandboxedPath(norm, allowedRoots, activeProjectRoot)) {
                        ENG_CORE_ERROR("VFS: Path traversal attempt blocked in fallback candidate: {0}", path);
                        return "";
                    }
                    return norm.string();
                }
            }

            if (!current.has_parent_path() || current == current.parent_path()) {
                break;
            }
            current = current.parent_path();
        }

        // 4. Fallback path containment check before returning
        std::filesystem::path fallback = inputPath.is_absolute()
            ? inputPath.lexically_normal()
            : (std::filesystem::current_path(ec) / inputPath).lexically_normal();

        if (!IsSandboxedPath(fallback, allowedRoots, activeProjectRoot)) {
            ENG_CORE_ERROR("VFS: Path traversal attempt blocked in fallback: {0}", path);
            return "";
        }

        return inputPath.string();
    }

    std::string VFS::Resolve(const std::string& path) {
        std::vector<std::string> physicalRoots;
        std::string activeProject;
        {
            std::lock_guard<std::mutex> lock(s_Mutex);
            activeProject = s_ActiveProjectRoot;
            if (!activeProject.empty()) {
                physicalRoots.push_back(activeProject);
            }

            std::string pakLookupPath = StripActiveProjectRootIfPresent(path, activeProject);
            for (const auto& [vpath, pakPath] : s_PakMounts) {
                if (MatchesMount(pakLookupPath, vpath)) {
                    std::string relPath = ToLowerCopy(NormalizeSlashes(GetSubPath(pakLookupPath, vpath)));
                    auto it = s_PakEntries.find(pakPath);
                    if (it != s_PakEntries.end() && it->second.find(relPath) != it->second.end()) {
                        // Asset is stored inside a mounted .pak archive (no physical disk path).
                        return "";
                    }
                }
            }

            for (const auto& [vpath, ppath] : s_Mounts) {
                if (MatchesMount(pakLookupPath, vpath)) {
                    std::string rel = GetSubPath(pakLookupPath, vpath);
                    std::string physical = (std::filesystem::path(ppath) / rel).string();
                    if (!IsPathWithin(physical, ppath)) {
                        ENG_CORE_ERROR("VFS: Path traversal attempt blocked: {0}", path);
                        return "";
                    }
                    return std::filesystem::path(physical).string();
                }
            }

            // Compatibility alias: legacy/serialized "project_content/..." paths map to "content/..."
            // when no explicit "project_content" mount is registered.
            const std::string lowerLookup = ToLowerCopy(NormalizeSlashes(pakLookupPath));
            if (lowerLookup.rfind("project_content/", 0) == 0 && !activeProject.empty()) {
                const std::string rel = std::string("Content/") + pakLookupPath.substr(16);
                std::string physical = (std::filesystem::path(activeProject) / rel).lexically_normal().string();
                if (IsPathWithin(physical, activeProject)) {
                    return physical;
                }
            }
            physicalRoots.reserve(physicalRoots.size() + s_Mounts.size() + s_PakMounts.size());
            for (const auto& [v, p] : s_Mounts) {
                physicalRoots.push_back(p);
            }
            for (const auto& [v, pak] : s_PakMounts) {
                physicalRoots.push_back(std::filesystem::path(pak).parent_path().string());
            }
        }
        return FindFallbackPath(path, physicalRoots, activeProject);
    }

    std::string VFS::ToVirtualPath(const std::string& path) {
        if (path.empty()) return "";

        std::string clean = NormalizeSlashes(std::filesystem::path(path).lexically_normal().string());
        std::string cleanLower = ToLowerCopy(clean);

        // Normalize legacy "project_content/..." prefix directly to canonical "content/..."
        if (cleanLower.rfind("project_content/", 0) == 0) {
            return std::string("content/") + ToLowerCopy(clean.substr(16));
        }
        if (cleanLower == "project_content") {
            return "content";
        }

        std::lock_guard<std::mutex> lock(s_Mutex);

        // 1. Match longest mounted physical root -> virtual mount prefix
        size_t bestLen = 0;
        std::string bestResult;
        for (const auto& [vpath, ppath] : s_Mounts) {
            if (ppath.empty()) continue;
            // Never emit the legacy "project_content" alias as a canonical virtual path
            if (ToLowerCopy(NormalizeSlashes(vpath)) == "project_content") continue;
            std::string pClean = NormalizeSlashes(std::filesystem::path(ppath).lexically_normal().string());
            while (pClean.size() > 1 && pClean.back() == '/') pClean.pop_back();
            std::string pLower = ToLowerCopy(pClean);

            if (cleanLower == pLower) {
                if (pLower.size() > bestLen) {
                    bestLen = pLower.size();
                    bestResult = ToLowerCopy(NormalizeSlashes(vpath));
                }
            } else if (cleanLower.size() > pLower.size() + 1 &&
                       cleanLower.compare(0, pLower.size(), pLower) == 0 &&
                       cleanLower[pLower.size()] == '/') {
                if (pLower.size() > bestLen) {
                    bestLen = pLower.size();
                    std::string vNorm = ToLowerCopy(NormalizeSlashes(vpath));
                    while (vNorm.size() > 1 && vNorm.back() == '/') vNorm.pop_back();
                    std::string rel = clean.substr(pLower.size() + 1);
                    bestResult = vNorm + "/" + ToLowerCopy(rel);
                }
            }
        }
        if (!bestResult.empty()) {
            return bestResult;
        }

        // 2. Strip active project root if present (e.g. "<ProjectRoot>/Content/..." -> "content/...")
        if (!s_ActiveProjectRoot.empty()) {
            std::string stripped = StripActiveProjectRootIfPresent(clean, s_ActiveProjectRoot);
            if (stripped != clean) {
                return ToLowerCopy(stripped);
            }
        }

        // 3. Rebase stale absolute build-dir paths for EngineContent / Content
        for (const char* marker : { "/enginecontent/", "/content/", "/assets/" }) {
            size_t pos = cleanLower.find(marker);
            if (pos != std::string::npos) {
                return cleanLower.substr(pos + 1);
            }
        }

        return cleanLower;
    }

    bool VFS::Exists(const std::string& path) {
        if (path.empty()) return false;

        std::vector<std::string> physicalRoots;
        std::string activeProject;
        {
            std::lock_guard<std::mutex> lock(s_Mutex);
            activeProject = s_ActiveProjectRoot;
            if (!activeProject.empty()) {
                physicalRoots.push_back(activeProject);
            }

            std::string pakLookupPath = StripActiveProjectRootIfPresent(path, activeProject);

            // 1. Check Pak Mounts First (longest matching prefix wins)
            size_t bestLen = 0;
            bool foundPak = false;
            for (const auto& [vpath, pakPath] : s_PakMounts) {
                if (MatchesMount(pakLookupPath, vpath)) {
                    std::string relPath = ToLowerCopy(NormalizeSlashes(GetSubPath(pakLookupPath, vpath)));
                    auto it = s_PakEntries.find(pakPath);
                    if (it != s_PakEntries.end() && it->second.find(relPath) != it->second.end()) {
                        if (vpath.size() >= bestLen) {
                            bestLen = vpath.size();
                            foundPak = true;
                        }
                    }
                }
            }
            if (foundPak) {
                return true;
            }

            // 2. Physical mounts
            for (const auto& [vpath, ppath] : s_Mounts) {
                if (MatchesMount(pakLookupPath, vpath)) {
                    std::string rel = GetSubPath(pakLookupPath, vpath);
                    std::string physical = (std::filesystem::path(ppath) / rel).string();
                    std::error_code ec;
                    if (std::filesystem::exists(physical, ec) && !std::filesystem::is_directory(physical, ec)) {
                        return true;
                    }
                }
            }

            physicalRoots.reserve(physicalRoots.size() + s_Mounts.size() + s_PakMounts.size());
            for (const auto& [v, p] : s_Mounts) {
                physicalRoots.push_back(p);
            }
            for (const auto& [v, pak] : s_PakMounts) {
                physicalRoots.push_back(std::filesystem::path(pak).parent_path().string());
            }
        }

        // 3. Direct or Fallback path
        std::error_code ec;
        if (std::filesystem::exists(path, ec) && !std::filesystem::is_directory(path, ec)) {
            if (IsSandboxedPath(path, physicalRoots, activeProject)) {
                return true;
            }
        }

        std::string fallback = FindFallbackPath(path, physicalRoots, activeProject);
        if (fallback.empty()) {
            return false;
        }
        return std::filesystem::exists(fallback, ec) && !std::filesystem::is_directory(fallback, ec);
    }

    std::vector<uint8_t> VFS::ReadFile(const std::string& path) {
        bool foundPak = false;
        std::string pakPathToRead;
        PakEntry pakEntry{};
        std::shared_ptr<PakFileReader> pakReader;

        std::string physicalPathToRead;
        bool foundPhysical = false;
        std::vector<std::string> physicalRoots;
        std::string activeProject;

        {
            std::lock_guard<std::mutex> lock(s_Mutex);
            activeProject = s_ActiveProjectRoot;
            if (!activeProject.empty()) {
                physicalRoots.push_back(activeProject);
            }

            std::string pakLookupPath = StripActiveProjectRootIfPresent(path, activeProject);

            // 1. Check Pak Mounts First (longest matching virtual mount wins)
            size_t bestLen = 0;
            for (const auto& [vpath, pakPath] : s_PakMounts) {
                if (MatchesMount(pakLookupPath, vpath)) {
                    std::string relPath = ToLowerCopy(NormalizeSlashes(GetSubPath(pakLookupPath, vpath)));
                    auto it = s_PakEntries.find(pakPath);
                    if (it != s_PakEntries.end()) {
                        auto entryIt = it->second.find(relPath);
                        if (entryIt != it->second.end() && vpath.size() >= bestLen) {
                            bestLen = vpath.size();
                            pakPathToRead = pakPath;
                            pakEntry = entryIt->second;
                            if (auto readerIt = s_PakReaders.find(pakPath); readerIt != s_PakReaders.end()) {
                                pakReader = readerIt->second;
                            }
                            foundPak = true;
                        }
                    }
                }
            }

            if (!foundPak) {
                // 2. Fallback to physical mounts
                for (const auto& [vpath, ppath] : s_Mounts) {
                    if (MatchesMount(pakLookupPath, vpath)) {
                        std::string rel = GetSubPath(pakLookupPath, vpath);
                        std::string physical = (std::filesystem::path(ppath) / rel).string();
                        if (!IsPathWithin(physical, ppath)) {
                            ENG_CORE_ERROR("VFS: Path traversal attempt blocked in ReadFile: {0}", path);
                            return {};
                        }
                        physicalPathToRead = std::filesystem::path(physical).string();
                        foundPhysical = true;
                        break;
                    }
                }
            }

            if (!foundPak && !foundPhysical) {
                physicalRoots.reserve(physicalRoots.size() + s_Mounts.size() + s_PakMounts.size());
                for (const auto& [v, p] : s_Mounts) {
                    physicalRoots.push_back(p);
                }
                for (const auto& [v, pak] : s_PakMounts) {
                    physicalRoots.push_back(std::filesystem::path(pak).parent_path().string());
                }
            }
        }

        if (!foundPak && !foundPhysical) {
            std::string fallback = FindFallbackPath(path, physicalRoots, activeProject);
            if (fallback.empty()) {
                ENG_CORE_ERROR("VFS: Path traversal or unresolvable path blocked in ReadFile: {0}", path);
                return {};
            }
            physicalPathToRead = fallback;
        }

        if (foundPak) {
            if (!pakReader) {
                ENG_CORE_ERROR("VFS: Pak reader is unavailable for '{}'", pakPathToRead);
                return {};
            }
            std::lock_guard<std::mutex> readerLock(pakReader->ReadMutex);
            std::ifstream& in = pakReader->Stream;
            in.clear();
            if (in.is_open()) {
                if (pakEntry.Version == EPAK_VERSION_V1) {
                    std::vector<uint8_t> buffer(static_cast<size_t>(pakEntry.Size));
                    in.clear();
                    in.seekg(static_cast<std::streamoff>(pakEntry.Offset), std::ios::beg);
                    if (pakEntry.Size > 0) {
                        in.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(pakEntry.Size));
                    }
                    return buffer;
                }

                std::vector<uint8_t> stored(static_cast<size_t>(pakEntry.CompressedSize));
                in.clear();
                in.seekg(static_cast<std::streamoff>(pakEntry.Offset), std::ios::beg);
                if (pakEntry.CompressedSize > 0) {
                    in.read(reinterpret_cast<char*>(stored.data()), static_cast<std::streamsize>(pakEntry.CompressedSize));
                    if (!in) {
                        ENG_CORE_ERROR("VFS: Failed reading EPAK v2 entry '{}' from '{}'", path, pakPathToRead);
                        return {};
                    }
                }

                if ((pakEntry.Flags & EPAK_FLAG_PROTECTED) != 0) {
                    EpakDetail::EpakObfuscateBuffer(
                        stored.data(),
                        stored.size(),
                        pakEntry.ArchiveSalt,
                        static_cast<uint64_t>(pakEntry.EntryIndex) + 1
                    );
                }

                std::vector<uint8_t> outRaw;
                if ((pakEntry.Flags & EPAK_FLAG_COMPRESSED) != 0) {
                    if (!EpakDetail::DecompressZlib(stored.data(), stored.size(), static_cast<size_t>(pakEntry.Size), outRaw)) {
                        ENG_CORE_ERROR("VFS: zlib decompression failed for '{}' in '{}'", path, pakPathToRead);
                        return {};
                    }
                } else {
                    outRaw = std::move(stored);
                }

                if (EpakDetail::ComputeCrc32(outRaw.data(), outRaw.size()) != pakEntry.Crc32) {
                    ENG_CORE_ERROR("VFS: CRC32 verification failed for '{}' in '{}'", path, pakPathToRead);
                    return {};
                }
                return outRaw;
            }
        } else {
            std::ifstream in(physicalPathToRead, std::ios::binary | std::ios::ate);
            if (in) {
                auto streamPos = in.tellg();
                if (streamPos < 0) {
                    ENG_CORE_ERROR("VFS: Failed to determine file size for {0}", physicalPathToRead);
                    return {};
                }
                uint64_t size = static_cast<uint64_t>(streamPos);
                in.seekg(0, std::ios::beg);
                std::vector<uint8_t> buffer(size);
                if (size > 0) {
                    in.read(reinterpret_cast<char*>(buffer.data()), size);
                }
                return buffer;
            }
        }

        ENG_CORE_ERROR("VFS: Failed to read file {0}", path);
        return {};
    }

    void VFS::ReadFileAsync(const std::string& path, AsyncFileCallback callback) {
        if (!callback) return;
        TaskScheduler::Get().Enqueue([path, callback = std::move(callback)]() {
            std::vector<uint8_t> data = ReadFile(path);
            callback(std::move(data));
        });
    }
}
