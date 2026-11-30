#pragma once
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Core/UUID.h"
#include <glm/glm.hpp>
#include <memory>
#include <vector>
#include <array>
#include <unordered_set>

namespace Engivix {

    class TextureCube;
    class Texture2D;
    class Scene;
    struct SkySphereComponent;

    struct DirectionalLight {
        glm::vec3 Direction;
        glm::vec3 Color;
        float Intensity;
        float SpecularScale = 1.0f;
        bool CastLightShafts = true;
        float LightShaftDensity = 0.84f;
        float LightShaftWeight = 0.58f;
        float LightShaftDecay = 0.97f;
        float LightShaftExposure = 0.4f;
        float VolumetricFogScattering = 1.0f;
    };

    struct PointLight {
        glm::vec3 Position;
        glm::vec3 Color;
        float Intensity;
        float Radius;
        float Falloff;
        int CastShadows = 0;
        int ShadowMapIndex = -1;
    };

    using Material = MaterialData;

    ENGIVIX_API MaterialData ToRuntimeMaterial(const MaterialAsset& asset);

    struct InstanceData {
        glm::mat4 Transform;
        glm::mat4 PrevTransform;
        int EntityID;
        float Pad[3]; // Align stride to 144 bytes (multiple of 16)
    };

    struct GPUDirLight {
        glm::vec4 Direction; // Direction in xyz, Intensity in w
        glm::vec4 Color;     // Color in rgb, Padding in w
    };

    struct GPUPointLight {
        glm::vec4 Position;  // Position in xyz, Intensity in w
        glm::vec4 Color;     // Color in rgb, Radius in w
        glm::vec4 Parameters; // Falloff in x, CastShadows in y, ShadowMapIndex in z, Padding in w
    };

    struct GPUMaterialBlock {
        glm::vec4 AlbedoColor;
        glm::vec4 EmissiveColor; // EmissiveColor in xyz, Opacity in w
        glm::vec4 PBRParameters;  // Metallic in x, Roughness in y, Specular in z, NormalScale in w
        glm::vec4 UVTransform;    // UVScale in xy, UVOffset in zw
        glm::vec4 AdvancedParams; // EmissiveIntensity in x, TwoSided in y, OpacityMaskClipValue in z, Unlit in w
        
        // Map toggles
        int UseAlbedoMap = 0;
        int UseNormalMap = 0;
        int UseMetallicMap = 0;
        int UseRoughnessMap = 0;
        int UseAOMap = 0;
        int UseEmissiveMap = 0;
        int UseORMMap = 0;
        int BlendMode = 0;
    };
    static_assert(sizeof(GPUMaterialBlock) == 112, "GPUMaterialBlock must be 112 bytes for std140 layout");

    struct GPUInstanceMaterial {
        glm::vec4 AlbedoColor;     // xyz = rgb, w = opacity
        glm::vec4 PBRParameters;   // x = metallic, y = roughness, z = specular, w = normalScale
        glm::vec4 EmissiveColor;   // xyz = emissive rgb, w = emissiveIntensity
        glm::vec4 UVTransform;     // xy = uvScale, zw = uvOffset
    };
    static_assert(sizeof(GPUInstanceMaterial) == 64, "GPUInstanceMaterial must be 64 bytes for std140 layout");

    ENGIVIX_API GPUInstanceMaterial ToGPUInstanceMaterial(const MaterialData& material);
    ENGIVIX_API bool CanBatchMaterial(Shader* shader, const MaterialData& a, const MaterialData& b);

    struct QueuedMeshCommand {
        Ref<Mesh> MeshRef;
        AssetHandle MeshHandle = 0;
        AssetHandle ShaderHandle = 0;
        uint32_t ShaderID = 0;
        uint64_t MaterialID = 0;
        Material MaterialInstance;
        InstanceData Instance;
        float SortDistance = 0.0f;
        EBlendMode BlendMode = EBlendMode::Opaque;
    };

