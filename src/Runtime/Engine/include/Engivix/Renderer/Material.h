#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Core/UUID.h"
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>
#include <vector>
#include <memory>
#include <mutex>

namespace Engivix {

    enum class EMaterialDomain {
        Surface = 0,
        DeferredDecal,
        LightFunction,
        PostProcess,
        UserInterface
    };

    enum class EBlendMode {
        Opaque = 0,
        Masked,
        Translucent,
        Additive,
        Modulate
    };

    enum class EShadingModel {
        DefaultLit = 0,
        Unlit,
        Subsurface,
        ClearCoat,
        TwoSidedFoliage
    };

    struct MaterialProperties {
        EMaterialDomain Domain = EMaterialDomain::Surface;
        EBlendMode BlendMode = EBlendMode::Opaque;
        EShadingModel ShadingModel = EShadingModel::DefaultLit;
        bool TwoSided = false;
        bool IsThinSurface = false;
        bool UseMaterialAttributes = false;
        bool EnableGPWire = false;
        bool CastRayTracedShadows = true;

        // Advanced
        float OpacityMaskClipValue = 0.5f;
        bool TwoSidedSeparatePass = false;
        bool CastContactShadows = false;
        bool DitheredLOD = false;
        bool DitherOpacityMask = false;

        // Transparency / Translucency
        int TranslucencyLightingMode = 0; // 0: Volumetric NonDirectional, 1: Surface
        float RefractionDepthBias = 0.0f;
        bool SeparateTranslucency = true;
        bool DisableDepthTest = false;
        bool WriteDepthPass = false;
    };

    struct MaterialPropertyOverrides {
        bool bOverride_Domain = false;
        bool bOverride_BlendMode = false;
        bool bOverride_ShadingModel = false;
        bool bOverride_TwoSided = false;
        bool bOverride_IsThinSurface = false;
        bool bOverride_UseMaterialAttributes = false;
        bool bOverride_EnableGPWire = false;
        bool bOverride_CastRayTracedShadows = false;

        // Advanced
        bool bOverride_OpacityMaskClipValue = false;
        bool bOverride_TwoSidedSeparatePass = false;
        bool bOverride_CastContactShadows = false;
        bool bOverride_DitheredLOD = false;
        bool bOverride_DitherOpacityMask = false;

        // Transparency / Translucency
        bool bOverride_TranslucencyLightingMode = false;
        bool bOverride_RefractionDepthBias = false;
        bool bOverride_SeparateTranslucency = false;
        bool bOverride_DisableDepthTest = false;
        bool bOverride_WriteDepthPass = false;

        [[nodiscard]] bool HasAnyOverrides() const {
            return bOverride_Domain || bOverride_BlendMode || bOverride_ShadingModel ||
                   bOverride_TwoSided || bOverride_IsThinSurface || bOverride_UseMaterialAttributes ||
                   bOverride_EnableGPWire || bOverride_CastRayTracedShadows ||
                   bOverride_OpacityMaskClipValue || bOverride_TwoSidedSeparatePass ||
                   bOverride_CastContactShadows || bOverride_DitheredLOD || bOverride_DitherOpacityMask ||
                   bOverride_TranslucencyLightingMode || bOverride_RefractionDepthBias ||
                   bOverride_SeparateTranslucency || bOverride_DisableDepthTest || bOverride_WriteDepthPass;
        }
    };

    struct MaterialParameter {
        enum class Type { Scalar, Vector2, Vector3, Vector4, Color, Texture, Bool };

        std::string Name;
        Type ParamType = Type::Scalar;

        float Scalar = 0.0f;
        glm::vec4 Vector = {};
        AssetHandle Texture = 0;
        bool Bool = false;

        bool IsOverride = false;
        mutable std::string UniformName;

        const std::string& GetUniformName(const std::string& fallbackKey = "") const {
            if (UniformName.empty()) {
                const std::string& baseName = !Name.empty() ? Name : fallbackKey;
                UniformName = "u_" + baseName;
            }
            return UniformName;
        }
    };

    struct MaterialParameterUniform {
        std::string Name;
        std::string Type; // "float", "float2", "float3", "float4"
        uint32_t Offset = 0; // Byte offset in constant buffer
        uint32_t Size = 0;   // Byte size
        glm::vec4 DefaultValue{0.0f};
    };

