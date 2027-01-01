#include "ShaderPreprocessor.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include <filesystem>
#include <regex>
#include <sstream>
#include <string_view>

namespace Engivix {

    struct ParsedBlocks {
        std::string CommonBlock;
        std::string StageBlock;
    };

    static ParsedBlocks ParseBlocks(const std::string& source, const std::string& targetStage) {
        ParsedBlocks blocks;
        const char* typeToken = "#type";
        size_t pos = source.find(typeToken, 0);

        if (pos == std::string::npos) {
            blocks.CommonBlock = source;
            return blocks;
        }

        while (pos != std::string::npos) {
            size_t eol = source.find_first_of("\r\n", pos);
            std::string_view line(source.data() + pos, (eol == std::string::npos ? source.size() : eol) - pos);
            std::string_view type = (line.size() >= 5) ? line.substr(5) : std::string_view{};

            // Trim whitespace safely without npos + 1 wrap-around
            const size_t first = type.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos) {
                type = {};
            } else {
                const size_t last = type.find_last_not_of(" \t\r\n");
                type = type.substr(first, last - first + 1);
            }

            if (eol == std::string::npos) break;

            size_t nextLinePos = source.find_first_not_of("\r\n", eol);
            if (nextLinePos == std::string::npos) break;

            size_t nextTypePos = source.find(typeToken, nextLinePos);
            std::string content = source.substr(nextLinePos, (nextTypePos == std::string::npos ? source.size() : nextTypePos) - nextLinePos);

            if (type == "common") {
                if (!blocks.CommonBlock.empty()) blocks.CommonBlock += "\n";
                blocks.CommonBlock += content;
            } else if (type == targetStage) {
                if (!blocks.StageBlock.empty()) blocks.StageBlock += "\n";
                blocks.StageBlock += content;
            }

            pos = nextTypePos;
        }

