#include "Engivix/Renderer/ShaderCache.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/ShaderPreprocessor.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include <fstream>
#include <vector>
#include <algorithm>
#include <cstring>
#include <string_view>

namespace Engivix {

    namespace {
        constexpr uint32_t kShaderCacheMagic   = 0x45585343U; // "EXSC"
        constexpr uint32_t kShaderCacheVersion = 1U;

        struct ShaderCacheHeader {
            uint32_t Magic        = kShaderCacheMagic;
            uint32_t Version      = kShaderCacheVersion;
            uint32_t BinaryFormat = 0;
            int32_t  BinaryLength = 0;
        };

        constexpr uint64_t kFNV1aOffsetBasis = 14695981039346656037ULL;
        constexpr uint64_t kFNV1aPrime       = 1099511628211ULL;

        constexpr uint64_t HashAppendFNV1a(uint64_t hash, std::string_view sv) noexcept {
            for (char c : sv) {
                hash ^= static_cast<uint64_t>(static_cast<unsigned char>(c));
                hash *= kFNV1aPrime;
            }
            return hash;
        }
    }

    std::string ShaderCache::GetDriverInfo() {
        if (NVRHIDeviceManager::Get().IsInitialized()) {
            const std::string& adapter = NVRHIDeviceManager::Get().GetAdapterName();
            if (!adapter.empty()) {
                return adapter + " | Direct3D 12 / Vulkan (NVRHI)";
            }
        }
        return "Direct3D 12 / Vulkan (NVRHI)";
    }

    uint64_t ShaderCache::ComputeDriverHash(const std::string& vertexSource, const std::string& fragmentSource) {
        const std::string driverInfo = GetDriverInfo();
        uint64_t hash = kFNV1aOffsetBasis;
        hash = HashAppendFNV1a(hash, vertexSource);
        hash = HashAppendFNV1a(hash, "\n");
        hash = HashAppendFNV1a(hash, fragmentSource);
        hash = HashAppendFNV1a(hash, "\n");
        hash = HashAppendFNV1a(hash, driverInfo);
        return hash;
    }

    std::string ShaderCache::GetVfsCachePath(const std::string& shaderVirtualPath, uint64_t sourceHash) {
        std::string hashFile = std::to_string(sourceHash) + ".bin";
        std::filesystem::path p(shaderVirtualPath);
        std::string parent = p.parent_path().generic_string();
        if (parent.empty()) {
            return "cache/" + hashFile;
        }
        return parent + "/cache/" + hashFile;
    }

    std::filesystem::path ShaderCache::GetPhysicalCachePath(const std::string& shaderVirtualPath, uint64_t sourceHash) {
        std::string hashFile = std::to_string(sourceHash) + ".bin";
        try {
            std::string resolved = VFS::Resolve(shaderVirtualPath);
            if (!resolved.empty()) {
                std::filesystem::path p(resolved);
                return p.parent_path() / "cache" / hashFile;
            }
        } catch (...) {}

        // Fallback to local assets/shaders/cache
        std::filesystem::path localDir = std::filesystem::current_path() / "assets" / "shaders" / "cache";
        return localDir / hashFile;
    }

    bool ShaderCache::TryLoadBinary(const std::string& shaderVirtualPath, uint64_t sourceHash, unsigned int& outRendererID) {
        outRendererID = 0;
        // OpenGL binary caching disabled for stability across GPU drivers
        return false;
        outRendererID = 0;
        if (!GraphicsAPI::GetImpl()) return false;

        // Check driver support for GL_ARB_get_program_binary
        int numFormats = 0;
        GraphicsAPI::GetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &numFormats);
        if (numFormats <= 0) {
            return false;
        }

        std::string hashFile = std::to_string(sourceHash) + ".bin";
        std::string vfsPathPrimary = GetVfsCachePath(shaderVirtualPath, sourceHash);
        std::string vfsPathSecondary = "assets/shaders/cache/" + hashFile;