    struct GPUCameraData {
        glm::mat4 ViewProjection;
        glm::mat4 View;
        glm::mat4 Projection;
        glm::mat4 InvViewProjection;
        glm::mat4 PrevViewProjection;
        glm::mat4 UnjitteredViewProjection;
        glm::mat4 PrevUnjitteredViewProjection;
        glm::vec4 CameraPos; // CameraPos in xyz, Padding in w
    };

    struct GPULightData {
        GPUDirLight DirLights[4];
        GPUPointLight PointLights[16];
        glm::mat4 LightSpaceMatrix;
        glm::mat4 LightSpaceMatrices[4];
        glm::vec4 CascadeSplits;
        glm::vec4 CascadeRadii;
        glm::vec4 CascadeZFar;
        int DirLightCount;
        int PointLightCount;
        int ShadowEnabled;
        int CascadeCount;
        int ShadowPCFSamples;
        float ShadowBias;
        int Padding[2];
    };

    struct GPUSkyData {
        glm::vec4 RayleighScattering; // RayleighScattering in xyz, RayleighScaleHeight in w
        glm::vec4 MieParameters;      // MieScattering in x, MieScaleHeight in y, MieDirectionalG in z, Padding in w
        glm::vec4 AtmosphereRadius;   // PlanetRadius in x, AtmosphereRadius in y, SunIntensity in z, IBLIntensity in w
        glm::vec4 SkyTint;            // SkyTint in xyz, clouds density in w
        glm::vec4 HorizonTint;        // HorizonTint in xyz, clouds height in w
        glm::vec4 CloudsColorAndSpeed;// CloudsColor in xyz, clouds speed in w
        int UseReflectionProbe;
        int IBLEnabled;
        int Padding[2];
    };

    class ENGIVIX_API Renderer3D {
    public:
        static void Init();
        static void Shutdown();
        static bool IsInitialized();
        static void ReloadShaders();
        static void InvalidateShaderCache(uint32_t programID = 0);
        static uint32_t GetBoundShaderID();
        static bool IsGlobalUploaded(uint32_t programID);
        static void InitForTesting();
        static void SetBoundShaderIDForTesting(uint32_t id);
        static void MarkGlobalUploadedForTesting(uint32_t programID);
        static void RegisterInstancedVAOForTesting(uint32_t vao);

        static void CaptureReflectionProbe(const glm::vec3& position, Scene* scene, Ref<TextureCube>& outCubemap);

        static void BeginScene(const glm::mat4& view, const glm::mat4& projection, const glm::mat4& unjitteredProjection = glm::mat4(1.0f), const std::vector<DirectionalLight>& dirLights = {}, const std::vector<PointLight>& pointLights = {}, bool isOverlay = false);
        static void EndScene();

        static void SetShadowData(const glm::mat4& lightSpaceMatrix, uint32_t shadowMapTex);
        static void SetWireframeMode(bool enabled);
        static bool IsWireframeMode();
        static void SetUnlit(bool unlit);
        static bool IsUnlit();
        static AssetHandle GetDefaultGridTextureHandle();
        static void SetShaderComplexityMode(bool enabled);
        static bool IsShaderComplexityMode();
        static glm::vec4 CalculateShaderComplexityColor(const Material& material, uint32_t shaderID = 0, const Shader* shader = nullptr);
        static void SetTonemapOutput(bool enabled);
        static bool IsTonemapOutput();
        static void SetCSMData(const std::array<glm::mat4, 4>& lightMatrices,
                               const std::array<float, 4>& splits,
                               const std::array<uint32_t, 4>& textures,
                               const std::array<float, 4>& radii = { 20.0f, 20.0f, 20.0f, 20.0f },
                               const std::array<float, 4>& zFar = { 300.0f, 300.0f, 300.0f, 300.0f },
                               int cascadeCount = 4);
        static void SetCSMCascadeCount(int count);
        static int GetCSMCascadeCount();
        static void SetLODBias(float bias);
        static float GetLODBias();
        static glm::mat4 GetViewMatrix();
        static glm::vec3 GetSunDirection();
        static glm::vec3 GetSunColor();
        static const DirectionalLight* GetPrimaryDirectionalLight();
        static void SetPointLightShadowData(const std::vector<Ref<TextureCube>>& shadowMaps);
        static Ref<Mesh> GetCubeMesh();
        static Ref<Mesh> GetSphereMesh();
        static Ref<Mesh> GetConeMesh();
        static Ref<Mesh> GetCylinderMesh();
        static Ref<Mesh> GetTorusMesh();
        static Ref<Mesh> GetGizmoTorusMesh();

