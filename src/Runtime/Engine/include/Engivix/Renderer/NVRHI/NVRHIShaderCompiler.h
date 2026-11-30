#pragma once

#include "Engivix/Core.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include <nvrhi/nvrhi.h>
#include <string>
#include <vector>
#include <utility>
#include <cstdint>

namespace Engivix {

    struct ENGIVIX_API ShaderCompileOptions {
        std::string source;
        std::string entryPoint = "main";
        nvrhi::ShaderType stage = nvrhi::ShaderType::Vertex;
        NVRHIBackend targetBackend = NVRHIBackend::D3D11;
        std::vector<std::pair<std::string, std::string>> defines;
        bool debug = false;
        uint32_t optimizationLevel = 3;
        std::string debugName;
    };

    struct ENGIVIX_API ShaderCompileResult {
        bool success = false;
        std::vector<uint8_t> bytecode;
        std::string errorMessage;
        uint64_t hash = 0;
        nvrhi::ShaderType stage = nvrhi::ShaderType::None;
        NVRHIBackend backend = NVRHIBackend::None;
    };

    class ENGIVIX_API NVRHIShaderCompiler {
    public:
        static bool Init();
        static void Shutdown();

        static bool IsDXCAvailable();
        static bool IsD3DCompilerAvailable();

        // High-level compilation routing to appropriate backend target
        static ShaderCompileResult Compile(const ShaderCompileOptions& options);

        // Explicit target compilers
        static ShaderCompileResult CompileD3D11(const ShaderCompileOptions& options);
        static ShaderCompileResult CompileD3D12(const ShaderCompileOptions& options);
        static ShaderCompileResult CompileVulkan(const ShaderCompileOptions& options);

        // Hash calculation
        static uint64_t ComputeHash(const ShaderCompileOptions& options);

        // Profile target names
        static const char* GetStageProfileD3D11(nvrhi::ShaderType stage);
        static const char* GetStageProfileDXC(nvrhi::ShaderType stage);
    };

}