        std::vector<uint8_t> data = VFS::ReadFile(vfsPathPrimary);
        if (data.empty() && vfsPathPrimary != vfsPathSecondary) {
            data = VFS::ReadFile(vfsPathSecondary);
        }

        // If not in VFS, check physical file on disk
        if (data.empty()) {
            std::filesystem::path physicalPath = GetPhysicalCachePath(shaderVirtualPath, sourceHash);
            if (!physicalPath.empty() && std::filesystem::exists(physicalPath)) {
                std::ifstream in(physicalPath, std::ios::binary | std::ios::ate);
                if (in.is_open()) {
                    const std::streamsize size = in.tellg();
                    if (size > static_cast<std::streamsize>(sizeof(ShaderCacheHeader)) && size < 100 * 1024 * 1024) {
                        data.resize(static_cast<size_t>(size));
                        in.seekg(0, std::ios::beg);
                        if (!in.read(reinterpret_cast<char*>(data.data()), size)) {
                            data.clear();
                        }
                    }
                }
            }
        }

        if (data.size() < sizeof(ShaderCacheHeader)) {
            return false;
        }

        ShaderCacheHeader header{};
        std::memcpy(&header, data.data(), sizeof(ShaderCacheHeader));

        if (header.Magic != kShaderCacheMagic ||
            header.Version != kShaderCacheVersion ||
            header.BinaryLength <= 0 ||
            static_cast<size_t>(header.BinaryLength) + sizeof(ShaderCacheHeader) > data.size()) {
            ENG_CORE_WARN("ShaderCache: Corrupted or incompatible binary cache data for {0}", shaderVirtualPath);
            return false;
        }

        unsigned int newRendererID = GraphicsAPI::CreateProgram();
        if (newRendererID == 0) return false;

        const void* binaryPtr = data.data() + sizeof(ShaderCacheHeader);
        GraphicsAPI::ProgramBinary(newRendererID, header.BinaryFormat, binaryPtr, header.BinaryLength);