        static void DrawSkySphere();
        static void SetEnvironment(const SkySphereComponent& skySphere);
        static void SetReflectionProbe(Ref<TextureCube> probe);
        static void DrawMesh(AssetHandle mesh, const glm::mat4& transform, const Material& material, AssetHandle shader = 0, int entityID = -1);
        static void DrawMeshDirect(const Ref<Mesh>& mesh, const glm::mat4& transform, const Material& material, AssetHandle shader = 0, int entityID = -1);
        static void DrawCube(const glm::mat4& transform, const Material& material, AssetHandle shader = 0, int entityID = -1);
        static void DrawCone(const glm::mat4& transform, const Material& material, AssetHandle shader = 0, int entityID = -1);
        static void DrawCylinder(const glm::mat4& transform, const Material& material, AssetHandle shader = 0, int entityID = -1);
        static void DrawTorus(const glm::mat4& transform, const Material& material, AssetHandle shader = 0, int entityID = -1);
        static void DrawCubeDirect(const glm::mat4& transform);
        static void DrawMeshInstanced(AssetHandle mesh, const std::vector<glm::mat4>& transforms, const Material& material, AssetHandle shader, const std::vector<int>& entityIDs);
        static void DrawGrid();
        static void DrawLine(const glm::vec3& start, const glm::vec3& end, const glm::vec4& color = glm::vec4(1.0f));

        // Deferred rendering
        static void InitDeferred();
        static bool IsDeferredAvailable();
        static AssetHandle GetDefaultMeshShaderHandle();
        static void GeometryPass(const std::vector<struct DrawCommand>& commands);
        static void LightingPass(const std::vector<struct DrawCommand>& commands);

        // Draw all meshes depth-only (pre-pass for early-Z rejection in main pass)
        static void DepthPrePass(const std::vector<struct DrawCommand>& commands);
        
        static void OpaquePass(const std::vector<struct DrawCommand>& commands, bool customOnly = false);
        static void CustomOpaquePass(const std::vector<struct DrawCommand>& commands);
        static void TransparentPass(const std::vector<struct DrawCommand>& commands);
        static void RenderBatch(const Ref<Mesh>& mesh, Shader* shader, const std::vector<InstanceData>& instances, const std::vector<GPUInstanceMaterial>* instanceMaterials = nullptr, uint32_t submeshIndex = 0, bool hasSubmesh = false);
        static void UnregisterInstancedVAO(uint32_t vao);
        static bool IsVAOInstanced(uint32_t vao);

        struct Statistics {
            uint32_t DrawCalls = 0;
            uint32_t Instances = 0;
        };
        static Statistics GetStats();
        static void ResetStats();

        // Render queue management & instanced batching
        static void Flush();
        static size_t GetQueuedDrawCommandCount();
        static uint64_t ComputeMaterialID(AssetHandle materialHandle, const Material& material);
        static void SubmitQueuedCommands(std::vector<QueuedMeshCommand>& commands);

        // G-Buffer Optimization Helpers (Octahedral Normal Encoding & Depth Reconstruction)
        static glm::vec2 EncodeNormalOctahedron(const glm::vec3& n);
        static glm::vec3 DecodeNormalOctahedron(const glm::vec2& f);
        static glm::vec3 ReconstructWorldPosition(const glm::vec2& uv, float depth, const glm::mat4& invViewProj);

        static float GetCurrentTime();
        static float GetPrevTime();
        static void SetCustomTime(float currentTime, float prevTime);

