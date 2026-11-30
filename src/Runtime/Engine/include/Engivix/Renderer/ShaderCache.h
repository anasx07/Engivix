#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <filesystem>
#include <cstdint>

namespace Engivix {

    class ENGIVIX_API ShaderCache {
    public:
        // Returns driver identity string (Vendor | Renderer | Version)
        static std::string GetDriverInfo();

        // Computes 64-bit FNV-1a hash of vertex source + fragment source + driver info
        static uint64_t ComputeDriverHash(const std::string& vertexSource, const std::string& fragmentSource);

        // Attempts to load program binary from VFS (mounted shaders.pak or physical mounts) or disk.
        // If loaded and linked successfully, returns true and populates outRendererID.
        static bool TryLoadBinary(const std::string& shaderVirtualPath, uint64_t sourceHash, unsigned int& outRendererID);

        // Retrieves program binary from driver and saves it to local disk cache.
        static bool SaveBinary(const std::string& shaderVirtualPath, uint64_t sourceHash, unsigned int rendererID);

        // Precompile a single shader (.exsh), generating its binary cache if not already present.
        // Must be called on thread with active OpenGL context (e.g. Main Thread).
        static bool PrecompileShader(const std::string& shaderPath);

        // Precompiles all .exsh shaders found recursively in shadersDirectory.
        // Must be called on thread with active OpenGL context (e.g. Main Thread).
        static size_t PrecompileShaders(const std::filesystem::path& shadersDirectory);

        // Packs inputDirectory (containing .exsh and cache/*.bin) into an EPAK archive.
        // Compatible with VFS::MountPak. Can run on any thread.
        static bool BuildShadersPak(const std::filesystem::path& inputDirectory, const std::filesystem::path& outputPakPath);

        // Helper path resolvers
        static std::string GetVfsCachePath(const std::string& shaderVirtualPath, uint64_t sourceHash);
        static std::filesystem::path GetPhysicalCachePath(const std::string& shaderVirtualPath, uint64_t sourceHash);
    };

}
