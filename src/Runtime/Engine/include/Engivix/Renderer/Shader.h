#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Asset.h"
#include <string>
#include <glm/glm.hpp>
#include <unordered_map>


namespace Engivix {

    class ENGIVIX_API Shader : public Asset
    {
    public:
        Shader() : m_RendererID(0), m_Alive(std::make_shared<bool>(true)) {}
        Shader(const std::string& filepath);
        Shader(const std::string& vertexSrc, const std::string& fragmentSrc);
        ~Shader();

        void Reload(bool async = false);

        void Bind() const;
        void Unbind() const;

        void SetMat4(const std::string& name, const glm::mat4& matrix);
        void SetMat4Array(const std::string& name, const glm::mat4* values, uint32_t count);
        void SetFloat4(const std::string& name, float v0, float v1, float v2, float v3);
        void SetFloat4(const std::string& name, const glm::vec4& value) { SetFloat4(name, value.x, value.y, value.z, value.w); }
        void SetFloat3(const std::string& name, float v0, float v1, float v2);
        void SetFloat3(const std::string& name, const glm::vec3& value) { SetFloat3(name, value.x, value.y, value.z); }
        void SetFloat2(const std::string& name, float v0, float v1);
        void SetFloat2(const std::string& name, const glm::vec2& value) { SetFloat2(name, value.x, value.y); }
        void SetFloat(const std::string& name, float value);
        void SetInt(const std::string& name, int value);
        void SetIntArray(const std::string& name, int* values, uint32_t count);

        unsigned int GetRendererID() const { return m_RendererID; }
        const std::string& GetPath() const { return m_FilePath; }

        bool IsLoaded() const { return m_IsLoaded; }
        bool IsErrorFallback() const { return m_IsErrorFallback; }
        bool HasMaterialBlock() const { return m_HasMaterialBlock; }
        bool HasInstanceMaterialBlock() const { return m_HasInstanceMaterialBlock; }
        void SetHasMaterialBlockForTesting(bool has) { m_HasMaterialBlock = has; }
        void SetHasInstanceMaterialBlockForTesting(bool has) { m_HasInstanceMaterialBlock = has; }

        int GetEstimatedInstructionCount() const { return m_EstimatedInstructionCount; }
        int GetTextureSamplerCount() const { return m_TextureSamplerCount; }

        virtual size_t GetMemoryUsage() const override {
            return sizeof(Shader) + m_FilePath.capacity() + m_UniformLocationCache.size() * 32ULL;
        }

    private:
        int GetUniformLocation(const std::string& name) const;
        unsigned int CompileShader(unsigned int type, const std::string& source);
        void CompileAndLink(const struct ShaderSource& source);
        void LoadErrorFallbackShader(const std::string& reason);

    private:
        unsigned int m_RendererID;
        std::string m_FilePath;
        mutable std::unordered_map<std::string, int> m_UniformLocationCache;
        bool m_IsLoaded = false;
        bool m_IsErrorFallback = false;
        bool m_HasMaterialBlock = false;
        bool m_HasInstanceMaterialBlock = false;
        int m_EstimatedInstructionCount = 0;
        int m_TextureSamplerCount = 0;
        std::shared_ptr<bool> m_Alive;
    };
}