        int isLinked = 0;
        GraphicsAPI::GetProgramiv(newRendererID, GL_LINK_STATUS, &isLinked);
        if (isLinked == GL_TRUE) {
            outRendererID = newRendererID;
            ENG_CORE_INFO("ShaderCache: Loaded bytecode from cache for '{0}' (Hash: {1})", shaderVirtualPath, sourceHash);
            return true;
        } else {
            ENG_CORE_WARN("ShaderCache: Binary link failed for '{0}' (driver or GPU mismatch). Compiling from source.", shaderVirtualPath);
            GraphicsAPI::DeleteProgram(newRendererID);
            return false;
        }
    }

    bool ShaderCache::SaveBinary(const std::string& shaderVirtualPath, uint64_t sourceHash, unsigned int rendererID) {
        // OpenGL binary caching disabled for stability across GPU drivers
        return false;
        if (rendererID == 0 || !GraphicsAPI::GetImpl()) return false;

        int binaryLength = 0;
        GraphicsAPI::GetProgramiv(rendererID, GL_PROGRAM_BINARY_LENGTH, &binaryLength);
        if (binaryLength <= 0) return false;

        std::vector<char> binaryData(binaryLength);
        unsigned int binaryFormat = 0;
        GraphicsAPI::GetProgramBinary(rendererID, binaryLength, nullptr, &binaryFormat, binaryData.data());

        std::filesystem::path cachePath = GetPhysicalCachePath(shaderVirtualPath, sourceHash);
        if (cachePath.empty()) return false;

        try {
            std::filesystem::create_directories(cachePath.parent_path());
            std::ofstream out(cachePath, std::ios::binary);
            if (out.is_open()) {
                ShaderCacheHeader header{};
                header.BinaryFormat = binaryFormat;
                header.BinaryLength = binaryLength;
                out.write(reinterpret_cast<const char*>(&header), sizeof(header));
                out.write(binaryData.data(), binaryLength);
                if (out.good()) {
                    ENG_CORE_INFO("ShaderCache: Saved shader bytecode to {0} (Hash: {1})", cachePath.string(), sourceHash);
                    return true;
                }
            }
        } catch (const std::exception& e) {
            ENG_CORE_WARN("ShaderCache: Failed to save shader cache for {0}: {1}", shaderVirtualPath, e.what());
        }

        return false;
    }

    bool ShaderCache::PrecompileShader(const std::string& shaderPath) {
        ShaderSource source = ShaderPreprocessor::Preprocess(shaderPath);
        if (source.VertexSource.empty() || source.FragmentSource.empty()) {
            return false;
        }

        uint64_t sourceHash = ComputeDriverHash(source.VertexSource, source.FragmentSource);

        std::filesystem::path physicalCache = GetPhysicalCachePath(shaderPath, sourceHash);
        if (!physicalCache.empty() && std::filesystem::exists(physicalCache)) {
            return true; // Already cached
        }

        if (!GraphicsAPI::GetImpl()) return false;

        auto compileStage = [](unsigned int type, const std::string& src) -> unsigned int {
            unsigned int id = GraphicsAPI::CreateShader(type);
            if (id == 0) return 0;
            const char* csrc = src.c_str();
            GraphicsAPI::ShaderSource(id, 1, &csrc, nullptr);
            GraphicsAPI::CompileShader(id);

            int isCompiled = 0;
            GraphicsAPI::GetShaderiv(id, GL_COMPILE_STATUS, &isCompiled);
            if (isCompiled == GL_FALSE) {
                GraphicsAPI::DeleteShader(id);
                return 0;
            }
            return id;
        };

        unsigned int vs = compileStage(GL_VERTEX_SHADER, source.VertexSource);
        unsigned int fs = compileStage(GL_FRAGMENT_SHADER, source.FragmentSource);

        if (vs == 0 || fs == 0) {
            if (vs != 0) GraphicsAPI::DeleteShader(vs);
            if (fs != 0) GraphicsAPI::DeleteShader(fs);
            return false;
        }

        unsigned int progID = GraphicsAPI::CreateProgram();
        if (progID == 0) {
            GraphicsAPI::DeleteShader(vs);
            GraphicsAPI::DeleteShader(fs);
            return false;
        }

        GraphicsAPI::ProgramParameteri(progID, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
        GraphicsAPI::AttachShader(progID, vs);
        GraphicsAPI::AttachShader(progID, fs);
        GraphicsAPI::LinkProgram(progID);

        int isLinked = 0;
        GraphicsAPI::GetProgramiv(progID, GL_LINK_STATUS, &isLinked);
        bool success = false;
        if (isLinked == GL_TRUE) {
            success = SaveBinary(shaderPath, sourceHash, progID);
        }

        GraphicsAPI::DeleteShader(vs);
        GraphicsAPI::DeleteShader(fs);
        GraphicsAPI::DeleteProgram(progID);

        return success;
    }

    size_t ShaderCache::PrecompileShaders(const std::filesystem::path& shadersDirectory) {
        if (!std::filesystem::exists(shadersDirectory)) return 0;

        size_t count = 0;
        try {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(shadersDirectory)) {
                if (entry.is_regular_file() && entry.path().extension() == ".exsh") {
                    if (PrecompileShader(entry.path().string())) {
                        count++;
                    }
                }
            }
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("ShaderCache: Error scanning shaders in {0}: {1}", shadersDirectory.string(), e.what());
        }
        return count;
    }

    bool ShaderCache::BuildShadersPak(const std::filesystem::path& inputDirectory, const std::filesystem::path& outputPakPath) {
        if (!std::filesystem::exists(inputDirectory)) {
            ENG_CORE_ERROR("ShaderCache: Input directory does not exist: {0}", inputDirectory.string());
            return false;
        }
        return VFS::BuildPak(inputDirectory.string(), outputPakPath.string(), true, true);
    }

} // namespace Engivix