    struct MaterialParameterLayout {
        std::vector<MaterialParameterUniform> Uniforms;
        uint32_t TotalSize = 0; // Aligned to 16 bytes for HLSL cbuffer

        [[nodiscard]] const MaterialParameterUniform* FindUniform(std::string_view name) const noexcept {
            for (const auto& u : Uniforms) {
                if (u.Name == name) return &u;
            }
            return nullptr;
        }
    };

    struct ENGIVIX_API MaterialData {
        std::unordered_map<std::string, MaterialParameter> Parameters;
        EBlendMode BlendMode = EBlendMode::Opaque;
        EShadingModel ShadingModel = EShadingModel::DefaultLit;
        bool TwoSided = false;
        int InstructionCount = 0;
        int TextureCount = 0;

        MaterialData() { SetDefaults(); }

        void SetDefaults();

        void SetScalar(const std::string& name, float v);
        void SetVector2(const std::string& name, const glm::vec2& v);
        void SetVector3(const std::string& name, const glm::vec3& v);
        void SetVector4(const std::string& name, const glm::vec4& v);
        void SetColor(const std::string& name, const glm::vec4& v);
        void SetTexture(const std::string& name, AssetHandle h);
        void SetBool(const std::string& name, bool v);

        [[nodiscard]] float        GetScalar(const std::string& name, float def = 0.0f) const;
        [[nodiscard]] glm::vec2    GetVector2(const std::string& name, const glm::vec2& def = {}) const;
        [[nodiscard]] glm::vec3    GetVector3(const std::string& name, const glm::vec3& def = {}) const;
        [[nodiscard]] glm::vec4    GetVector4(const std::string& name, const glm::vec4& def = {}) const;
        [[nodiscard]] glm::vec4    GetColor(const std::string& name, const glm::vec4& def = {}) const;
        [[nodiscard]] AssetHandle  GetTexture(const std::string& name) const;
        [[nodiscard]] bool         GetBool(const std::string& name, bool def = false) const;
        [[nodiscard]] bool         HasParameter(const std::string& name) const;
    };

    inline void MaterialData::SetScalar(const std::string& name, float v) {
        auto& p = Parameters[name]; p.Name = name; p.ParamType = MaterialParameter::Type::Scalar; p.Scalar = v;
    }
    inline void MaterialData::SetVector2(const std::string& name, const glm::vec2& v) {
        auto& p = Parameters[name]; p.Name = name; p.ParamType = MaterialParameter::Type::Vector2; p.Vector = {v.x, v.y, 0.0f, 0.0f};
    }
    inline void MaterialData::SetVector3(const std::string& name, const glm::vec3& v) {
        auto& p = Parameters[name]; p.Name = name; p.ParamType = MaterialParameter::Type::Vector3; p.Vector = {v.x, v.y, v.z, 0.0f};
    }
    inline void MaterialData::SetVector4(const std::string& name, const glm::vec4& v) {
        auto& p = Parameters[name]; p.Name = name; p.ParamType = MaterialParameter::Type::Vector4; p.Vector = v;
    }
    inline void MaterialData::SetColor(const std::string& name, const glm::vec4& v) {
        auto& p = Parameters[name]; p.Name = name; p.ParamType = MaterialParameter::Type::Color; p.Vector = v;
    }
    inline void MaterialData::SetTexture(const std::string& name, AssetHandle h) {
        auto& p = Parameters[name]; p.Name = name; p.ParamType = MaterialParameter::Type::Texture; p.Texture = h;
    }
    inline void MaterialData::SetBool(const std::string& name, bool v) {
        auto& p = Parameters[name]; p.Name = name; p.ParamType = MaterialParameter::Type::Bool; p.Bool = v; p.Scalar = v ? 1.0f : 0.0f;
    }

