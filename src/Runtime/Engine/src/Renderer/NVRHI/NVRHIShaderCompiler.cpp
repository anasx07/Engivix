#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/DerivedDataCache.h"
#include "EmbeddedShaders.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wrl/client.h>
#include <d3dcompiler.h>
#include <dxcapi.h>
#endif

#include <sstream>
#include <fstream>
#include <filesystem>
#include <array>
#include <cstdio>
#include <unordered_set>

namespace Engivix {

    namespace {
        static std::string PreprocessHLSLIncludes(const std::string& source, std::unordered_set<std::string>& includedFiles) {
            if (source.find("#include") == std::string::npos) {
                return source;
            }

            std::stringstream ss(source);
            std::string line;
            std::string result;

            while (std::getline(ss, line)) {
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }

                size_t incPos = line.find("#include");
                if (incPos != std::string::npos) {
                    size_t firstQuote = line.find_first_of("\"<", incPos);
                    size_t lastQuote = line.find_last_of("\">");
                    if (firstQuote != std::string::npos && lastQuote != std::string::npos && lastQuote > firstQuote) {
                        std::string includeFile = line.substr(firstQuote + 1, lastQuote - firstQuote - 1);
                        std::string resolvedPath;

                        std::vector<std::string> searchPaths = {
                            includeFile,
                            "EngineContent/Shaders/NVRHI/" + includeFile,
                            "../EngineContent/Shaders/NVRHI/" + includeFile,
                            "../../EngineContent/Shaders/NVRHI/" + includeFile,
                            "Shaders/NVRHI/" + includeFile,
                            "build/bin/Debug/EngineContent/Shaders/NVRHI/" + includeFile
                        };

#ifdef _WIN32
                        char exePathBuf[MAX_PATH] = { 0 };
                        if (GetModuleFileNameA(NULL, exePathBuf, MAX_PATH) != 0) {
                            std::filesystem::path exeDir = std::filesystem::path(exePathBuf).parent_path();
                            searchPaths.push_back((exeDir / "EngineContent/Shaders/NVRHI" / includeFile).string());
                            searchPaths.push_back((exeDir / "../../../EngineContent/Shaders/NVRHI" / includeFile).string());
                            searchPaths.push_back((exeDir / "../../EngineContent/Shaders/NVRHI" / includeFile).string());
                        }
#endif

                        for (const auto& path : searchPaths) {
                            if (std::filesystem::exists(path)) {
                                resolvedPath = path;
                                break;
                            }
                        }

                        if (resolvedPath.empty()) {
                            std::string vfsInclude = "EngineContent/Shaders/NVRHI/" + includeFile;
                            if (VFS::Exists(vfsInclude)) {
                                std::string canonicalPath = "vfs://" + vfsInclude;
                                if (includedFiles.find(canonicalPath) == includedFiles.end()) {
                                    includedFiles.insert(canonicalPath);
                                    auto bytes = VFS::ReadFile(vfsInclude);
                                    if (!bytes.empty()) {
                                        std::string includeContent(bytes.begin(), bytes.end());
                                        result += PreprocessHLSLIncludes(includeContent, includedFiles) + "\n";
                                        continue;
                                    }
                                } else {
                                    continue;
                                }
                            }
                        }

                        if (resolvedPath.empty()) {
                            std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/" + includeFile);
                            if (std::filesystem::exists(vfsPath)) {
                                resolvedPath = vfsPath;
                            } else {
                                std::string vfsDirect = VFS::Resolve(includeFile);
                                if (std::filesystem::exists(vfsDirect)) {
                                    resolvedPath = vfsDirect;
                                }
                            }
                        }

                        if (resolvedPath.empty() && includeFile == "MaterialTemplate.hlsli") {
                            std::string canonicalPath = "embedded://EngineContent/Shaders/NVRHI/MaterialTemplate.hlsli";
                            if (includedFiles.find(canonicalPath) == includedFiles.end()) {
                                includedFiles.insert(canonicalPath);
                                result += PreprocessHLSLIncludes(EmbeddedShaders::MaterialTemplate, includedFiles) + "\n";
                                continue;
                            } else {
                                continue;
                            }
                        }

                        if (resolvedPath.empty() && includeFile == "DDGICommon.hlsli") {
                            std::string canonicalPath = "embedded://EngineContent/Shaders/NVRHI/DDGICommon.hlsli";
                            if (includedFiles.find(canonicalPath) == includedFiles.end()) {
                                includedFiles.insert(canonicalPath);
                                result += PreprocessHLSLIncludes(EmbeddedShaders::DDGICommon, includedFiles) + "\n";
                                continue;
                            } else {
                                continue;
                            }
                        }

                        if (!resolvedPath.empty()) {
                            std::string canonicalPath = std::filesystem::weakly_canonical(resolvedPath).string();
                            if (includedFiles.find(canonicalPath) == includedFiles.end()) {
                                includedFiles.insert(canonicalPath);
                                std::ifstream file(resolvedPath);
                                if (file.is_open()) {
                                    std::stringstream buffer;
                                    buffer << file.rdbuf();
                                    std::string includeContent = buffer.str();
                                    result += PreprocessHLSLIncludes(includeContent, includedFiles) + "\n";
                                    continue;
                                }
                            } else {
                                // Already included, skip
                                continue;
                            }
                        } else {
                            ENG_CORE_WARN("[NVRHIShaderCompiler] Could not resolve #include '{}'", includeFile);
                        }
                    }
                }

                result += line + "\n";
            }

