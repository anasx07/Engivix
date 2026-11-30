#pragma once
#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace Engivix {

    struct ShaderSource {
        std::string VertexSource;
        std::string FragmentSource;
    };

    class ENGIVIX_API ShaderPreprocessor {
    public:
        static ShaderSource Preprocess(const std::string& filepath, const std::vector<std::string>& extraDefines = {});
        static std::string TranspileToGLSL(const std::string& source, unsigned int type, const std::vector<std::string>& extraDefines = {});
        
    private:
        static std::string ReadFileRecursive(const std::string& filepath, std::unordered_set<std::string>& includedFiles, std::unordered_set<std::string>& definedMacros);
    };

}