    inline float MaterialData::GetScalar(const std::string& name, float def) const {
        auto it = Parameters.find(name);
        return (it != Parameters.end() && it->second.ParamType == MaterialParameter::Type::Scalar) ? it->second.Scalar : def;
    }
    inline glm::vec2 MaterialData::GetVector2(const std::string& name, const glm::vec2& def) const {
        auto it = Parameters.find(name);
        return (it != Parameters.end() && it->second.ParamType == MaterialParameter::Type::Vector2)
            ? glm::vec2(it->second.Vector.x, it->second.Vector.y) : def;
    }
    inline glm::vec3 MaterialData::GetVector3(const std::string& name, const glm::vec3& def) const {
        auto it = Parameters.find(name);
        auto t = it != Parameters.end() ? it->second.ParamType : MaterialParameter::Type::Scalar;
        if (it == Parameters.end()) return def;
        if (t == MaterialParameter::Type::Vector3 || t == MaterialParameter::Type::Color)
            return {it->second.Vector.x, it->second.Vector.y, it->second.Vector.z};
        return def;
    }
    inline glm::vec4 MaterialData::GetVector4(const std::string& name, const glm::vec4& def) const {
        auto it = Parameters.find(name);
        return (it != Parameters.end() && (it->second.ParamType == MaterialParameter::Type::Vector4 || it->second.ParamType == MaterialParameter::Type::Color))
            ? it->second.Vector : def;
    }
    inline glm::vec4 MaterialData::GetColor(const std::string& name, const glm::vec4& def) const {
        auto it = Parameters.find(name);
        return (it != Parameters.end() && (it->second.ParamType == MaterialParameter::Type::Color || it->second.ParamType == MaterialParameter::Type::Vector4))
            ? it->second.Vector : def;
    }
    inline AssetHandle MaterialData::GetTexture(const std::string& name) const {
        auto it = Parameters.find(name);
        return (it != Parameters.end() && it->second.ParamType == MaterialParameter::Type::Texture) ? it->second.Texture : AssetHandle(0);
    }
    inline bool MaterialData::GetBool(const std::string& name, bool def) const {
        auto it = Parameters.find(name);
        if (it != Parameters.end()) {
            if (it->second.ParamType == MaterialParameter::Type::Bool) return it->second.Bool;
            if (it->second.ParamType == MaterialParameter::Type::Scalar) return it->second.Scalar > 0.5f;
        }
        return def;
    }
    inline bool MaterialData::HasParameter(const std::string& name) const {
        return Parameters.find(name) != Parameters.end();
    }

    struct ENGIVIX_API MaterialRenderProxy {
        uint32_t EffectiveRevision = 0;
        MaterialProperties Properties;
        MaterialData Data;
        MaterialParameterLayout ParameterLayout;
        uint64_t StaticKey = 0;
        std::string CompiledHLSL;
        std::vector<uint8_t> ParameterBuffer;
        bool IsValid = false;

        [[nodiscard]] float        GetScalar(const std::string& n, float def = 0.0f) const { return Data.GetScalar(n, def); }
        [[nodiscard]] glm::vec2    GetVector2(const std::string& n, const glm::vec2& def = {}) const { return Data.GetVector2(n, def); }
        [[nodiscard]] glm::vec3    GetVector3(const std::string& n, const glm::vec3& def = {}) const { return Data.GetVector3(n, def); }
        [[nodiscard]] glm::vec4    GetVector4(const std::string& n, const glm::vec4& def = {}) const { return Data.GetVector4(n, def); }
        [[nodiscard]] glm::vec4    GetColor(const std::string& n, const glm::vec4& def = {}) const { return Data.GetColor(n, def); }
        [[nodiscard]] AssetHandle  GetTexture(const std::string& n) const { return Data.GetTexture(n); }
        [[nodiscard]] bool         GetBool(const std::string& n, bool def = false) const { return Data.GetBool(n, def); }
        [[nodiscard]] bool         HasParameter(const std::string& n) const { return Data.HasParameter(n); }
    };

    class ENGIVIX_API MaterialAsset : public Asset {
    public:
        MaterialProperties Properties;
        MaterialPropertyOverrides PropertyOverrides;
        MaterialData Data;

        AssetHandle ShaderHandle = 0;
        AssetHandle ParentMaterial = 0;
        uint32_t Revision = 0;

        MaterialParameterLayout ParameterLayout;
        uint64_t StaticKey = 0;
        std::string CompiledHLSL;

        void PackParameters(uint8_t* outBuffer, size_t bufferSize) const;
        std::vector<uint8_t> BuildParameterBuffer() const;

        void InvalidateRenderProxy();
        [[nodiscard]] const MaterialRenderProxy& GetRenderProxy() const;
        [[nodiscard]] uint32_t      GetEffectiveRevision(int maxDepth = 16) const;
        [[nodiscard]] AssetHandle   GetShaderHandle(int maxDepth = 16) const;
        [[nodiscard]] MaterialAsset GetEffectiveMaterial(int maxDepth = 16) const;
        [[nodiscard]] const MaterialAsset& GetResolvedEffectiveMaterial(int maxDepth = 16) const;

