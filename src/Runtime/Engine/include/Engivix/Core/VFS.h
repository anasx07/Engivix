#pragma once
#include "Engivix/Core.h"
#include <string>
#include <unordered_map>
#include <mutex>
#include <vector>
#include <memory>

namespace Engivix {

    struct PakEntry {
        std::string Path;
        uint64_t Offset = 0;
        uint64_t Size = 0;             // Uncompressed size (or v1 size)
        uint64_t CompressedSize = 0;   // Stored payload size in .pak (equals Size if v1 or uncompressed)
        uint32_t EntryIndex = 0;       // 0-based index for stream cipher context
        uint32_t Flags = 0;            // Compression and legacy obfuscation flags
        uint32_t Crc32 = 0;
        uint32_t Version = 1;
        uint32_t ArchiveSalt = 0;
    };

    class ENG_VFS_API VFS {
    public:
        static void Init();
        static void Mount(const std::string& virtualPath, const std::string& physicalPath);
        static void MountPak(const std::string& virtualPath, const std::string& pakFilePath);
        static void Unmount(const std::string& virtualPath);

        // Obfuscation is reversible and only deters casual inspection; it is not encryption.
        static bool BuildPak(
            const std::string& inputDir,
            const std::string& outputPakPath,
            bool compress = true,
            bool obfuscate = true
        );
        static bool IsPakMounted(const std::string& virtualPath);
        static std::vector<std::string> ListFiles(const std::string& virtualDir, const std::string& extensionFilter = "");

        static void SetActiveProjectRoot(const std::string& projectRoot);
        static std::string GetActiveProjectRoot();

        // Returns empty string if not found, otherwise physical path.
        static std::string Resolve(const std::string& path);

        // Converts an absolute or project-rooted physical path into a canonical VFS-relative path
        // (e.g. "content/..." or "enginecontent/...") when it maps to a mounted VFS root.
        static std::string ToVirtualPath(const std::string& path);
        
        // Checks if a file exists, works for physical files, virtual mounts, and pak files.
        static bool Exists(const std::string& path);

        // Reads file into a byte array, works for physical files and pak files.
        static std::vector<uint8_t> ReadFile(const std::string& path);

        using AsyncFileCallback = std::function<void(std::vector<uint8_t>&&)>;
        static void ReadFileAsync(const std::string& path, AsyncFileCallback callback);
        
    private:
        struct PakFileReader;
        static std::unordered_map<std::string, std::string> s_Mounts;
        static std::unordered_map<std::string, std::string> s_PakMounts; // Virtual Path -> Pak File Path
        static std::unordered_map<std::string, std::unordered_map<std::string, PakEntry>> s_PakEntries; // Pak File Path -> (lowerRelPath -> PakEntry)
        static std::unordered_map<std::string, std::shared_ptr<PakFileReader>> s_PakReaders;
        static std::string s_ActiveProjectRoot;
        static std::mutex s_Mutex;
    };
}