            return result;
        }

        uint64_t HashStringFNV1a(const std::string& str, uint64_t seed = 14695981039346656037ULL) {
            uint64_t hash = seed;
            for (char c : str) {
                hash ^= static_cast<uint64_t>(static_cast<unsigned char>(c));
                hash *= 1099511628211ULL;
            }
            return hash;
        }

        typedef HRESULT (__stdcall *pfn_D3DCompile)(
            LPCVOID pSrcData,
            SIZE_T SrcDataSize,
            LPCSTR pSourceName,
            const D3D_SHADER_MACRO *pDefines,
            ID3DInclude *pInclude,
            LPCSTR pEntrypoint,
            LPCSTR pTarget,
            UINT Flags1,
            UINT Flags2,
            ID3DBlob **ppCode,
            ID3DBlob **ppErrorMsgs
        );

        HMODULE s_D3DCompilerModule = nullptr;
        pfn_D3DCompile s_D3DCompileFunc = nullptr;

        HMODULE s_DXCModule = nullptr;
        DxcCreateInstanceProc s_DxcCreateInstanceFunc = nullptr;
        bool s_Initialized = false;

        std::wstring ToWideString(const std::string& str) {
            if (str.empty()) return std::wstring();
            int len = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
            std::wstring wstr(len, 0);
            MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], len);
            if (!wstr.empty() && wstr.back() == L'\0') {
                wstr.pop_back();
            }
            return wstr;
        }
    }

    bool NVRHIShaderCompiler::Init() {
        if (s_Initialized) return true;

#ifdef _WIN32
        // 1. Load D3DCompiler (d3dcompiler_47.dll)
        if (!s_D3DCompilerModule) {
            s_D3DCompilerModule = LoadLibraryA("d3dcompiler_47.dll");
            if (s_D3DCompilerModule) {
                s_D3DCompileFunc = (pfn_D3DCompile)GetProcAddress(s_D3DCompilerModule, "D3DCompile");
                ENG_CORE_INFO("[NVRHIShaderCompiler] Loaded d3dcompiler_47.dll successfully");
            } else {
                ENG_CORE_WARN("[NVRHIShaderCompiler] Failed to load d3dcompiler_47.dll");
            }
        }

        // 2. Load DXC (dxcompiler.dll)
        if (!s_DXCModule) {
            const char* dxcPaths[] = {
                "C:\\VulkanSDK\\1.4.328.1\\Bin\\dxcompiler.dll",
                "C:\\Program Files (x86)\\Windows Kits\\10\\bin\\10.0.26100.0\\x64\\dxcompiler.dll",
                "dxcompiler.dll"
            };

            for (const char* path : dxcPaths) {
                s_DXCModule = LoadLibraryA(path);
                if (s_DXCModule) {
                    s_DxcCreateInstanceFunc = (DxcCreateInstanceProc)GetProcAddress(s_DXCModule, "DxcCreateInstance");
                    if (s_DxcCreateInstanceFunc) {
                        ENG_CORE_INFO("[NVRHIShaderCompiler] Loaded DXC from: {}", path);
                        break;
                    } else {
                        FreeLibrary(s_DXCModule);
                        s_DXCModule = nullptr;
                    }
                }
            }

            if (!s_DXCModule) {
                ENG_CORE_WARN("[NVRHIShaderCompiler] dxcompiler.dll not found; fallback CLI dxc.exe will be used for DXIL/SPIR-V");
            }
        }
#endif

        s_Initialized = true;
        return true;
    }

    void NVRHIShaderCompiler::Shutdown() {
#ifdef _WIN32
        if (s_D3DCompilerModule) {
            FreeLibrary(s_D3DCompilerModule);
            s_D3DCompilerModule = nullptr;
            s_D3DCompileFunc = nullptr;
        }
        if (s_DXCModule) {
            FreeLibrary(s_DXCModule);
            s_DXCModule = nullptr;
            s_DxcCreateInstanceFunc = nullptr;
        }
#endif
        s_Initialized = false;
    }

    bool NVRHIShaderCompiler::IsDXCAvailable() {
        if (!s_Initialized) Init();
        return s_DxcCreateInstanceFunc != nullptr;
    }

    bool NVRHIShaderCompiler::IsD3DCompilerAvailable() {
        if (!s_Initialized) Init();
        return s_D3DCompileFunc != nullptr;
    }

    const char* NVRHIShaderCompiler::GetStageProfileD3D11(nvrhi::ShaderType stage) {
        switch (stage) {
            case nvrhi::ShaderType::Vertex:   return "vs_5_0";
            case nvrhi::ShaderType::Pixel:    return "ps_5_0";
            case nvrhi::ShaderType::Compute:  return "cs_5_0";
            case nvrhi::ShaderType::Geometry: return "gs_5_0";
            case nvrhi::ShaderType::Hull:     return "hs_5_0";
            case nvrhi::ShaderType::Domain:   return "ds_5_0";
            default:                          return "vs_5_0";
        }
    }

    const char* NVRHIShaderCompiler::GetStageProfileDXC(nvrhi::ShaderType stage) {
        switch (stage) {
            case nvrhi::ShaderType::Vertex:        return "vs_6_0";
            case nvrhi::ShaderType::Pixel:         return "ps_6_0";
            case nvrhi::ShaderType::Compute:       return "cs_6_5";
            case nvrhi::ShaderType::Geometry:      return "gs_6_0";
            case nvrhi::ShaderType::Hull:          return "hs_6_0";
            case nvrhi::ShaderType::Domain:        return "ds_6_0";
            case nvrhi::ShaderType::Amplification: return "as_6_5";
            case nvrhi::ShaderType::Mesh:          return "ms_6_5";
            case nvrhi::ShaderType::RayGeneration:
            case nvrhi::ShaderType::AnyHit:
            case nvrhi::ShaderType::ClosestHit:
            case nvrhi::ShaderType::Miss:
            case nvrhi::ShaderType::Intersection:
            case nvrhi::ShaderType::Callable:      return "lib_6_5";
            default:                               return "vs_6_0";
        }
    }

    uint64_t NVRHIShaderCompiler::ComputeHash(const ShaderCompileOptions& options) {
        std::string resolvedSource = options.source;
        if (resolvedSource.find("#include") != std::string::npos) {
            std::unordered_set<std::string> includedFiles;
            resolvedSource = PreprocessHLSLIncludes(resolvedSource, includedFiles);
        }
        uint64_t hash = HashStringFNV1a(resolvedSource);
        hash = HashStringFNV1a(options.entryPoint, hash);
        hash = HashStringFNV1a(std::to_string(static_cast<uint32_t>(options.stage)), hash);
        hash = HashStringFNV1a(std::to_string(static_cast<uint32_t>(options.targetBackend)), hash);
        hash = HashStringFNV1a(options.debug ? "DEBUG" : "RELEASE", hash);
        hash = HashStringFNV1a(std::to_string(options.optimizationLevel), hash);
        for (const auto& [k, v] : options.defines) {
            hash = HashStringFNV1a(k + "=" + v, hash);
        }
        return hash;
    }

    ShaderCompileResult NVRHIShaderCompiler::Compile(const ShaderCompileOptions& options) {
        if (!s_Initialized) {
            Init();
        }

        ShaderCompileOptions resolvedOptions = options;
        if (resolvedOptions.source.find("#include") != std::string::npos) {
            std::unordered_set<std::string> includedFiles;
            resolvedOptions.source = PreprocessHLSLIncludes(resolvedOptions.source, includedFiles);
        }

        // Content-addressed Hash DDC lookup: skips DXC / D3DCompile entirely when
        // resolved HLSL source + entryPoint + stage + backend + defines are unchanged.
        const uint64_t cacheHash = ComputeHash(resolvedOptions);
        if (cacheHash != 0) {
            std::vector<uint8_t> cachedBytecode;
            if (DerivedDataCache::TryLoad("shaders", cacheHash, cachedBytecode) && !cachedBytecode.empty()) {
                ShaderCompileResult hit;
                hit.success = true;
                hit.bytecode = std::move(cachedBytecode);
                hit.hash = cacheHash;
                hit.stage = resolvedOptions.stage;
                hit.backend = resolvedOptions.targetBackend;
                return hit;
            }
        }

        ShaderCompileResult result;
        switch (resolvedOptions.targetBackend) {
            case NVRHIBackend::D3D11:
                result = CompileD3D11(resolvedOptions);
                break;
            case NVRHIBackend::D3D12:
                result = CompileD3D12(resolvedOptions);
                break;
            case NVRHIBackend::Vulkan:
                result = CompileVulkan(resolvedOptions);
                break;
            default:
                result = CompileD3D11(resolvedOptions);
                break;
        }

        if (result.success && !result.bytecode.empty() && cacheHash != 0) {
            result.hash = cacheHash;
            DerivedDataCache::Store("shaders", cacheHash, result.bytecode.data(), result.bytecode.size());
        }
        return result;
    }

    ShaderCompileResult NVRHIShaderCompiler::CompileD3D11(const ShaderCompileOptions& options) {
        if (!s_Initialized) Init();

        ShaderCompileOptions resolvedOptions = options;
        if (resolvedOptions.source.find("#include") != std::string::npos) {
            std::unordered_set<std::string> includedFiles;
            resolvedOptions.source = PreprocessHLSLIncludes(resolvedOptions.source, includedFiles);
        }

        ShaderCompileResult result;
        result.stage = resolvedOptions.stage;
        result.backend = NVRHIBackend::D3D11;
        result.hash = ComputeHash(resolvedOptions);

        if (!s_D3DCompileFunc) {
            result.errorMessage = "d3dcompiler_47.dll not loaded or D3DCompile function not found.";
            ENG_CORE_ERROR("[NVRHIShaderCompiler] {}", result.errorMessage);
            return result;
        }

        std::vector<D3D_SHADER_MACRO> d3dMacros;
        for (const auto& def : resolvedOptions.defines) {
            d3dMacros.push_back({ def.first.c_str(), def.second.c_str() });
        }
        d3dMacros.push_back({ nullptr, nullptr });

        UINT flags1 = D3DCOMPILE_ENABLE_STRICTNESS;
        if (resolvedOptions.debug) {
            flags1 |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
        } else {
            switch (resolvedOptions.optimizationLevel) {
                case 0: flags1 |= D3DCOMPILE_OPTIMIZATION_LEVEL0; break;
                case 1: flags1 |= D3DCOMPILE_OPTIMIZATION_LEVEL1; break;
                case 2: flags1 |= D3DCOMPILE_OPTIMIZATION_LEVEL2; break;
                default: flags1 |= D3DCOMPILE_OPTIMIZATION_LEVEL3; break;
            }
        }

        const char* target = GetStageProfileD3D11(resolvedOptions.stage);
        const char* sourceName = resolvedOptions.debugName.empty() ? "Shader" : resolvedOptions.debugName.c_str();

        ID3DBlob* codeBlob = nullptr;
        ID3DBlob* errorBlob = nullptr;

        HRESULT hr = s_D3DCompileFunc(
            resolvedOptions.source.data(),
            resolvedOptions.source.size(),
            sourceName,
            d3dMacros.data(),
            D3D_COMPILE_STANDARD_FILE_INCLUDE,
            resolvedOptions.entryPoint.c_str(),
            target,
            flags1,
            0,
            &codeBlob,
            &errorBlob
        );

        if (SUCCEEDED(hr) && codeBlob) {
            const uint8_t* pData = static_cast<const uint8_t*>(codeBlob->GetBufferPointer());
            size_t size = codeBlob->GetBufferSize();
            result.bytecode.assign(pData, pData + size);
            result.success = true;
            codeBlob->Release();
        } else {
            if (errorBlob) {
                result.errorMessage = static_cast<const char*>(errorBlob->GetBufferPointer());
                errorBlob->Release();
            } else {
                result.errorMessage = "Unknown D3DCompile error (HRESULT = " + std::to_string(hr) + ")";
            }
            ENG_CORE_ERROR("[NVRHIShaderCompiler D3D11] Failed to compile '{}': {}", sourceName, result.errorMessage);
        }

        return result;
    }

    static ShaderCompileResult CompileWithDXCAPI(const ShaderCompileOptions& options, bool isVulkan) {
        ShaderCompileResult result;
        result.stage = options.stage;
        result.backend = isVulkan ? NVRHIBackend::Vulkan : NVRHIBackend::D3D12;
        result.hash = NVRHIShaderCompiler::ComputeHash(options);

        if (!s_DxcCreateInstanceFunc) {
            result.errorMessage = "DXC API function pointer not available.";
            return result;
        }

        Microsoft::WRL::ComPtr<IDxcUtils> utils;
        HRESULT hr = s_DxcCreateInstanceFunc(CLSID_DxcUtils, IID_PPV_ARGS(&utils));
        if (FAILED(hr) || !utils) {
            result.errorMessage = "Failed to create IDxcUtils instance.";
            return result;
        }

        Microsoft::WRL::ComPtr<IDxcCompiler3> compiler;
        hr = s_DxcCreateInstanceFunc(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler));
        if (FAILED(hr) || !compiler) {
            result.errorMessage = "Failed to create IDxcCompiler3 instance.";
            return result;
        }

        DxcBuffer sourceBuffer;
        sourceBuffer.Ptr = options.source.data();
        sourceBuffer.Size = options.source.size();
        sourceBuffer.Encoding = DXC_CP_UTF8;

        std::wstring wEntryPoint = ToWideString(options.entryPoint);
        std::wstring wProfile = ToWideString(NVRHIShaderCompiler::GetStageProfileDXC(options.stage));

        std::vector<std::wstring> stringStorage;
        std::vector<LPCWSTR> arguments;

        arguments.push_back(L"-E");
        arguments.push_back(wEntryPoint.c_str());

        arguments.push_back(L"-T");
        arguments.push_back(wProfile.c_str());

        arguments.push_back(L"-HV");
        arguments.push_back(L"2021");

        if (isVulkan) {
            arguments.push_back(L"-spirv");
            arguments.push_back(L"-fspv-target-env=vulkan1.2");
            arguments.push_back(L"-fspv-extension=SPV_KHR_ray_query");
            arguments.push_back(L"-fvk-b-shift");
            arguments.push_back(L"256");
            arguments.push_back(L"all");
            arguments.push_back(L"-fvk-s-shift");
            arguments.push_back(L"128");
            arguments.push_back(L"all");
            arguments.push_back(L"-fvk-t-shift");
            arguments.push_back(L"0");
            arguments.push_back(L"all");
            arguments.push_back(L"-fvk-u-shift");
            arguments.push_back(L"384");
            arguments.push_back(L"all");
        }

        if (options.debug) {
            arguments.push_back(L"-Zi");
            arguments.push_back(L"-Od");
        } else {
            arguments.push_back(L"-O3");
        }
        if (!isVulkan) {
            arguments.push_back(L"-Qstrip_reflect");
        }

        for (const auto& def : options.defines) {
            arguments.push_back(L"-D");
            std::string defStr = def.first;
            if (!def.second.empty()) {
                defStr += "=" + def.second;
            }
            stringStorage.push_back(ToWideString(defStr));
            arguments.push_back(stringStorage.back().c_str());
        }

        Microsoft::WRL::ComPtr<IDxcIncludeHandler> includeHandler;
        utils->CreateDefaultIncludeHandler(&includeHandler);

        Microsoft::WRL::ComPtr<IDxcResult> compileResults;
        hr = compiler->Compile(
            &sourceBuffer,
            arguments.data(),
            static_cast<UINT32>(arguments.size()),
            includeHandler.Get(),
            IID_PPV_ARGS(&compileResults)
        );

        if (FAILED(hr) || !compileResults) {
            result.errorMessage = "DXC Compile call failed with HRESULT " + std::to_string(hr);
            return result;
        }

        HRESULT compileStatus = S_OK;
        compileResults->GetStatus(&compileStatus);

        if (SUCCEEDED(compileStatus)) {
            Microsoft::WRL::ComPtr<IDxcBlob> objectBlob;
            compileResults->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&objectBlob), nullptr);
            if (objectBlob) {
                const uint8_t* pData = static_cast<const uint8_t*>(objectBlob->GetBufferPointer());
                size_t size = objectBlob->GetBufferSize();
                result.bytecode.assign(pData, pData + size);
                result.success = true;
            } else {
                result.errorMessage = "DXC compile succeeded but no object output was produced.";
            }
        } else {
            Microsoft::WRL::ComPtr<IDxcBlobUtf8> errorBlob;
            compileResults->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errorBlob), nullptr);
            if (errorBlob && errorBlob->GetStringLength() > 0) {
                result.errorMessage = errorBlob->GetStringPointer();
            } else {
                result.errorMessage = "DXC compilation error status: " + std::to_string(compileStatus);
            }
        }

        return result;
    }

    static ShaderCompileResult CompileWithDXCCLI(const ShaderCompileOptions& options, bool isVulkan) {
        ShaderCompileResult result;
        result.stage = options.stage;
        result.backend = isVulkan ? NVRHIBackend::Vulkan : NVRHIBackend::D3D12;
        result.hash = NVRHIShaderCompiler::ComputeHash(options);

        // Generate temporary source and output filenames
        uint64_t hash = result.hash;
        std::filesystem::path tempDir = std::filesystem::temp_directory_path();
        std::filesystem::path srcFile = tempDir / ("eng_shader_" + std::to_string(hash) + ".hlsl");
        std::filesystem::path outFile = tempDir / ("eng_shader_" + std::to_string(hash) + ".bin");

        {
            std::ofstream out(srcFile, std::ios::binary);
            out.write(options.source.data(), options.source.size());
        }

        std::stringstream cmd;
        cmd << "dxc.exe -E " << options.entryPoint << " -T " << NVRHIShaderCompiler::GetStageProfileDXC(options.stage) << " -HV 2021";
        if (isVulkan) {
            cmd << " -spirv -fspv-target-env=vulkan1.2 -fspv-extension=SPV_KHR_ray_query -fvk-b-shift 256 all -fvk-s-shift 128 all -fvk-t-shift 0 all -fvk-u-shift 384 all";
        }
        if (options.debug) {
            cmd << " -Zi -Od";
        } else {
            cmd << " -O3";
        }
        if (!isVulkan) {
            cmd << " -Qstrip_reflect";
        }

        for (const auto& def : options.defines) {
            cmd << " -D " << def.first;
            if (!def.second.empty()) cmd << "=" << def.second;
        }

        cmd << " -Fo \"" << outFile.string() << "\" \"" << srcFile.string() << "\" 2>&1";

        std::string fullCmd = cmd.str();
        FILE* pipe = _popen(fullCmd.c_str(), "r");
        std::string outputText;
        if (pipe) {
            char buffer[256];
            while (fgets(buffer, sizeof(buffer), pipe)) {
                outputText += buffer;
            }
            int exitCode = _pclose(pipe);
            if (exitCode == 0 && std::filesystem::exists(outFile)) {
                std::ifstream binFile(outFile, std::ios::binary | std::ios::ate);
                if (binFile.is_open()) {
                    std::streamsize size = binFile.tellg();
                    binFile.seekg(0, std::ios::beg);
                    result.bytecode.resize(static_cast<size_t>(size));
                    binFile.read(reinterpret_cast<char*>(result.bytecode.data()), size);
                    result.success = true;
                }
            } else {
                result.errorMessage = outputText;
            }
        } else {
            result.errorMessage = "Failed to launch dxc.exe CLI process.";
        }

        std::error_code ec;
        std::filesystem::remove(srcFile, ec);
        std::filesystem::remove(outFile, ec);

        return result;
    }

    ShaderCompileResult NVRHIShaderCompiler::CompileD3D12(const ShaderCompileOptions& options) {
        if (!s_Initialized) Init();

        ShaderCompileOptions resolvedOptions = options;
        if (resolvedOptions.source.find("#include") != std::string::npos) {
            std::unordered_set<std::string> includedFiles;
            resolvedOptions.source = PreprocessHLSLIncludes(resolvedOptions.source, includedFiles);
        }

        // 1. Try DXC API
        if (s_DxcCreateInstanceFunc) {
            auto res = CompileWithDXCAPI(resolvedOptions, false);
            if (res.success) return res;
            ENG_CORE_WARN("[NVRHIShaderCompiler D3D12] DXC API failed, trying DXC CLI fallback: {}", res.errorMessage);
        }

        // 2. Try DXC CLI
        auto cliRes = CompileWithDXCCLI(resolvedOptions, false);
        if (cliRes.success) return cliRes;

        // 3. Last-resort fallback to D3DCompile SM 5.1
        ENG_CORE_WARN("[NVRHIShaderCompiler D3D12] DXC CLI failed, falling back to D3DCompile (SM 5.0/5.1)");
        return CompileD3D11(resolvedOptions);
    }

    ShaderCompileResult NVRHIShaderCompiler::CompileVulkan(const ShaderCompileOptions& options) {
        if (!s_Initialized) Init();

        ShaderCompileOptions resolvedOptions = options;
        if (resolvedOptions.source.find("#include") != std::string::npos) {
            std::unordered_set<std::string> includedFiles;
            resolvedOptions.source = PreprocessHLSLIncludes(resolvedOptions.source, includedFiles);
        }

        // 1. Try DXC API with -spirv
        if (s_DxcCreateInstanceFunc) {
            auto res = CompileWithDXCAPI(resolvedOptions, true);
            if (res.success) return res;
            ENG_CORE_WARN("[NVRHIShaderCompiler Vulkan] DXC API failed for SPIR-V, trying DXC CLI fallback: {}", res.errorMessage);
        }

        // 2. Try DXC CLI with -spirv
        return CompileWithDXCCLI(resolvedOptions, true);
    }

}