        return blocks;
    }

    ShaderSource ShaderPreprocessor::Preprocess(const std::string& filepath, const std::vector<std::string>& extraDefines) {
        ShaderSource result;

        // 1. Process Vertex Stage (with VERTEX_SHADER defined during recursive reading)
        {
            std::unordered_set<std::string> includedFiles;
            std::unordered_set<std::string> definedMacros = { "VERTEX_SHADER" };
            for (const auto& d : extraDefines) {
                size_t eqPos = d.find('=');
                if (eqPos != std::string::npos) {
                    definedMacros.insert(d.substr(0, eqPos));
                } else {
                    definedMacros.insert(d);
                }
            }
            std::string source = ReadFileRecursive(filepath, includedFiles, definedMacros);
            if (!source.empty()) {
                ParsedBlocks blocks = ParseBlocks(source, "vertex");
                result.VertexSource = TranspileToGLSL(blocks.CommonBlock + "\n" + blocks.StageBlock, 0x8B31 /*GL_VERTEX_SHADER*/, extraDefines);
            }
        }

        // 2. Process Fragment Stage (with FRAGMENT_SHADER defined during recursive reading)
        {
            std::unordered_set<std::string> includedFiles;
            std::unordered_set<std::string> definedMacros = { "FRAGMENT_SHADER" };
            for (const auto& d : extraDefines) {
                size_t eqPos = d.find('=');
                if (eqPos != std::string::npos) {
                    definedMacros.insert(d.substr(0, eqPos));
                } else {
                    definedMacros.insert(d);
                }
            }
            std::string source = ReadFileRecursive(filepath, includedFiles, definedMacros);
            if (!source.empty()) {
                ParsedBlocks blocks = ParseBlocks(source, "fragment");
                result.FragmentSource = TranspileToGLSL(blocks.CommonBlock + "\n" + blocks.StageBlock, 0x8B30 /*GL_FRAGMENT_SHADER*/, extraDefines);
            }
        }

        return result;
    }

    namespace {
        constexpr uint32_t kMaxIncludeDepth = 64;

        std::string ReadFileRecursiveImpl(
            const std::string& filepath,
            std::unordered_set<std::string>& includedFiles,
            std::unordered_set<std::string>& definedMacros,
            uint32_t depth)
        {
            if (depth >= kMaxIncludeDepth) {
                ENG_CORE_ERROR("ShaderPreprocessor: Max include depth ({0}) exceeded at '{1}'", kMaxIncludeDepth, filepath);
                return "";
            }
            if (filepath.empty() || filepath.find('\0') != std::string::npos) {
                ENG_CORE_ERROR("ShaderPreprocessor: Invalid shader include path");
                return "";
            }

            std::string standardizedPath = filepath;
            std::replace(standardizedPath.begin(), standardizedPath.end(), '\\', '/');

            if (includedFiles.find(standardizedPath) != includedFiles.end()) {
                return ""; // Already included, skip to prevent duplication
            }

            std::vector<uint8_t> data = VFS::ReadFile(standardizedPath);
            std::string resolvedPath;
            if (data.empty()) {
                // Try resolving physical path as fallback if not found directly
                resolvedPath = VFS::Resolve(standardizedPath);
                std::replace(resolvedPath.begin(), resolvedPath.end(), '\\', '/');
                if (!resolvedPath.empty() && resolvedPath != standardizedPath) {
                    if (includedFiles.find(resolvedPath) != includedFiles.end()) {
                        return "";
                    }
                    data = VFS::ReadFile(resolvedPath);
                }
            }

            if (data.empty()) {
                ENG_CORE_ERROR("Failed to read shader file: {0}", standardizedPath);
                return "";
            }

            includedFiles.insert(standardizedPath);
            if (!resolvedPath.empty()) {
                includedFiles.insert(resolvedPath);
            }

            std::string source(data.begin(), data.end());
            std::filesystem::path currentPath(standardizedPath);

            std::stringstream ss(source);
            std::string line;
            std::string result;
            result.reserve(source.size());

        struct ConditionalState {
            bool ParentActive;
            bool ConditionMet;
            bool Active;
        };
        std::vector<ConditionalState> condStack;

        // Regex helpers for preprocessor commands (handling optional spaces and inline comments/brackets)
        static const std::regex defineRegex("^\\s*#define\\s+([A-Za-z0-9_]+)");
        static const std::regex undefRegex("^\\s*#undef\\s+([A-Za-z0-9_]+)");
        static const std::regex ifdefRegex("^\\s*#ifdef\\s+([A-Za-z0-9_]+)");
        static const std::regex ifndefRegex("^\\s*#ifndef\\s+([A-Za-z0-9_]+)");
        static const std::regex ifDefinedRegex("^\\s*#if\\s+defined\\s*\\(\\s*([A-Za-z0-9_]+)\\s*\\)");
        static const std::regex ifNotDefinedRegex("^\\s*#if\\s+!defined\\s*\\(\\s*([A-Za-z0-9_]+)\\s*\\)");
        static const std::regex ifDefShortRegex("^\\s*#if\\s+defined\\s+([A-Za-z0-9_]+)");
        static const std::regex ifNotDefShortRegex("^\\s*#if\\s+!defined\\s+([A-Za-z0-9_]+)");
        static const std::regex elseRegex("^\\s*#else\\b");
        static const std::regex endifRegex("^\\s*#endif\\b");
        static const std::regex includeRegex("^\\s*#include\\s*[\"<]([^\">]+)[\">]");

        int lineNumber = 0;
        while (std::getline(ss, line)) {
            ++lineNumber;
            // Trim carriage return from line (Windows line endings)
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }

            bool isActive = condStack.empty() || condStack.back().Active;

            // Fast-path: skip all 11 regexes for non-preprocessor lines (~95%+ of shader source)
            const size_t firstNonWs = line.find_first_not_of(" \t");
            if (firstNonWs == std::string::npos || line[firstNonWs] != '#') {
                if (isActive) {
                    result += line;
                    result += '\n';
                }
                continue;
            }

            std::smatch match;

            if (std::regex_search(line, match, defineRegex)) {
                if (isActive) {
                    definedMacros.insert(match[1].str());
                    result += line + "\n";
                }
            }
            else if (std::regex_search(line, match, undefRegex)) {
                if (isActive) {
                    definedMacros.erase(match[1].str());
                    result += line + "\n";
                }
            }
            else if (std::regex_search(line, match, ifdefRegex) ||
                     std::regex_search(line, match, ifDefinedRegex) ||
                     std::regex_search(line, match, ifDefShortRegex)) {
                bool parentActive = condStack.empty() ? true : condStack.back().Active;
                bool conditionMet = (definedMacros.find(match[1].str()) != definedMacros.end());
                condStack.push_back({ parentActive, conditionMet, parentActive && conditionMet });
            }
            else if (std::regex_search(line, match, ifndefRegex) ||
                     std::regex_search(line, match, ifNotDefinedRegex) ||
                     std::regex_search(line, match, ifNotDefShortRegex)) {
                bool parentActive = condStack.empty() ? true : condStack.back().Active;
                bool conditionMet = (definedMacros.find(match[1].str()) == definedMacros.end());
                condStack.push_back({ parentActive, conditionMet, parentActive && conditionMet });
            }
            else if (std::regex_search(line, match, elseRegex)) {
                if (!condStack.empty()) {
                    auto& top = condStack.back();
                    top.ConditionMet = !top.ConditionMet;
                    top.Active = top.ParentActive && top.ConditionMet;
                }
            }
            else if (std::regex_search(line, match, endifRegex)) {
                if (!condStack.empty()) {
                    condStack.pop_back();
                }
            }
            else if (std::regex_search(line, match, includeRegex)) {
                if (isActive) {
                    std::string includeFile = match[1].str();
                    std::vector<std::string> candidatePaths = {
                        (currentPath.parent_path() / includeFile).lexically_normal().string(),
                        includeFile,
                        "assets/shaders/" + includeFile,
                        "assets/" + includeFile,
                        "Shaders/" + includeFile,
                        "EngineContent/shaders/" + includeFile,
                        "../../Shaders/" + includeFile,
                        "../../../Shaders/" + includeFile,
                        "../Shaders/" + includeFile
                    };

                    std::string includePath = "";
                    for (const auto& candidate : candidatePaths) {
                        std::string p = candidate;
                        std::replace(p.begin(), p.end(), '\\', '/');
                        if (VFS::Exists(p)) {
                            includePath = p;
                            break;
                        }
                    }

                    if (includePath.empty()) {
                        includePath = (currentPath.parent_path() / includeFile).lexically_normal().string();
                        std::replace(includePath.begin(), includePath.end(), '\\', '/');
                    }

                    std::string includeSource = ReadFileRecursiveImpl(includePath, includedFiles, definedMacros, depth + 1);
                    if (includeSource.empty() && includedFiles.find(includePath) == includedFiles.end()) {
                        ENG_CORE_WARN("ShaderPreprocessor: Could not resolve or read include file '{0}' at {1}:{2}", includeFile, includePath, lineNumber);
                    }
                    result += includeSource;
                    result += '\n';
                }
                // Discard #include in inactive blocks
            }
            else {
                if (isActive) {
                    result += line;
                    result += '\n';
                }
            }
        }

        return result;
        }
    } // anonymous namespace

    std::string ShaderPreprocessor::ReadFileRecursive(const std::string& filepath, std::unordered_set<std::string>& includedFiles, std::unordered_set<std::string>& definedMacros) {
        return ReadFileRecursiveImpl(filepath, includedFiles, definedMacros, 0);
    }

    std::string ShaderPreprocessor::TranspileToGLSL(const std::string& source, unsigned int type, const std::vector<std::string>& extraDefines) {
        std::string output = "#version 330 core\n";
        
        // Stage-specific macros and global helper macros
        output += "#define mul(a, b) ((a) * (b))\n";
        
        if (type == 0x8B31) output += "#define VERTEX_SHADER\n";
        else output += "#define FRAGMENT_SHADER\n";

        for (const auto& def : extraDefines) {
            size_t eqPos = def.find('=');
            if (eqPos != std::string::npos) {
                output += "#define " + def.substr(0, eqPos) + " " + def.substr(eqPos + 1) + "\n";
            } else {
                output += "#define " + def + "\n";
            }
        }

        // Strip any existing #version directives from the source to prevent duplicates
        static const std::regex versionRegex(R"(#version\s+.*)");
        std::string transpiled = std::regex_replace(source, versionRegex, "");

        // HLSL to GLSL Type mapping - Reordered to prevent float4 matching float4x4
        static const std::vector<std::pair<std::regex, std::string>> typeReplacements = {
            {std::regex(R"(\bfloat4x4\b)"), "mat4"},
            {std::regex(R"(\bfloat3x3\b)"), "mat3"},
            {std::regex(R"(\bfloat2x2\b)"), "mat2"},
            {std::regex(R"(\bfloat2\b)"), "vec2"},
            {std::regex(R"(\bfloat3\b)"), "vec3"},
            {std::regex(R"(\bfloat4\b)"), "vec4"},
            {std::regex(R"(\bint2\b)"), "ivec2"},
            {std::regex(R"(\bint3\b)"), "ivec3"},
            {std::regex(R"(\bint4\b)"), "ivec4"},
            {std::regex(R"(\buint2\b)"), "uvec2"},
            {std::regex(R"(\buint3\b)"), "uvec3"},
            {std::regex(R"(\buint4\b)"), "uvec4"}
        };

        // HLSL to GLSL Function mapping - matches function calls specifically (e.g. lerp\s*\()
        // so that variable or member names like 'lerp' or 'frac' are not incorrectly renamed to GLSL keywords
        static const std::vector<std::pair<std::regex, std::string>> funcReplacements = {
            {std::regex(R"(\blerp\s*\()"), "mix("},
            {std::regex(R"(\bfrac\s*\()"), "fract("},
            {std::regex(R"(\batan2\s*\()"), "atan("}
        };

        for (const auto& [r, glsl] : typeReplacements) {
            transpiled = std::regex_replace(transpiled, r, glsl);
        }

        for (const auto& [r, glsl] : funcReplacements) {
            transpiled = std::regex_replace(transpiled, r, glsl);
        }

        output += transpiled;
        return output;
    }

}