    private:
         struct Renderer3DData {
            AssetHandle DefaultMeshShaderHandle = 0;
            Ref<Shader> MeshShader;
            Ref<Shader> SkySphereShader;
            Ref<Shader> GridShader;
            Ref<Shader> DepthPrePassShader;
            Ref<Shader> DeferredGeometryShader;
            Ref<Shader> DeferredLightingShader;
            Ref<Shader> LineShader;
            Ref<Mesh> CubeMesh;
            Ref<Mesh> SphereMesh;
            Ref<Mesh> ConeMesh;
            Ref<Mesh> CylinderMesh;
            Ref<Mesh> TorusMesh;
            Ref<Mesh> GizmoTorusMesh;

            unsigned int QuadVAO = 0;
            unsigned int QuadVBO = 0;

            unsigned int LineVAO = 0;
            unsigned int LineVBO = 0;

            std::vector<DirectionalLight> DirectionalLights;
            std::vector<PointLight> PointLights;
            
            glm::mat4 View;
            glm::mat4 Projection;
            glm::vec3 CameraPosition;

            glm::mat4 ShadowLightSpaceMatrix = glm::mat4(1.0f);
            uint32_t ShadowMapTexture = 0;

            // CSM
            std::array<glm::mat4, 4> CSMLightMatrices;
            std::array<float, 4> CSMSplits;
            std::array<uint32_t, 4> CSMTextures;
            std::array<float, 4> CSMRadii = { 20.0f, 20.0f, 20.0f, 20.0f };
            std::array<float, 4> CSMZFar = { 300.0f, 300.0f, 300.0f, 300.0f };
            int CSMEnabled = 0;
            int CSMCascadeCount = 4;

            // Point Light Shadows
            std::vector<Ref<TextureCube>> PointShadowMaps;

            // Procedural Sky / IBL
            glm::vec3 RayleighScattering = { 5.5e-6f, 13.0e-6f, 22.4e-6f };
            float RayleighScaleHeight = 8000.0f;
            float MieScattering = 21e-6f;
            float MieScaleHeight = 1200.0f;
            float MieDirectionalG = 0.758f;
            float PlanetRadius = 6360000.0f;
            float AtmosphereRadius = 6420000.0f;
            float SunIntensity = 20.0f;
            glm::vec3 SkyTint = { 1.0f, 1.0f, 1.0f };
            glm::vec3 HorizonTint = { 1.0f, 1.0f, 1.0f };
            float CloudsDensity = 0.2f;
            float CloudsHeight = 2500.0f;
            float CloudsSpeed = 0.05f;
            glm::vec3 CloudsColor = { 1.0f, 1.0f, 1.0f };
            Ref<TextureCube> ActiveReflectionProbe;

            bool WireframeMode = false;
            bool UnlitMode = false;
            bool ShaderComplexityMode = false;
            bool TonemapOutput = false;

            // State caching: avoid redundant GL calls per entity
            uint32_t BoundShaderID = 0;
            std::unordered_set<uint32_t> GlobalsUploaded;

            unsigned int InstanceVBO = 0;
            std::unordered_set<uint32_t> InstancedVAOs;

            // Render queue & state
            bool InScene = false;
            std::vector<QueuedMeshCommand> RenderQueue;

            // UBOs
            unsigned int CameraUBO = 0;
            unsigned int LightUBO = 0;
            unsigned int SkyUBO = 0;
            unsigned int MaterialUBO = 0;
            unsigned int InstanceMaterialUBO = 0;
            Statistics Stats;

            GPUCameraData CameraBufferData;
            GPULightData LightBufferData;
            GPUSkyData SkyBufferData;

            glm::mat4 PrevMainSceneVP = glm::mat4(1.0f);
            glm::mat4 PrevMainSceneUnjitteredVP = glm::mat4(1.0f);
            bool HasMainScenePrevVP = false;

            float CurrentTime = 0.0f;
            float PrevTime = 0.0f;
            bool HasPrevTime = false;
        };

        static void UploadGlobalUniforms(Shader* shader);
        static void SetupMaterial(Shader* s, const Material& mat);
        static void UpdateLightUBO();
        static void UpdateSkyUBO();
        static std::unique_ptr<Renderer3DData> s_Data;
    };

}