        // Delegate to MaterialData (or RenderProxy when instance)
        void SetScalar(const std::string& name, float v)            { Data.SetScalar(name, v); Revision++; InvalidateRenderProxy(); }
        void SetVector2(const std::string& name, const glm::vec2& v){ Data.SetVector2(name, v); Revision++; InvalidateRenderProxy(); }
        void SetVector3(const std::string& name, const glm::vec3& v){ Data.SetVector3(name, v); Revision++; InvalidateRenderProxy(); }
        void SetVector4(const std::string& name, const glm::vec4& v){ Data.SetVector4(name, v); Revision++; InvalidateRenderProxy(); }
        void SetColor(const std::string& name, const glm::vec4& v)  { Data.SetColor(name, v); Revision++; InvalidateRenderProxy(); }
        void SetTexture(const std::string& name, AssetHandle h)     { Data.SetTexture(name, h); Revision++; InvalidateRenderProxy(); }
        void SetBool(const std::string& name, bool v)               { Data.SetBool(name, v); Revision++; InvalidateRenderProxy(); }

        [[nodiscard]] float        GetScalar(const std::string& n, float def = 0.0f) const {
            if (ParentMaterial != 0) return GetRenderProxy().GetScalar(n, def);
            return Data.GetScalar(n, def);
        }
        [[nodiscard]] glm::vec2    GetVector2(const std::string& n, const glm::vec2& def = {}) const {
            if (ParentMaterial != 0) return GetRenderProxy().GetVector2(n, def);
            return Data.GetVector2(n, def);
        }
        [[nodiscard]] glm::vec3    GetVector3(const std::string& n, const glm::vec3& def = {}) const {
            if (ParentMaterial != 0) return GetRenderProxy().GetVector3(n, def);
            return Data.GetVector3(n, def);
        }
        [[nodiscard]] glm::vec4    GetVector4(const std::string& n, const glm::vec4& def = {}) const {
            if (ParentMaterial != 0) return GetRenderProxy().GetVector4(n, def);
            return Data.GetVector4(n, def);
        }
        [[nodiscard]] glm::vec4    GetColor(const std::string& n, const glm::vec4& def = {}) const {
            if (ParentMaterial != 0) return GetRenderProxy().GetColor(n, def);
            return Data.GetColor(n, def);
        }
        [[nodiscard]] AssetHandle  GetTexture(const std::string& n) const {
            if (ParentMaterial != 0) return GetRenderProxy().GetTexture(n);
            return Data.GetTexture(n);
        }
        [[nodiscard]] bool         GetBool(const std::string& n, bool def = false) const {
            if (ParentMaterial != 0) return GetRenderProxy().GetBool(n, def);
            return Data.GetBool(n, def);
        }
        [[nodiscard]] bool         HasParameter(const std::string& n) const {
            if (ParentMaterial != 0) return GetRenderProxy().HasParameter(n);
            return Data.HasParameter(n);
        }

        [[nodiscard]] int          GetInstructionCount() const { return Data.InstructionCount; }
        void                       SetInstructionCount(int c)  { Data.InstructionCount = c; }
        [[nodiscard]] int          GetTextureCount() const     { return Data.TextureCount; }
        void                       SetTextureCount(int c)      { Data.TextureCount = c; }

        MaterialAsset() : m_ProxyMutex(std::make_unique<std::mutex>()) {}
        MaterialAsset(const MaterialAsset& other);
        MaterialAsset& operator=(const MaterialAsset& other);

        virtual size_t GetMemoryUsage() const override;

    private:
        MaterialAsset ResolveMaterialHierarchy(int maxDepth = 16) const;

        mutable MaterialRenderProxy m_RenderProxy;
        mutable std::shared_ptr<MaterialAsset> m_ResolvedEffectiveMaterial;
        mutable std::unique_ptr<std::mutex> m_ProxyMutex;
    };

