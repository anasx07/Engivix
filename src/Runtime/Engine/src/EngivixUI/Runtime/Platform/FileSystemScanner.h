#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <cctype>

namespace Engivix::UI {

enum class EFileType {
    Unknown,
    Directory,
    File,
    Texture,
    Model,
    Audio,
    Script,
    Scene,
    Prefab,
    Blueprint,
    Material,
    Animation,
    Asset
};

struct FFileEntry {
    std::string Name;
    std::string Path;
    std::string Extension;
    size_t Size = 0;
    EFileType Type = EFileType::Unknown;
    bool IsDirectory = false;
    bool IsEmpty = true;
    bool IsDirty = false;
};

class FileSystemScanner {
public:
    static std::vector<FFileEntry> ScanDirectory(const std::string& path) {
        std::vector<FFileEntry> entries;
        
        try {
            // Handle empty path -> Current directory
            const std::string scanPath = path.empty() ? "." : path;
            std::error_code ec;
            if (!std::filesystem::exists(scanPath, ec) || ec || !std::filesystem::is_directory(scanPath, ec) || ec) {
                return entries;
            }

            for (const auto& entry : std::filesystem::directory_iterator(scanPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
                if (ec) break;
                FFileEntry fileEntry;
                fileEntry.Name = entry.path().filename().string();
                fileEntry.Path = entry.path().string();
                // Normalize path separators to forward slash for consistency in UI
                std::replace(fileEntry.Path.begin(), fileEntry.Path.end(), '\\', '/');
                
                std::error_code entryEc;
                fileEntry.IsDirectory = entry.is_directory(entryEc);
                if (entryEc) continue;

                if (!fileEntry.IsDirectory) {
                     fileEntry.Extension = entry.path().extension().string();
                     const auto fsize = entry.file_size(entryEc);
                     fileEntry.Size = entryEc ? 0u : static_cast<size_t>(fsize);
                     fileEntry.IsEmpty = (fileEntry.Size == 0);
                     
                     // Simple type detection based on extension
                     std::string ext = fileEntry.Extension;
                     std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) {
                         return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                     });
                         
                         if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".dds" || ext == ".webp") 
                            fileEntry.Type = EFileType::Texture;
                         else if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".exmesh") 
                            fileEntry.Type = EFileType::Model;
                         else if (ext == ".wav" || ext == ".mp3" || ext == ".ogg") 
                            fileEntry.Type = EFileType::Audio;
                         else if (ext == ".lua" || ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".cs") 
                            fileEntry.Type = EFileType::Script;
                         else if (ext == ".scene" || ext == ".exlvl") 
                            fileEntry.Type = EFileType::Scene;
                         else if (ext == ".exprefab") 
                            fileEntry.Type = EFileType::Prefab;
                         else if (ext == ".exbp") 
                            fileEntry.Type = EFileType::Blueprint;
                         else if (ext == ".exmat") 
                            fileEntry.Type = EFileType::Material;
                         else if (ext == ".exanim" || ext == ".bvh" || ext == ".anim")
                            fileEntry.Type = EFileType::Animation;
                         else if (ext == ".exasset" || ext == ".exui" || ext == ".exgui" || ext == ".exiui" || ext == ".igui" || ext == ".exskel" || ext == ".exphysasset") 
                            fileEntry.Type = EFileType::Asset;
                         else if (ext == ".json") 
                            fileEntry.Type = EFileType::File; // Generic JSON, not Blueprint
                         else 
                            fileEntry.Type = EFileType::File;
                    } else {
                        fileEntry.Type = EFileType::Directory;
                        fileEntry.Size = 0;
                        std::error_code emptyEc;
                        fileEntry.IsEmpty = std::filesystem::is_empty(entry.path(), emptyEc) && !emptyEc;
                    }
                    
                    entries.push_back(std::move(fileEntry));
            }
            
            // Sort: Directories first, then alphabetical (zero-allocation case-insensitive compare)
            std::sort(entries.begin(), entries.end(), [](const FFileEntry& a, const FFileEntry& b) {
                if (a.IsDirectory != b.IsDirectory) {
                    return a.IsDirectory; // True (Directory) comes first
                }
                const size_t len = std::min(a.Name.size(), b.Name.size());
                for (size_t i = 0; i < len; ++i) {
                    const int ca = std::tolower(static_cast<unsigned char>(a.Name[i]));
                    const int cb = std::tolower(static_cast<unsigned char>(b.Name[i]));
                    if (ca != cb) return ca < cb;
                }
                return a.Name.size() < b.Name.size();
            });

        } catch (const std::exception&) {
             // Error during directory scan
        }
        
        return entries;
    }
    
    // Helper to get parent directory
    static std::string GetParentPath(const std::string& path) {
        if (path.empty() || path == ".") return "..";
        std::filesystem::path p(path);
        if (p.has_parent_path()) {
            std::string parent = p.parent_path().string();
            std::replace(parent.begin(), parent.end(), '\\', '/');
            return parent;
        }
        return "";
    }
    
    // Helper to normalize path
    static std::string NormalizePath(const std::string& path) {
        std::string p = path;
        std::replace(p.begin(), p.end(), '\\', '/');
        // Remove trailing slash if present, unless root
        if (p.length() > 1 && p.back() == '/') {
            p.pop_back();
        }
        return p;
    }
};

} // namespace Engivix::UI
