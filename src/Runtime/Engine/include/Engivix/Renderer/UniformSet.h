#pragma once
#include <string>
#include <vector>
#include <glm/glm.hpp>

namespace Engivix {

    struct RDUniform {
        enum class Type { Scalar, Vector2, Vector3, Vector4, Color, Texture };

        std::string Name;
        Type UniformType = Type::Scalar;

        float Scalar = 0.0f;
        glm::vec4 Vector = {};
        uint64_t TextureHandle = 0;
        uint32_t BindingSlot = 0;
    };

    class UniformSet {
    public:
        UniformSet() = default;

        void AddUniform(const RDUniform& uniform) {
            m_Uniforms.push_back(uniform);
        }

        const std::vector<RDUniform>& GetUniforms() const { return m_Uniforms; }

        void Clear() { m_Uniforms.clear(); }

    private:
        std::vector<RDUniform> m_Uniforms;
    };

} // namespace Engivix