    inline MaterialAsset MergeMaterial(const MaterialAsset& parent, const MaterialAsset& instance) {
        MaterialAsset result;
        result.Handle = instance.Handle;
        result.Revision = instance.Revision;

        // Base properties inherited from parent
        result.Properties = parent.Properties;

        // Apply instance property overrides where explicitly requested
        const auto& o = instance.PropertyOverrides;
        if (o.bOverride_Domain)                   result.Properties.Domain = instance.Properties.Domain;
        if (o.bOverride_BlendMode)                result.Properties.BlendMode = instance.Properties.BlendMode;
        if (o.bOverride_ShadingModel)             result.Properties.ShadingModel = instance.Properties.ShadingModel;
        if (o.bOverride_TwoSided)                 result.Properties.TwoSided = instance.Properties.TwoSided;
        if (o.bOverride_IsThinSurface)            result.Properties.IsThinSurface = instance.Properties.IsThinSurface;
        if (o.bOverride_UseMaterialAttributes)     result.Properties.UseMaterialAttributes = instance.Properties.UseMaterialAttributes;
        if (o.bOverride_EnableGPWire)             result.Properties.EnableGPWire = instance.Properties.EnableGPWire;
        if (o.bOverride_CastRayTracedShadows)     result.Properties.CastRayTracedShadows = instance.Properties.CastRayTracedShadows;

        if (o.bOverride_OpacityMaskClipValue)     result.Properties.OpacityMaskClipValue = instance.Properties.OpacityMaskClipValue;
        if (o.bOverride_TwoSidedSeparatePass)     result.Properties.TwoSidedSeparatePass = instance.Properties.TwoSidedSeparatePass;
        if (o.bOverride_CastContactShadows)       result.Properties.CastContactShadows = instance.Properties.CastContactShadows;
        if (o.bOverride_DitheredLOD)              result.Properties.DitheredLOD = instance.Properties.DitheredLOD;
        if (o.bOverride_DitherOpacityMask)        result.Properties.DitherOpacityMask = instance.Properties.DitherOpacityMask;

        if (o.bOverride_TranslucencyLightingMode) result.Properties.TranslucencyLightingMode = instance.Properties.TranslucencyLightingMode;
        if (o.bOverride_RefractionDepthBias)      result.Properties.RefractionDepthBias = instance.Properties.RefractionDepthBias;
        if (o.bOverride_SeparateTranslucency)     result.Properties.SeparateTranslucency = instance.Properties.SeparateTranslucency;
        if (o.bOverride_DisableDepthTest)         result.Properties.DisableDepthTest = instance.Properties.DisableDepthTest;
        if (o.bOverride_WriteDepthPass)           result.Properties.WriteDepthPass = instance.Properties.WriteDepthPass;

        // Result preserves the instance's override flags
        result.PropertyOverrides = instance.PropertyOverrides;

        // Start with parent data/parameters and override
        result.Data = parent.Data;
        result.Data.BlendMode = result.Properties.BlendMode;
        result.Data.ShadingModel = result.Properties.ShadingModel;
        result.Data.TwoSided = result.Properties.TwoSided;
        result.Data.SetScalar("OpacityMaskClipValue", result.Properties.OpacityMaskClipValue);
        result.Data.InstructionCount = instance.Data.InstructionCount > 0 ? instance.Data.InstructionCount : parent.Data.InstructionCount;
        result.Data.TextureCount = instance.Data.TextureCount > 0 ? instance.Data.TextureCount : parent.Data.TextureCount;

        for (const auto& [name, param] : instance.Data.Parameters) {
            if (param.IsOverride || !parent.Data.HasParameter(name)) {
                result.Data.Parameters[name] = param;
            }
        }
        result.ShaderHandle = parent.ShaderHandle ? parent.ShaderHandle : instance.ShaderHandle;
        result.ParentMaterial = instance.ParentMaterial;
        result.ParameterLayout = parent.ParameterLayout;
        result.CompiledHLSL = parent.CompiledHLSL;

        // Permutation key: incorporate any static switch overrides (order-independent XOR combine)
        uint64_t instKey = parent.StaticKey;
        for (const auto& [name, param] : instance.Data.Parameters) {
            if (param.ParamType == MaterialParameter::Type::Bool && param.IsOverride) {
                uint64_t h = 0xcbf29ce484222325ULL;
                for (unsigned char c : name) {
                    h ^= static_cast<uint64_t>(c);
                    h *= 0x100000001b3ULL;
                }
                h ^= param.Bool ? 0x9e3779b97f4a7c15ULL : 0x517cc1b727220a95ULL;
                instKey ^= h;
            }
        }
        result.StaticKey = instKey;
        result.InvalidateRenderProxy();
        return result;
    }
}