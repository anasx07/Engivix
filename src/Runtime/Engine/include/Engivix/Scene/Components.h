#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string>
#include <memory>
#include <functional>
#include <unordered_map>
#include <any>
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/UUID.h"
#include "Engivix/Scene/ComponentReflection.h"
#include "Engivix/Core/BlueprintCallStack.h"
#include "Engivix/Core/MulticastDelegate.h"

#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/AutoExposure.h"
#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/Audio/AudioMixer.h"

namespace Engivix {

    class Texture2D;
    class TextureCube;
    class Shader;
    class Mesh;
    class Animator;
    class AnimationClip;
    class Skeleton;
    class BlendSpace2D;
    class IGUIWidget;

    struct IDComponent {
        UUID ID;

        IDComponent() = default;
        IDComponent(const IDComponent&) = default;
        IDComponent(const UUID& id) : ID(id) {}

        operator UUID() const { return ID; }
        operator uint64_t() const { return static_cast<uint64_t>(ID); }

        ENG_COMPONENT(IDComponent, 1,
            Reflect::MakeField("ID", &IDComponent::ID)
        )
    };

    struct TagComponent {
        std::string Tag;
        bool IsVisible = true;
        bool IsLocked = false;
        TagComponent() = default;
        TagComponent(const TagComponent&) = default;
        TagComponent(const std::string& tag) : Tag(tag) {}
        ENG_COMPONENT(TagComponent, 1,
            Reflect::MakeField("Tag", &TagComponent::Tag),
            Reflect::MakeField("IsVisible", &TagComponent::IsVisible),
            Reflect::MakeField("IsLocked", &TagComponent::IsLocked)
        )
    };

    enum class CameraProjectionType { Orthographic = 0, Perspective = 1 };

    struct CameraComponent {
        CameraProjectionType ProjectionType = CameraProjectionType::Perspective;
        float OrthoSize = 5.0f, OrthoNear = -1.0f, OrthoFar = 100.0f;
        float PerspFOV = glm::radians(60.0f), PerspNear = 0.1f, PerspFar = 1000.0f;
        float AspectRatio = 1.778f;
        bool Primary = true;
        bool IsHUDCamera = false;
        bool ShowMiniPreview = true;
        bool AutoAspectRatio = true;

        // ── CineCamera Focus & Filmback Settings ──
        bool DrawDebugFocusPlane = true;
        float FocusDistance = 5.0f;            // Distance in meters to focal plane
        float DepthOfFieldRange = 1.5f;        // Depth of Field thickness range
        uint32_t FilmbackPreset = 0;           // 0: 16:9, 1: 2.39:1 (Cinemascope), 2: 4:3, 3: 1:1, 4: 9:16 (Vertical)
        bool ShowSafeFrames = true;            // Draw Action/Title safe guides & crop markers

        float GetFilmbackAspectRatio() const {
            switch (FilmbackPreset) {
                case 1: return 2.39f;
                case 2: return 4.0f / 3.0f;
                case 3: return 1.0f;
                case 4: return 9.0f / 16.0f;
                case 0:
                default: return 16.0f / 9.0f;
            }
        }

        glm::mat4 GetProjection() const {
            if (ProjectionType == CameraProjectionType::Perspective)
                return glm::perspective(PerspFOV, AspectRatio, PerspNear, PerspFar);
            float halfW = OrthoSize * AspectRatio * 0.5f, halfH = OrthoSize * 0.5f;
            return glm::ortho(-halfW, halfW, -halfH, halfH, OrthoNear, OrthoFar);
        }
        ENG_COMPONENT(CameraComponent, 1,
            Reflect::MakeField("ProjectionType", &CameraComponent::ProjectionType),
            Reflect::MakeField("OrthoSize", &CameraComponent::OrthoSize),
            Reflect::MakeField("OrthoNear", &CameraComponent::OrthoNear),
            Reflect::MakeField("OrthoFar", &CameraComponent::OrthoFar),
            Reflect::MakeField("PerspFOV", &CameraComponent::PerspFOV),
            Reflect::MakeField("PerspNear", &CameraComponent::PerspNear),
            Reflect::MakeField("PerspFar", &CameraComponent::PerspFar),
            Reflect::MakeField("Primary", &CameraComponent::Primary),
            Reflect::MakeField("IsHUDCamera", &CameraComponent::IsHUDCamera),
            Reflect::MakeField("ShowMiniPreview", &CameraComponent::ShowMiniPreview),
            Reflect::MakeField("AutoAspectRatio", &CameraComponent::AutoAspectRatio),
            Reflect::MakeField("DrawDebugFocusPlane", &CameraComponent::DrawDebugFocusPlane),
            Reflect::MakeField("FocusDistance", &CameraComponent::FocusDistance),
            Reflect::MakeField("DepthOfFieldRange", &CameraComponent::DepthOfFieldRange),
            Reflect::MakeField("FilmbackPreset", &CameraComponent::FilmbackPreset),
            Reflect::MakeField("ShowSafeFrames", &CameraComponent::ShowSafeFrames)
        )
    };

    inline glm::quat EulerToQuat(const glm::vec3& rot) {
        return glm::angleAxis(rot.y, glm::vec3(0.0f, 1.0f, 0.0f))
             * glm::angleAxis(rot.x, glm::vec3(1.0f, 0.0f, 0.0f))
             * glm::angleAxis(rot.z, glm::vec3(0.0f, 0.0f, 1.0f));
    }

    inline void DecomposeTransform(const glm::mat4& transform, glm::vec3& outTranslation, glm::quat& outRotation, glm::vec3& outScale) {
        outTranslation = glm::vec3(transform[3]);
        float lenX = glm::length(glm::vec3(transform[0]));
        float lenY = glm::length(glm::vec3(transform[1]));
        float lenZ = glm::length(glm::vec3(transform[2]));
        outScale.x = std::max(0.0001f, lenX);
        outScale.y = std::max(0.0001f, lenY);
        outScale.z = std::max(0.0001f, lenZ);
        glm::mat3 rotMatrix(
            lenX > 0.0001f ? glm::vec3(transform[0]) / outScale.x : glm::vec3(1.0f, 0.0f, 0.0f),
            lenY > 0.0001f ? glm::vec3(transform[1]) / outScale.y : glm::vec3(0.0f, 1.0f, 0.0f),
            lenZ > 0.0001f ? glm::vec3(transform[2]) / outScale.z : glm::vec3(0.0f, 0.0f, 1.0f)
        );
        outRotation = glm::quat_cast(rotMatrix);
    }

    struct TransformComponent {
        glm::vec3 Translation = { 0.0f, 0.0f, 0.0f };
        glm::vec3 Rotation = { 0.0f, 0.0f, 0.0f };
        glm::vec3 Scale = { 1.0f, 1.0f, 1.0f };
        glm::mat4 PrevTransform = glm::mat4(1.0f);
        bool FirstFrame = true;
        uint32_t DirtyTick = 1; // Bevy-style Change Detection / Dirty Flag

        glm::vec3 PrevTranslation = { 0.0f, 0.0f, 0.0f };
        glm::vec3 PrevRotation = { 0.0f, 0.0f, 0.0f };
        glm::vec3 PrevScale = { 1.0f, 1.0f, 1.0f };

        // Hierarchy world matrix caching & dirty tracking
        mutable glm::mat4 CachedLocalTransform = glm::mat4(1.0f);
        mutable glm::mat4 CachedWorldTransform = glm::mat4(1.0f);
        mutable glm::mat4 CachedRenderTransform = glm::mat4(1.0f);
        mutable uint64_t CachedRenderFrame = 0;
        mutable bool CachedRenderInterpolated = false;
        mutable glm::vec3 LastCheckedTranslation = { 0.0f, 0.0f, 0.0f };
        mutable glm::vec3 LastCheckedRotation = { 0.0f, 0.0f, 0.0f };
        mutable glm::vec3 LastCheckedScale = { 1.0f, 1.0f, 1.0f };
        mutable bool IsWorldDirty = true;
        mutable bool Initialized = false;

        // Quaternion orientation & interpolation (prevents Gimbal Lock and +-180 deg flips)
        mutable glm::quat Orientation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        glm::quat PrevOrientation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        mutable glm::vec3 LastOrientationEuler = { 0.0f, 0.0f, 0.0f };
        mutable bool m_HasOrientation = false;

        TransformComponent() = default;
        TransformComponent(const TransformComponent& other)
            : Translation(other.Translation), Rotation(other.Rotation), Scale(other.Scale),
              PrevTransform(other.PrevTransform), FirstFrame(other.FirstFrame), DirtyTick(other.DirtyTick),
              PrevTranslation(other.PrevTranslation), PrevRotation(other.PrevRotation), PrevScale(other.PrevScale),
              CachedLocalTransform(other.CachedLocalTransform), CachedWorldTransform(other.CachedWorldTransform),
              CachedRenderTransform(other.CachedRenderTransform), CachedRenderFrame(0), CachedRenderInterpolated(false),
              LastCheckedTranslation(other.LastCheckedTranslation), LastCheckedRotation(other.LastCheckedRotation),
              LastCheckedScale(other.LastCheckedScale), IsWorldDirty(true), Initialized(false),
              Orientation(other.Orientation), PrevOrientation(other.PrevOrientation),
              LastOrientationEuler(other.LastOrientationEuler), m_HasOrientation(other.m_HasOrientation) {}
        TransformComponent& operator=(const TransformComponent& other) {
            if (this != &other) {
                Translation = other.Translation;
                Rotation = other.Rotation;
                Scale = other.Scale;
                PrevTransform = other.PrevTransform;
                FirstFrame = other.FirstFrame;
                DirtyTick = other.DirtyTick;
                PrevTranslation = other.PrevTranslation;
                PrevRotation = other.PrevRotation;
                PrevScale = other.PrevScale;
                CachedLocalTransform = other.CachedLocalTransform;
                CachedWorldTransform = other.CachedWorldTransform;
                CachedRenderTransform = other.CachedRenderTransform;
                CachedRenderFrame = 0;
                CachedRenderInterpolated = false;
                LastCheckedTranslation = other.LastCheckedTranslation;
                LastCheckedRotation = other.LastCheckedRotation;
                LastCheckedScale = other.LastCheckedScale;
                IsWorldDirty = true;
                Initialized = false;
                Orientation = other.Orientation;
                PrevOrientation = other.PrevOrientation;
                LastOrientationEuler = other.LastOrientationEuler;
                m_HasOrientation = other.m_HasOrientation;
            }
            return *this;
        }
        TransformComponent(TransformComponent&&) noexcept = default;
        TransformComponent& operator=(TransformComponent&&) noexcept = default;
        TransformComponent(const glm::vec3& translation) : Translation(translation), PrevTranslation(translation) {}

        bool HasMovedSincePrevFrame() const {
            if (FirstFrame) return false;
            return Translation.x != PrevTranslation.x ||
                   Translation.y != PrevTranslation.y ||
                   Translation.z != PrevTranslation.z ||
                   Rotation.x != PrevRotation.x ||
                   Rotation.y != PrevRotation.y ||
                   Rotation.z != PrevRotation.z ||
                   Scale.x != PrevScale.x ||
                   Scale.y != PrevScale.y ||
                   Scale.z != PrevScale.z;
        }

        bool IsLocalDirty() const {
            if (!Initialized) return true;
            return Translation.x != LastCheckedTranslation.x ||
                   Translation.y != LastCheckedTranslation.y ||
                   Translation.z != LastCheckedTranslation.z ||
                   Rotation.x != LastCheckedRotation.x ||
                   Rotation.y != LastCheckedRotation.y ||
                   Rotation.z != LastCheckedRotation.z ||
                   Scale.x != LastCheckedScale.x ||
                   Scale.y != LastCheckedScale.y ||
                   Scale.z != LastCheckedScale.z;
        }

        void SetDirty() {
            IsWorldDirty = true;
            DirtyTick++;
        }

        glm::quat GetOrientation() const {
            if (!m_HasOrientation || Rotation.x != LastOrientationEuler.x || Rotation.y != LastOrientationEuler.y || Rotation.z != LastOrientationEuler.z) {
                Orientation = EulerToQuat(Rotation);
                LastOrientationEuler = Rotation;
                m_HasOrientation = true;
            }
            return Orientation;
        }

        void SetRotation(const glm::quat& quat) {
            Orientation = glm::normalize(quat);
            Rotation = glm::eulerAngles(Orientation);
            LastOrientationEuler = Rotation;
            LastCheckedRotation = Rotation;
            m_HasOrientation = true;
            SetDirty();
        }

        void SetRotation(const glm::vec3& euler) {
            Rotation = euler;
            Orientation = EulerToQuat(euler);
            LastOrientationEuler = Rotation;
            LastCheckedRotation = Rotation;
            m_HasOrientation = true;
            SetDirty();
        }

        glm::mat4 GetTransform() const {
            glm::mat4 rot = glm::mat4_cast(GetOrientation());
            return glm::translate(glm::mat4(1.0f), Translation) * rot * glm::scale(glm::mat4(1.0f), Scale);
        }
        glm::mat4 GetTransformWithoutScale() const {
            glm::mat4 rot = glm::mat4_cast(GetOrientation());
            return glm::translate(glm::mat4(1.0f), Translation) * rot;
        }

        glm::vec3 GetForward() const {
            return GetOrientation() * glm::vec3(0.0f, 0.0f, -1.0f);
        }
        glm::vec3 GetRight() const {
            return GetOrientation() * glm::vec3(1.0f, 0.0f, 0.0f);
        }
        glm::vec3 GetUp() const {
            return GetOrientation() * glm::vec3(0.0f, 1.0f, 0.0f);
        }
        glm::mat4 GetInterpolatedTransform(float alpha) const {
            if (FirstFrame) return GetTransform();
            glm::vec3 interpTranslation = glm::mix(PrevTranslation, Translation, alpha);
            glm::quat qPrev = PrevOrientation;
            glm::quat qCurr = GetOrientation();
            if (glm::dot(qPrev, qCurr) < 0.0f) {
                qCurr = -qCurr;
            }
            glm::quat interpOrientation = glm::slerp(qPrev, qCurr, alpha);
            glm::vec3 interpScale = glm::mix(PrevScale, Scale, alpha);

            glm::mat4 rot = glm::mat4_cast(interpOrientation);
            return glm::translate(glm::mat4(1.0f), interpTranslation) * rot * glm::scale(glm::mat4(1.0f), interpScale);
        }
        glm::mat4 GetInterpolatedTransformWithoutScale(float alpha) const {
            if (FirstFrame) return GetTransformWithoutScale();
            glm::vec3 interpTranslation = glm::mix(PrevTranslation, Translation, alpha);
            glm::quat qPrev = PrevOrientation;
            glm::quat qCurr = GetOrientation();
            if (glm::dot(qPrev, qCurr) < 0.0f) {
                qCurr = -qCurr;
            }
            glm::quat interpOrientation = glm::slerp(qPrev, qCurr, alpha);

            glm::mat4 rot = glm::mat4_cast(interpOrientation);
            return glm::translate(glm::mat4(1.0f), interpTranslation) * rot;
        }
        ENG_COMPONENT(TransformComponent, 1,
            Reflect::MakeField("Translation", &TransformComponent::Translation),
            Reflect::MakeField("Rotation", &TransformComponent::Rotation),
            Reflect::MakeField("Scale", &TransformComponent::Scale)
        )
    };

    struct RelationshipComponent {
        static constexpr const char* GetTypeName() { return "RelationshipComponent"; }
        entt::entity Parent = entt::null;
        entt::entity FirstChild = entt::null, PrevSibling = entt::null, NextSibling = entt::null;
        RelationshipComponent() = default;
        RelationshipComponent(const RelationshipComponent&) = default;
        // Not serialized via reflection - uses entity ID mapping in SceneSerializer
    };

    enum class SpriteRenderLayer { World = 0, HUD = 1 };

    struct SpriteRendererComponent {
        glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };
        AssetHandle Texture = 0;
        SpriteRenderLayer RenderLayer = SpriteRenderLayer::World; // World = scene-space, HUD = fixed screen-space overlay
        SpriteRendererComponent() = default;
        SpriteRendererComponent(const SpriteRendererComponent&) = default;
        SpriteRendererComponent(const glm::vec4& color) : Color(color) {}
        ENG_COMPONENT(SpriteRendererComponent, 1,
            Reflect::MakeField("Color", &SpriteRendererComponent::Color),
            Reflect::MakeField("Texture", &SpriteRendererComponent::Texture),
            Reflect::MakeField("RenderLayer", &SpriteRendererComponent::RenderLayer)
        )
    };

    struct ENGIVIX_API MeshRendererComponent {
        AssetHandle MeshData = 0;
        AssetHandle Material = 0;

        // Submesh multi-material slots (index i corresponds to Submesh material index i)
        // If empty or Materials[i] is 0, falls back to Material.
        std::vector<AssetHandle> Materials;

        // LOD: array of mesh handles (index 0 = LOD 0 = highest detail)
        // Distances: camera distance thresholds where LOD switches
        std::vector<AssetHandle> LODMeshes;
        std::vector<float> LODDistances;

        AssetHandle GetMaterial(size_t submeshIndex = 0) const {
            if (submeshIndex < Materials.size() && Materials[submeshIndex] != 0) {
                return Materials[submeshIndex];
            }
            return Material;
        }

        void SetMaterial(size_t submeshIndex, AssetHandle materialHandle) {
            if (submeshIndex >= Materials.size()) {
                Materials.resize(submeshIndex + 1, 0);
            }
            Materials[submeshIndex] = materialHandle;
            if (submeshIndex == 0) {
                Material = materialHandle;
            }
        }

        // --- Per-frame render cache (not serialized) ---
        // Populated on the main thread before worker dispatch; workers read these
        // without acquiring any AssetManager mutex, eliminating hot-path lock contention.
        mutable Ref<Mesh>          MeshCached;
        mutable Ref<MaterialAsset> MaterialCached;
        mutable MaterialData                   RuntimeMaterialCached;
        mutable AssetHandle                    CachedMeshHandle     = 0;
        mutable uint64_t                       CachedMeshRevision   = 0;
        mutable AssetHandle                    CachedMaterialHandle = 0;
        mutable uint32_t                       CachedMaterialRevision = 0;
        mutable bool                           MeshCachedLoaded     = false;
        mutable bool                           MaterialCachedLoaded = false;

        // Runtime hit-flash timer state (not serialized)
        float                                  HitFlashTimer        = 0.0f;
        float                                  HitFlashDuration     = 0.0f;
        float                                  HitFlashPeakAmount   = 0.0f;

        struct SubmeshMaterialSlotCache {
            AssetHandle Handle = 0;
            Ref<MaterialAsset> Asset;
            MaterialData RuntimeData;
            uint32_t Revision = 0;
            bool Loaded = false;
        };
        mutable std::vector<SubmeshMaterialSlotCache> SubmeshMaterialsCached;

        MeshRendererComponent();
        ~MeshRendererComponent();
        MeshRendererComponent(const MeshRendererComponent&);
        MeshRendererComponent& operator=(const MeshRendererComponent&);
        MeshRendererComponent(MeshRendererComponent&&) noexcept;
        MeshRendererComponent& operator=(MeshRendererComponent&&) noexcept;
        ENG_COMPONENT(MeshRendererComponent, 1,
            Reflect::MakeField("MeshData", &MeshRendererComponent::MeshData),
            Reflect::MakeField("Material", &MeshRendererComponent::Material),
            Reflect::MakeField("Materials", &MeshRendererComponent::Materials),
            Reflect::MakeField("LODMeshes", &MeshRendererComponent::LODMeshes),
            Reflect::MakeField("LODDistances", &MeshRendererComponent::LODDistances)
        )

        // Select LOD mesh based on camera distance (scaled by lodBias)
        AssetHandle GetLODMesh(float distance, float lodBias = 1.0f) const {
            if (LODMeshes.empty()) return MeshData;
            int lod = 0;
            float scaledDistance = distance * std::max(0.01f, lodBias);
            for (size_t i = 0; i < LODDistances.size() && i < LODMeshes.size(); i++) {
                if (scaledDistance > LODDistances[i]) lod = (int)i + 1;
            }
            return lod < (int)LODMeshes.size() ? LODMeshes[lod] : MeshData;
        }
    };

    struct ENGIVIX_API SkeletalMeshComponent {
        AssetHandle MeshData = 0;
        AssetHandle Material = 0;
        std::string MeshPath;
        std::string MaterialPath;
        bool CastShadows = true;
        bool ReceiveShadows = true;

        mutable Ref<Mesh> MeshCached;
        mutable Ref<MaterialAsset> MaterialCached;
        mutable MaterialData RuntimeMaterialCached;
        mutable AssetHandle CachedMeshHandle = 0;
        mutable uint64_t CachedMeshRevision = 0;
        mutable AssetHandle CachedMaterialHandle = 0;
        mutable uint32_t CachedMaterialRevision = 0;
        mutable bool MeshCachedLoaded = false;
        mutable bool MaterialCachedLoaded = false;

        SkeletalMeshComponent();
        ~SkeletalMeshComponent();
        SkeletalMeshComponent(const SkeletalMeshComponent&);
        SkeletalMeshComponent& operator=(const SkeletalMeshComponent&);
        SkeletalMeshComponent(SkeletalMeshComponent&&) noexcept;
        SkeletalMeshComponent& operator=(SkeletalMeshComponent&&) noexcept;
        ENG_COMPONENT(SkeletalMeshComponent, 1,
            Reflect::MakeField("MeshData", &SkeletalMeshComponent::MeshData),
            Reflect::MakeField("Material", &SkeletalMeshComponent::Material),
            Reflect::MakeField("MeshPath", &SkeletalMeshComponent::MeshPath),
            Reflect::MakeField("MaterialPath", &SkeletalMeshComponent::MaterialPath),
            Reflect::MakeField("CastShadows", &SkeletalMeshComponent::CastShadows),
            Reflect::MakeField("ReceiveShadows", &SkeletalMeshComponent::ReceiveShadows)
        )
    };

    struct ENGIVIX_API AnimatorComponent {
        Ref<Animator> RuntimeAnimator;
        std::string CurrentAnimationPath;
        std::string TargetAnimationPath;
        bool IsPlaying = true;
        bool IsLooping = true;
        float PlaybackSpeed = 1.0f;
        float BlendWeight = 0.0f;
        float AimPitch = 0.0f;
        float AimYaw = 0.0f;
        std::string SocketBoneName = "RightHand";
        std::string AnimGraphPath = ""; // Path to .exanim 3D Character Animation Graph
        std::string CurrentAnimState = "Idle"; // Live active state (Idle, Walk, Run, JumpStart, InAir, LandRecovery)
        Ref<BlendSpace2D> RuntimeBlendSpace2D = nullptr;
        std::string BlendSpace2DPath = "";
        float BlendSpaceDirection = 0.0f;
        float BlendSpaceSpeed = 0.0f;
        glm::mat4 CachedSocketTransform = glm::mat4(1.0f);
        bool HasCachedSocketTransform = false;

        bool TryGetSocketTransform(const std::string& boneName, glm::mat4& outTransform) const;

        AnimatorComponent();
        ~AnimatorComponent();
        AnimatorComponent(const AnimatorComponent& other);
        AnimatorComponent& operator=(const AnimatorComponent& other);
        AnimatorComponent(AnimatorComponent&&) noexcept;
        AnimatorComponent& operator=(AnimatorComponent&&) noexcept;

        ENG_COMPONENT(AnimatorComponent, 1,
            Reflect::MakeField("CurrentAnimationPath", &AnimatorComponent::CurrentAnimationPath),
            Reflect::MakeField("TargetAnimationPath", &AnimatorComponent::TargetAnimationPath),
            Reflect::MakeField("IsPlaying", &AnimatorComponent::IsPlaying),
            Reflect::MakeField("IsLooping", &AnimatorComponent::IsLooping),
            Reflect::MakeField("PlaybackSpeed", &AnimatorComponent::PlaybackSpeed),
            Reflect::MakeField("BlendWeight", &AnimatorComponent::BlendWeight),
            Reflect::MakeField("AimPitch", &AnimatorComponent::AimPitch),
            Reflect::MakeField("AimYaw", &AnimatorComponent::AimYaw),
            Reflect::MakeField("SocketBoneName", &AnimatorComponent::SocketBoneName),
            Reflect::MakeField("AnimGraphPath", &AnimatorComponent::AnimGraphPath),
            Reflect::MakeField("CurrentAnimState", &AnimatorComponent::CurrentAnimState),
            Reflect::MakeField("BlendSpace2DPath", &AnimatorComponent::BlendSpace2DPath),
            Reflect::MakeField("BlendSpaceDirection", &AnimatorComponent::BlendSpaceDirection),
            Reflect::MakeField("BlendSpaceSpeed", &AnimatorComponent::BlendSpaceSpeed)
        )

        void Play(Ref<AnimationClip> clip, bool loop = true);
        void Play(const std::string& animPath, Ref<Skeleton> skeleton = nullptr, bool loop = true);
        void PlayAnimation(Ref<AnimationClip> clip, bool loop = true);
        void PlayAnimation(const std::string& animPath, Ref<Skeleton> skeleton = nullptr, bool loop = true);
        void CrossFade(Ref<AnimationClip> targetClip, float duration = 0.25f, bool loop = true);
        void CrossFade(const std::string& targetAnimPath, Ref<Skeleton> skeleton = nullptr, float duration = 0.25f, bool loop = true);
        void SetBlendSpace(Ref<AnimationClip> clipA, Ref<AnimationClip> clipB, float factor);
        void SetBlendWeight(float weight);
        void SetBlendSpace2D(Ref<BlendSpace2D> bs);
        void SetBlendSpace2D(const std::string& bsPath, Ref<Skeleton> skeleton = nullptr);
        void SetBlendSpace2DPosition(float direction, float speed);
        void SetAimOffset(float pitchDegrees, float yawDegrees = 0.0f);
        bool GetSocketTransform(const std::string& socketName, glm::mat4& outTransform) const;
        glm::mat4 GetSocketTransform(const std::string& socketName) const;
        void Play();
        void Pause();
        void SetCurrentTime(float time);
        float GetCurrentTime() const;
        float GetDuration() const;
        void SetLoop(bool loop);
        bool GetLoop() const { return IsLooping; }
        void SetPlaybackSpeed(float speed);
        std::vector<std::pair<glm::vec3, glm::vec3>> GetDebugBoneLines() const;
        void GetAllBoneNames(std::vector<std::string>& outNames) const;
    };

    struct ENGIVIX_API FootIKComponent {
        bool Enabled = true;
        float Weight = 1.0f;

        // Bone names (auto-detected across Mixamo, Unreal, Unity, Blender if left empty)
        std::string PelvisBone = "";
        std::string LeftHipBone = "";
        std::string LeftKneeBone = "";
        std::string LeftFootBone = "";
        std::string RightHipBone = "";
        std::string RightKneeBone = "";
        std::string RightFootBone = "";

        // Raycasting & Ground Adaptation
        float RaycastUpDistance = 0.5f;       // Distance above foot ankle to begin raycast
        float RaycastDownDistance = 0.8f;     // Distance below foot ankle to cast ray
        float FootHeightOffset = 0.1f;        // Height of ankle joint above bottom of foot/sole
        float MaxStepHeight = 0.35f;          // Maximum step obstacle height
        float MaxFootClimbOffset = 0.45f;     // Max upwards foot adjustment
        float MaxFootDropOffset = -0.55f;     // Max downwards foot adjustment
        bool AlignFootToGround = true;        // Rotate foot to match ground surface normal
        float MaxSurfaceAngleDegrees = 50.0f; // Maximum walkable ground slope angle

        // Smoothing & Interpolation
        float FootInterpSpeed = 18.0f;        // Smoothing rate for foot height and orientation
        float PelvisInterpSpeed = 12.0f;      // Smoothing rate for pelvis dipping
        bool DisableInAir = true;             // Gradually disable IK when jumping or falling

        // Runtime State (smoothed values between frames)
        float CurrentLeftOffset = 0.0f;
        float CurrentRightOffset = 0.0f;
        float CurrentPelvisOffset = 0.0f;
        glm::quat CurrentLeftFootRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        glm::quat CurrentRightFootRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        float CurrentWeight = 1.0f;
        bool BonesResolved = false;

        FootIKComponent() = default;
        FootIKComponent(const FootIKComponent&) = default;

        ENG_COMPONENT(FootIKComponent, 1,
            Reflect::MakeField("Enabled", &FootIKComponent::Enabled),
            Reflect::MakeField("Weight", &FootIKComponent::Weight),
            Reflect::MakeField("PelvisBone", &FootIKComponent::PelvisBone),
            Reflect::MakeField("LeftHipBone", &FootIKComponent::LeftHipBone),
            Reflect::MakeField("LeftKneeBone", &FootIKComponent::LeftKneeBone),
            Reflect::MakeField("LeftFootBone", &FootIKComponent::LeftFootBone),
            Reflect::MakeField("RightHipBone", &FootIKComponent::RightHipBone),
            Reflect::MakeField("RightKneeBone", &FootIKComponent::RightKneeBone),
            Reflect::MakeField("RightFootBone", &FootIKComponent::RightFootBone),
            Reflect::MakeField("RaycastUpDistance", &FootIKComponent::RaycastUpDistance),
            Reflect::MakeField("RaycastDownDistance", &FootIKComponent::RaycastDownDistance),
            Reflect::MakeField("FootHeightOffset", &FootIKComponent::FootHeightOffset),
            Reflect::MakeField("MaxStepHeight", &FootIKComponent::MaxStepHeight),
            Reflect::MakeField("MaxFootClimbOffset", &FootIKComponent::MaxFootClimbOffset),
            Reflect::MakeField("MaxFootDropOffset", &FootIKComponent::MaxFootDropOffset),
            Reflect::MakeField("AlignFootToGround", &FootIKComponent::AlignFootToGround),
            Reflect::MakeField("MaxSurfaceAngleDegrees", &FootIKComponent::MaxSurfaceAngleDegrees),
            Reflect::MakeField("FootInterpSpeed", &FootIKComponent::FootInterpSpeed),
            Reflect::MakeField("PelvisInterpSpeed", &FootIKComponent::PelvisInterpSpeed),
            Reflect::MakeField("DisableInAir", &FootIKComponent::DisableInAir)
        )
    };

    struct DirectionalLightComponent {
        glm::vec3 Color{ 1.0f, 1.0f, 1.0f };
        float Intensity = 1.0f;
        float SpecularScale = 1.0f;
        bool CastLightShafts = true;
        float LightShaftDensity = 0.84f;
        float LightShaftWeight = 0.58f;
        float LightShaftDecay = 0.97f;
        float LightShaftExposure = 0.4f;
        float VolumetricFogScattering = 1.0f;
        float CascadeSplitLambda = 0.75f;

        DirectionalLightComponent() = default;
        DirectionalLightComponent(const DirectionalLightComponent&) = default;
        ENG_COMPONENT(DirectionalLightComponent, 1,
            Reflect::MakeField("Color", &DirectionalLightComponent::Color),
            Reflect::MakeField("Intensity", &DirectionalLightComponent::Intensity),
            Reflect::MakeField("SpecularScale", &DirectionalLightComponent::SpecularScale).Advanced(),
            Reflect::MakeField("CastLightShafts", &DirectionalLightComponent::CastLightShafts),
            Reflect::MakeField("LightShaftDensity", &DirectionalLightComponent::LightShaftDensity).Advanced(),
            Reflect::MakeField("LightShaftWeight", &DirectionalLightComponent::LightShaftWeight).Advanced(),
            Reflect::MakeField("LightShaftDecay", &DirectionalLightComponent::LightShaftDecay).Advanced(),
            Reflect::MakeField("LightShaftExposure", &DirectionalLightComponent::LightShaftExposure).Advanced(),
            Reflect::MakeField("VolumetricFogScattering", &DirectionalLightComponent::VolumetricFogScattering).Advanced(),
            Reflect::MakeField("CascadeSplitLambda", &DirectionalLightComponent::CascadeSplitLambda).Advanced()
        )
    };

    struct PointLightComponent {
        glm::vec3 Color{ 1.0f, 1.0f, 1.0f };
        float Intensity = 1.0f, Radius = 10.0f, Falloff = 1.0f;
        bool CastShadows = true;
        int ShadowMapIndex = -1;
        uint32_t LastShadowUpdateTick = 0;
        glm::vec3 LastShadowUpdatePosition = { 0.0f, 0.0f, 0.0f };
        PointLightComponent() = default;
        PointLightComponent(const PointLightComponent&) = default;
        ENG_COMPONENT(PointLightComponent, 1,
            Reflect::MakeField("Color", &PointLightComponent::Color),
            Reflect::MakeField("Intensity", &PointLightComponent::Intensity),
            Reflect::MakeField("Radius", &PointLightComponent::Radius),
            Reflect::MakeField("Falloff", &PointLightComponent::Falloff),
            Reflect::MakeField("CastShadows", &PointLightComponent::CastShadows)
        )
    };

    struct SpotLightComponent {
        glm::vec3 Color{ 1.0f, 1.0f, 1.0f };
        float Intensity = 1.0f;
        float Range = 15.0f;
        float InnerAngle = 20.0f;
        float OuterAngle = 35.0f;
        float Falloff = 1.0f;
        bool CastShadows = true;
        int ShadowMapIndex = -1;

        SpotLightComponent() = default;
        SpotLightComponent(const SpotLightComponent&) = default;
        ENG_COMPONENT(SpotLightComponent, 1,
            Reflect::MakeField("Color", &SpotLightComponent::Color),
            Reflect::MakeField("Intensity", &SpotLightComponent::Intensity),
            Reflect::MakeField("Range", &SpotLightComponent::Range),
            Reflect::MakeField("InnerAngle", &SpotLightComponent::InnerAngle),
            Reflect::MakeField("OuterAngle", &SpotLightComponent::OuterAngle),
            Reflect::MakeField("Falloff", &SpotLightComponent::Falloff),
            Reflect::MakeField("CastShadows", &SpotLightComponent::CastShadows)
        )
    };

    class ScriptableEntity;
    struct NativeScriptComponent {
        std::string ScriptName = "";
        uint32_t ScriptTypeId = 0;
        ScriptableEntity* Instance = nullptr;
        bool Enabled = true;
        bool TickWhenPaused = false;
        std::unordered_map<std::string, std::any> StoredVariables;
        std::function<ScriptableEntity*()> InstantiateScript;
        std::function<void(NativeScriptComponent*)> DestroyScript;
        template<typename T> void Bind() {
            ScriptTypeId = static_cast<uint32_t>(entt::type_hash<T>::value());
            InstantiateScript = []() { return static_cast<ScriptableEntity*>(new T()); };
            DestroyScript = [](NativeScriptComponent* nsc) { delete nsc->Instance; nsc->Instance = nullptr; };
        }
        void BindByName(const std::string& name) {
            ScriptName = name;
            uint32_t hash = 2166136261u;
            for (char c : name) {
                hash ^= static_cast<uint8_t>(c);
                hash *= 16777619u;
            }
            ScriptTypeId = hash;
        }
        NativeScriptComponent() = default;
        NativeScriptComponent(const NativeScriptComponent&) = default;
        ENG_COMPONENT(NativeScriptComponent, 1,
            Reflect::MakeField("ScriptName", &NativeScriptComponent::ScriptName),
            Reflect::MakeField("Enabled", &NativeScriptComponent::Enabled),
            Reflect::MakeField("TickWhenPaused", &NativeScriptComponent::TickWhenPaused)
        )
    };

    // --- Physics 2D ---
    struct Rigidbody2DComponent {
        enum class BodyType { Static = 0, Kinematic, Dynamic };
        BodyType Type = BodyType::Static;
        bool FixedRotation = false;
        void* RuntimeBody = nullptr;
        Rigidbody2DComponent() = default;
        Rigidbody2DComponent(const Rigidbody2DComponent&) = default;
        ENG_COMPONENT(Rigidbody2DComponent, 1,
            Reflect::MakeField("Type", &Rigidbody2DComponent::Type),
            Reflect::MakeField("FixedRotation", &Rigidbody2DComponent::FixedRotation)
        )
    };

    struct BoxCollider2DComponent {
        glm::vec2 Offset = { 0.0f, 0.0f }, Size = { 0.5f, 0.5f };
        float Density = 1.0f, Friction = 0.5f, Restitution = 0.0f, RestitutionThreshold = 0.5f;
        void* RuntimeFixture = nullptr;
        BoxCollider2DComponent() = default;
        BoxCollider2DComponent(const BoxCollider2DComponent&) = default;
        ENG_COMPONENT(BoxCollider2DComponent, 1,
            Reflect::MakeField("Offset", &BoxCollider2DComponent::Offset),
            Reflect::MakeField("Size", &BoxCollider2DComponent::Size),
            Reflect::MakeField("Density", &BoxCollider2DComponent::Density),
            Reflect::MakeField("Friction", &BoxCollider2DComponent::Friction),
            Reflect::MakeField("Restitution", &BoxCollider2DComponent::Restitution),
            Reflect::MakeField("RestitutionThreshold", &BoxCollider2DComponent::RestitutionThreshold)
        )
    };

    // --- Physics 3D ---
    struct RigidbodyComponent {
        enum class BodyType { Static = 0, Kinematic, Dynamic };
        BodyType Type = BodyType::Static;
        float Mass = 1.0f, LinearDamping = 0.05f, AngularDamping = 0.05f;
        bool FixedRotation = false, GravityEnabled = true;
        bool UseCCD = false;
        uint32_t RuntimeBodyID = 0xffffffff;
        RigidbodyComponent() = default;
        RigidbodyComponent(const RigidbodyComponent&) = default;
        ENG_COMPONENT(RigidbodyComponent, 1,
            Reflect::MakeField("Type", &RigidbodyComponent::Type),
            Reflect::MakeField("Mass", &RigidbodyComponent::Mass),
            Reflect::MakeField("LinearDamping", &RigidbodyComponent::LinearDamping),
            Reflect::MakeField("AngularDamping", &RigidbodyComponent::AngularDamping),
            Reflect::MakeField("FixedRotation", &RigidbodyComponent::FixedRotation),
            Reflect::MakeField("GravityEnabled", &RigidbodyComponent::GravityEnabled),
            Reflect::MakeField("UseCCD", &RigidbodyComponent::UseCCD)
        )
    };

    struct BoxColliderComponent {
        glm::vec3 Offset = { 0.0f, 0.0f, 0.0f }, Size = { 0.5f, 0.5f, 0.5f };
        float Friction = 0.5f, Restitution = 0.0f;
        bool IsTrigger = false;
        BoxColliderComponent() = default;
        BoxColliderComponent(const BoxColliderComponent&) = default;
        ENG_COMPONENT(BoxColliderComponent, 1,
            Reflect::MakeField("Offset", &BoxColliderComponent::Offset),
            Reflect::MakeField("Size", &BoxColliderComponent::Size),
            Reflect::MakeField("Friction", &BoxColliderComponent::Friction),
            Reflect::MakeField("Restitution", &BoxColliderComponent::Restitution),
            Reflect::MakeField("IsTrigger", &BoxColliderComponent::IsTrigger)
        )
    };

    struct SphereColliderComponent {
        glm::vec3 Offset = { 0.0f, 0.0f, 0.0f };
        float Radius = 0.5f, Friction = 0.5f, Restitution = 0.0f;
        bool IsTrigger = false;
        SphereColliderComponent() = default;
        SphereColliderComponent(const SphereColliderComponent&) = default;
        ENG_COMPONENT(SphereColliderComponent, 1,
            Reflect::MakeField("Offset", &SphereColliderComponent::Offset),
            Reflect::MakeField("Radius", &SphereColliderComponent::Radius),
            Reflect::MakeField("Friction", &SphereColliderComponent::Friction),
            Reflect::MakeField("Restitution", &SphereColliderComponent::Restitution),
            Reflect::MakeField("IsTrigger", &SphereColliderComponent::IsTrigger)
        )
    };

    struct CapsuleColliderComponent {
        glm::vec3 Offset = { 0.0f, 0.0f, 0.0f };
        float Radius = 0.5f, Height = 1.0f, Friction = 0.5f, Restitution = 0.0f;
        bool IsTrigger = false;
        CapsuleColliderComponent() = default;
        CapsuleColliderComponent(const CapsuleColliderComponent&) = default;
        ENG_COMPONENT(CapsuleColliderComponent, 1,
            Reflect::MakeField("Offset", &CapsuleColliderComponent::Offset),
            Reflect::MakeField("Radius", &CapsuleColliderComponent::Radius),
            Reflect::MakeField("Height", &CapsuleColliderComponent::Height),
            Reflect::MakeField("Friction", &CapsuleColliderComponent::Friction),
            Reflect::MakeField("Restitution", &CapsuleColliderComponent::Restitution),
            Reflect::MakeField("IsTrigger", &CapsuleColliderComponent::IsTrigger)
        )
    };

    struct MeshColliderComponent {
        glm::vec3 Offset = { 0.0f, 0.0f, 0.0f };
        bool IsConvex = true;
        bool IsTrigger = false;
        float Friction = 0.5f, Restitution = 0.0f;
        MeshColliderComponent() = default;
        MeshColliderComponent(const MeshColliderComponent&) = default;
        ENG_COMPONENT(MeshColliderComponent, 1,
            Reflect::MakeField("Offset", &MeshColliderComponent::Offset),
            Reflect::MakeField("IsConvex", &MeshColliderComponent::IsConvex),
            Reflect::MakeField("IsTrigger", &MeshColliderComponent::IsTrigger),
            Reflect::MakeField("Friction", &MeshColliderComponent::Friction),
            Reflect::MakeField("Restitution", &MeshColliderComponent::Restitution)
        )
    };

    struct CharacterControllerComponent {
        float SpeedDown = 0.0f;
        float MaxSlopeAngle = glm::radians(50.0f);
        float MaxStepHeight = 0.45f;
        float StickToFloorDistance = 0.5f;
        float Mass = 75.0f;
        bool EnablePhysicsInteraction = true;
        float PushForceFactor = 0.15f;
        float MinPushImpulse = 2.0f;
        float MaxPushImpulse = 500.0f;

        // Two-Way Physics & Inner Rigid Body
        bool EnableInnerRigidBody = true;
        float InnerBodyFraction = 0.9f;
        bool EnableTwoWayPush = true;
        float RestitutionAgainstBodies = 0.1f;
        float PushResistanceFactor = 1.0f;
        uint32_t RuntimeInnerBodyID = 0xffffffff;

        void* RuntimeCharacter = nullptr;

        CharacterControllerComponent() = default;
        CharacterControllerComponent(const CharacterControllerComponent&) = default;
        ENG_COMPONENT(CharacterControllerComponent, 4,
            Reflect::MakeField("SpeedDown", &CharacterControllerComponent::SpeedDown),
            Reflect::MakeField("MaxSlopeAngle", &CharacterControllerComponent::MaxSlopeAngle),
            Reflect::MakeField("MaxStepHeight", &CharacterControllerComponent::MaxStepHeight),
            Reflect::MakeField("StickToFloorDistance", &CharacterControllerComponent::StickToFloorDistance),
            Reflect::MakeField("Mass", &CharacterControllerComponent::Mass),
            Reflect::MakeField("EnablePhysicsInteraction", &CharacterControllerComponent::EnablePhysicsInteraction),
            Reflect::MakeField("PushForceFactor", &CharacterControllerComponent::PushForceFactor),
            Reflect::MakeField("MinPushImpulse", &CharacterControllerComponent::MinPushImpulse),
            Reflect::MakeField("MaxPushImpulse", &CharacterControllerComponent::MaxPushImpulse),
            Reflect::MakeField("EnableInnerRigidBody", &CharacterControllerComponent::EnableInnerRigidBody),
            Reflect::MakeField("InnerBodyFraction", &CharacterControllerComponent::InnerBodyFraction),
            Reflect::MakeField("EnableTwoWayPush", &CharacterControllerComponent::EnableTwoWayPush),
            Reflect::MakeField("RestitutionAgainstBodies", &CharacterControllerComponent::RestitutionAgainstBodies),
            Reflect::MakeField("PushResistanceFactor", &CharacterControllerComponent::PushResistanceFactor)
        )
    };

    struct ENGIVIX_API ReflectionProbeComponent {
        float Resolution = 512.0f;
        Ref<TextureCube> CapturedProbe;

        ReflectionProbeComponent();
        ~ReflectionProbeComponent();
        ReflectionProbeComponent(const ReflectionProbeComponent&);
        ReflectionProbeComponent& operator=(const ReflectionProbeComponent&);
        ReflectionProbeComponent(ReflectionProbeComponent&&) noexcept;
        ReflectionProbeComponent& operator=(ReflectionProbeComponent&&) noexcept;
        ENG_COMPONENT(ReflectionProbeComponent, 1,
            Reflect::MakeField("Resolution", &ReflectionProbeComponent::Resolution)
        )
    };

    struct SkySphereComponent {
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

        // Runtime Transition States (Not serialized via reflection)
        bool IsTransitioning = false;
        float TransitionDuration = 0.0f;
        float TransitionTimer = 0.0f;
        
        glm::vec3 StartRayleighScattering;
        float StartRayleighScaleHeight;
        float StartMieScattering;
        float StartMieScaleHeight;
        float StartMieDirectionalG;
        float StartSunIntensity;
        glm::vec3 StartSkyTint;
        glm::vec3 StartHorizonTint;
        float StartCloudsDensity;
        float StartCloudsHeight;
        float StartCloudsSpeed;
        glm::vec3 StartCloudsColor;

        glm::vec3 TargetRayleighScattering;
        float TargetRayleighScaleHeight;
        float TargetMieScattering;
        float TargetMieScaleHeight;
        float TargetMieDirectionalG;
        float TargetSunIntensity;
        glm::vec3 TargetSkyTint;
        glm::vec3 TargetHorizonTint;
        float TargetCloudsDensity;
        float TargetCloudsHeight;
        float TargetCloudsSpeed;
        glm::vec3 TargetCloudsColor;

        void TransitionToPreset(const std::string& presetName, float duration) {
            IsTransitioning = true;
            TransitionDuration = duration;
            TransitionTimer = 0.0f;
            
            StartRayleighScattering = RayleighScattering;
            StartRayleighScaleHeight = RayleighScaleHeight;
            StartMieScattering = MieScattering;
            StartMieScaleHeight = MieScaleHeight;
            StartMieDirectionalG = MieDirectionalG;
            StartSunIntensity = SunIntensity;
            StartSkyTint = SkyTint;
            StartHorizonTint = HorizonTint;
            StartCloudsDensity = CloudsDensity;
            StartCloudsHeight = CloudsHeight;
            StartCloudsSpeed = CloudsSpeed;
            StartCloudsColor = CloudsColor;

            // Populate Targets based on preset
            SkySphereComponent targetPreset;
            if (presetName == "Sunny Day") {
                targetPreset.RayleighScattering = { 5.5e-6f, 13.0e-6f, 22.4e-6f };
                targetPreset.RayleighScaleHeight = 8000.0f;
                targetPreset.MieScattering = 21e-6f;
                targetPreset.MieScaleHeight = 1200.0f;
                targetPreset.MieDirectionalG = 0.758f;
                targetPreset.SunIntensity = 20.0f;
                targetPreset.SkyTint = { 1.0f, 1.0f, 1.0f };
                targetPreset.HorizonTint = { 1.0f, 1.0f, 1.0f };
                targetPreset.CloudsDensity = 0.2f;
                targetPreset.CloudsHeight = 2500.0f;
                targetPreset.CloudsSpeed = 0.05f;
                targetPreset.CloudsColor = { 1.0f, 1.0f, 1.0f };
            } else if (presetName == "Sunset") {
                targetPreset.RayleighScattering = { 5.5e-6f, 13.0e-6f, 22.4e-6f };
                targetPreset.RayleighScaleHeight = 8000.0f;
                targetPreset.MieScattering = 21e-6f;
                targetPreset.MieScaleHeight = 1200.0f;
                targetPreset.MieDirectionalG = 0.85f;
                targetPreset.SunIntensity = 15.0f;
                targetPreset.SkyTint = { 1.0f, 0.45f, 0.25f };
                targetPreset.HorizonTint = { 1.0f, 0.55f, 0.15f };
                targetPreset.CloudsDensity = 0.45f;
                targetPreset.CloudsHeight = 2200.0f;
                targetPreset.CloudsSpeed = 0.08f;
                targetPreset.CloudsColor = { 0.95f, 0.5f, 0.3f };
            } else if (presetName == "Overcast") {
                targetPreset.RayleighScattering = { 5.5e-6f, 13.0e-6f, 22.4e-6f };
                targetPreset.RayleighScaleHeight = 8000.0f;
                targetPreset.MieScattering = 50e-6f;
                targetPreset.MieScaleHeight = 1000.0f;
                targetPreset.MieDirectionalG = 0.65f;
                targetPreset.SunIntensity = 5.0f;
                targetPreset.SkyTint = { 0.25f, 0.28f, 0.32f };
                targetPreset.HorizonTint = { 0.2f, 0.22f, 0.25f };
                targetPreset.CloudsDensity = 0.85f;
                targetPreset.CloudsHeight = 1800.0f;
                targetPreset.CloudsSpeed = 0.15f;
                targetPreset.CloudsColor = { 0.35f, 0.38f, 0.42f };
            } else if (presetName == "Alien Red") {
                targetPreset.RayleighScattering = { 22.4e-6f, 5.5e-6f, 13.0e-6f };
                targetPreset.RayleighScaleHeight = 12000.0f;
                targetPreset.MieScattering = 35e-6f;
                targetPreset.MieScaleHeight = 1500.0f;
                targetPreset.MieDirectionalG = 0.9f;
                targetPreset.SunIntensity = 30.0f;
                targetPreset.SkyTint = { 0.1f, 0.8f, 0.2f };
                targetPreset.HorizonTint = { 0.85f, 0.1f, 0.45f };
                targetPreset.CloudsDensity = 0.5f;
                targetPreset.CloudsHeight = 3500.0f;
                targetPreset.CloudsSpeed = 0.12f;
                targetPreset.CloudsColor = { 0.8f, 0.9f, 0.15f };
            }

            TargetRayleighScattering = targetPreset.RayleighScattering;
            TargetRayleighScaleHeight = targetPreset.RayleighScaleHeight;
            TargetMieScattering = targetPreset.MieScattering;
            TargetMieScaleHeight = targetPreset.MieScaleHeight;
            TargetMieDirectionalG = targetPreset.MieDirectionalG;
            TargetSunIntensity = targetPreset.SunIntensity;
            TargetSkyTint = targetPreset.SkyTint;
            TargetHorizonTint = targetPreset.HorizonTint;
            TargetCloudsDensity = targetPreset.CloudsDensity;
            TargetCloudsHeight = targetPreset.CloudsHeight;
            TargetCloudsSpeed = targetPreset.CloudsSpeed;
            TargetCloudsColor = targetPreset.CloudsColor;
        }

        SkySphereComponent() = default;
        SkySphereComponent(const SkySphereComponent&) = default;
        ENG_COMPONENT(SkySphereComponent, 1,
            Reflect::MakeField("RayleighScattering", &SkySphereComponent::RayleighScattering).Advanced(),
            Reflect::MakeField("RayleighScaleHeight", &SkySphereComponent::RayleighScaleHeight).Advanced(),
            Reflect::MakeField("MieScattering", &SkySphereComponent::MieScattering).Advanced(),
            Reflect::MakeField("MieScaleHeight", &SkySphereComponent::MieScaleHeight).Advanced(),
            Reflect::MakeField("MieDirectionalG", &SkySphereComponent::MieDirectionalG).Advanced(),
            Reflect::MakeField("PlanetRadius", &SkySphereComponent::PlanetRadius).Advanced(),
            Reflect::MakeField("AtmosphereRadius", &SkySphereComponent::AtmosphereRadius).Advanced(),
            Reflect::MakeField("SunIntensity", &SkySphereComponent::SunIntensity),
            Reflect::MakeField("SkyTint", &SkySphereComponent::SkyTint),
            Reflect::MakeField("HorizonTint", &SkySphereComponent::HorizonTint),
            Reflect::MakeField("CloudsDensity", &SkySphereComponent::CloudsDensity),
            Reflect::MakeField("CloudsHeight", &SkySphereComponent::CloudsHeight).Advanced(),
            Reflect::MakeField("CloudsSpeed", &SkySphereComponent::CloudsSpeed).Advanced(),
            Reflect::MakeField("CloudsColor", &SkySphereComponent::CloudsColor)
        )
    };

    enum class EUISpace : uint8_t {
        ScreenSpace = 0,
        WorldSpace = 1
    };

    enum class EUICanvasScaleMode : uint8_t {
        ConstantPixelSize = 0,
        ScaleWithScreenSize = 1
    };

    enum class EUIScreenMatchMode : uint8_t {
        MatchWidthOrHeight = 0,
        Expand = 1,
        Shrink = 2
    };

    class Framebuffer;

    struct ENGIVIX_API UIComponent {
        std::string SerializedUI = "", AssetPath = "";
        void* RootWidget = nullptr;
        Ref<IGUIWidget> IGUIRoot;

        // UI Space & Canvas Scaler
        EUISpace Space = EUISpace::ScreenSpace;
        EUICanvasScaleMode ScaleMode = EUICanvasScaleMode::ScaleWithScreenSize;
        EUIScreenMatchMode ScreenMatchMode = EUIScreenMatchMode::MatchWidthOrHeight;
        glm::vec2 ReferenceResolution = { 1920.0f, 1080.0f };
        float MatchWidthOrHeight = 0.5f;

        // 3D World Space Settings
        glm::vec2 WorldSize = { 2.0f, 1.0f };
        glm::vec2 RenderTargetResolution = { 512.0f, 256.0f };
        bool Billboard = true;
        glm::vec3 WorldOffset = { 0.0f, 0.0f, 0.0f };

        // Runtime FBO Cache for WorldSpace
        std::shared_ptr<Framebuffer> WorldSpaceFBO = nullptr;

        UIComponent();
        ~UIComponent();
        UIComponent(const UIComponent&);
        UIComponent& operator=(const UIComponent&);
        UIComponent(UIComponent&&) noexcept;
        UIComponent& operator=(UIComponent&&) noexcept;
        ENG_COMPONENT(UIComponent, 1,
            Reflect::MakeField("SerializedUI", &UIComponent::SerializedUI),
            Reflect::MakeField("AssetPath", &UIComponent::AssetPath),
            Reflect::MakeField("Space", &UIComponent::Space),
            Reflect::MakeField("ScaleMode", &UIComponent::ScaleMode),
            Reflect::MakeField("ScreenMatchMode", &UIComponent::ScreenMatchMode),
            Reflect::MakeField("ReferenceResolution", &UIComponent::ReferenceResolution),
            Reflect::MakeField("MatchWidthOrHeight", &UIComponent::MatchWidthOrHeight),
            Reflect::MakeField("WorldSize", &UIComponent::WorldSize),
            Reflect::MakeField("RenderTargetResolution", &UIComponent::RenderTargetResolution),
            Reflect::MakeField("Billboard", &UIComponent::Billboard),
            Reflect::MakeField("WorldOffset", &UIComponent::WorldOffset)
        )
    };

    struct BlueprintComponent {
        AssetHandle BlueprintAsset = 0;
        std::string BlueprintName;
        void* RuntimeInstance = nullptr; // ExecutionContext* at runtime
        
        // ECS Instancing
        bool IsInstanced = false;
        std::vector<entt::entity> SpawnedChildren;
        std::unordered_map<std::string, BPVariant> PropertyOverrides;

        BlueprintComponent() = default;
        BlueprintComponent(const BlueprintComponent&) = default;
        ENG_COMPONENT(BlueprintComponent, 1,
            Reflect::MakeField("BlueprintAsset", &BlueprintComponent::BlueprintAsset),
            Reflect::MakeField("BlueprintName", &BlueprintComponent::BlueprintName)
        )
    };

    struct BlueprintChildComponent {
        entt::entity BlueprintParent = entt::null;
        UUID ComponentId = 0;

        BlueprintChildComponent() = default;
        BlueprintChildComponent(entt::entity parent, UUID compId = 0)
            : BlueprintParent(parent), ComponentId(compId) {}
        ENG_COMPONENT(BlueprintChildComponent, 1)
    };

    struct PrefabComponent {
        AssetHandle PrefabAsset = 0;
        std::string PrefabPath;
        std::string PrefabName;
        bool IsSynchronized = true;
        uint64_t PrefabVersion = 1;
        std::vector<entt::entity> InstanceChildren;
        std::unordered_set<std::string> OverriddenComponents;

        PrefabComponent() = default;
        PrefabComponent(const PrefabComponent&) = default;
        ENG_COMPONENT(PrefabComponent, 1,
            Reflect::MakeField("PrefabAsset", &PrefabComponent::PrefabAsset),
            Reflect::MakeField("PrefabPath", &PrefabComponent::PrefabPath),
            Reflect::MakeField("PrefabName", &PrefabComponent::PrefabName),
            Reflect::MakeField("IsSynchronized", &PrefabComponent::IsSynchronized),
            Reflect::MakeField("PrefabVersion", &PrefabComponent::PrefabVersion)
        )
    };

    struct PrefabChildComponent {
        entt::entity PrefabRoot = entt::null;
        uint32_t ChildIndex = 0;

        PrefabChildComponent() = default;
        PrefabChildComponent(entt::entity root, uint32_t index = 0)
            : PrefabRoot(root), ChildIndex(index) {}
        ENG_COMPONENT(PrefabChildComponent, 1)
    };

    struct NodePathCacheComponent {
        std::unordered_map<std::string, entt::entity> CachedPaths;

        NodePathCacheComponent() = default;
        NodePathCacheComponent(const NodePathCacheComponent&) = default;
        ENG_COMPONENT(NodePathCacheComponent, 1)
    };

    struct SignalConnection {
        std::string SignalName;
        entt::entity TargetEntity = entt::null;
        std::string TargetScriptName;
        std::string TargetMethodName;
        EventHandle Handle;
    };

    struct SignalConnectionComponent {
        std::vector<SignalConnection> Connections;

        SignalConnectionComponent() = default;
        SignalConnectionComponent(const SignalConnectionComponent&) = default;
        ENG_COMPONENT(SignalConnectionComponent, 1)
    };

    struct AudioSourceComponent {
        std::string SoundPath;
        AudioBus Bus = AudioBus::SFX;
        bool IsPlaying = false;
        bool IsLooping = false;
        bool Mute = false;
        bool Is3D = true;
        float Volume = 1.0f;
        float Pitch = 1.0f;
        float MinDistance = 1.0f;
        float MaxDistance = 20.0f;

        // Real-time processed fields
        bool IsPaused = false;
        bool PausedByScene = false;
        float CurrentVolume = 1.0f;
        float OcclusionFactor = 0.0f;

        AudioSourceComponent() = default;
        AudioSourceComponent(const AudioSourceComponent&) = default;
        ENG_COMPONENT(AudioSourceComponent, 1,
            Reflect::MakeField("SoundPath", &AudioSourceComponent::SoundPath),
            Reflect::MakeField("Bus", &AudioSourceComponent::Bus),
            Reflect::MakeField("IsPlaying", &AudioSourceComponent::IsPlaying),
            Reflect::MakeField("IsLooping", &AudioSourceComponent::IsLooping),
            Reflect::MakeField("Mute", &AudioSourceComponent::Mute),
            Reflect::MakeField("Is3D", &AudioSourceComponent::Is3D),
            Reflect::MakeField("Volume", &AudioSourceComponent::Volume),
            Reflect::MakeField("Pitch", &AudioSourceComponent::Pitch),
            Reflect::MakeField("MinDistance", &AudioSourceComponent::MinDistance),
            Reflect::MakeField("MaxDistance", &AudioSourceComponent::MaxDistance)
        )
    };

    struct AudioListenerComponent {
        bool IsActive = true;

        AudioListenerComponent() = default;
        AudioListenerComponent(const AudioListenerComponent&) = default;
        ENG_COMPONENT(AudioListenerComponent, 1,
            Reflect::MakeField("IsActive", &AudioListenerComponent::IsActive)
        )
    };

    struct PostProcessVolumeComponent {
        bool Enabled = true;
        bool Unbound = true; // Global volume affecting the entire scene (Unreal Engine style)
        float Priority = 0.0f;
        float BlendWeight = 1.0f;

        AutoExposureSettings AutoExposure;

        // Bloom overrides
        bool OverrideBloom = false;
        bool BloomEnabled = true;
        float BloomThreshold = 0.8f;
        float BloomIntensity = 0.3f;

        // SSAO overrides
        bool OverrideSSAO = false;
        bool SSAOEnabled = true;
        float SSAORadius = 0.5f;
        float SSAOIntensity = 1.0f;

        // SSR overrides
        bool OverrideSSR = false;
        bool SSREnabled = true;
        float SSRMaxRoughness = 0.65f;
        float SSRIntensity = 1.0f;
        int SSRSteps = 40;

        // Depth of Field (DoF) overrides
        bool OverrideDoF = false;
        bool DoFEnabled = false;
        float DoFFocusDistance = 10.0f;
        float DoFFocusRange = 5.0f;
        float DoFBokehRadius = 6.0f;
        float DoFAperture = 2.8f;
        float DoFFocalLength = 50.0f;

        // Motion Blur overrides
        bool OverrideMotionBlur = false;
        bool MotionBlurEnabled = false;
        float MotionBlurIntensity = 1.0f;
        int MotionBlurSampleCount = 8;
        float MotionBlurMaxVelocity = 40.0f;

        PostProcessVolumeComponent() = default;
        PostProcessVolumeComponent(const PostProcessVolumeComponent&) = default;

        ENG_COMPONENT(PostProcessVolumeComponent, 1,
            Reflect::MakeField("Enabled", &PostProcessVolumeComponent::Enabled),
            Reflect::MakeField("Unbound", &PostProcessVolumeComponent::Unbound),
            Reflect::MakeField("Priority", &PostProcessVolumeComponent::Priority).Advanced(),
            Reflect::MakeField("BlendWeight", &PostProcessVolumeComponent::BlendWeight).Advanced(),
            Reflect::MakeField("OverrideBloom", &PostProcessVolumeComponent::OverrideBloom).Advanced(),
            Reflect::MakeField("BloomEnabled", &PostProcessVolumeComponent::BloomEnabled),
            Reflect::MakeField("BloomThreshold", &PostProcessVolumeComponent::BloomThreshold).Advanced(),
            Reflect::MakeField("BloomIntensity", &PostProcessVolumeComponent::BloomIntensity),
            Reflect::MakeField("OverrideSSAO", &PostProcessVolumeComponent::OverrideSSAO).Advanced(),
            Reflect::MakeField("SSAOEnabled", &PostProcessVolumeComponent::SSAOEnabled),
            Reflect::MakeField("SSAORadius", &PostProcessVolumeComponent::SSAORadius).Advanced(),
            Reflect::MakeField("SSAOIntensity", &PostProcessVolumeComponent::SSAOIntensity),
            Reflect::MakeField("OverrideSSR", &PostProcessVolumeComponent::OverrideSSR).Advanced(),
            Reflect::MakeField("SSREnabled", &PostProcessVolumeComponent::SSREnabled),
            Reflect::MakeField("SSRMaxRoughness", &PostProcessVolumeComponent::SSRMaxRoughness).Advanced(),
            Reflect::MakeField("SSRIntensity", &PostProcessVolumeComponent::SSRIntensity),
            Reflect::MakeField("SSRSteps", &PostProcessVolumeComponent::SSRSteps).Advanced(),
            Reflect::MakeField("OverrideDoF", &PostProcessVolumeComponent::OverrideDoF).Advanced(),
            Reflect::MakeField("DoFEnabled", &PostProcessVolumeComponent::DoFEnabled),
            Reflect::MakeField("DoFFocusDistance", &PostProcessVolumeComponent::DoFFocusDistance),
            Reflect::MakeField("DoFFocusRange", &PostProcessVolumeComponent::DoFFocusRange).Advanced(),
            Reflect::MakeField("DoFBokehRadius", &PostProcessVolumeComponent::DoFBokehRadius).Advanced(),
            Reflect::MakeField("DoFAperture", &PostProcessVolumeComponent::DoFAperture).Advanced(),
            Reflect::MakeField("DoFFocalLength", &PostProcessVolumeComponent::DoFFocalLength).Advanced(),
            Reflect::MakeField("OverrideMotionBlur", &PostProcessVolumeComponent::OverrideMotionBlur).Advanced(),
            Reflect::MakeField("MotionBlurEnabled", &PostProcessVolumeComponent::MotionBlurEnabled),
            Reflect::MakeField("MotionBlurIntensity", &PostProcessVolumeComponent::MotionBlurIntensity),
            Reflect::MakeField("MotionBlurSampleCount", &PostProcessVolumeComponent::MotionBlurSampleCount).Advanced(),
            Reflect::MakeField("MotionBlurMaxVelocity", &PostProcessVolumeComponent::MotionBlurMaxVelocity).Advanced(),
            Reflect::MakeField("AutoExposure", &PostProcessVolumeComponent::AutoExposure).Advanced()
        )
    };

    ENG_CLASS()
    struct PlayerControllerComponent {
        ENG_PROPERTY(Min=0.0f, Max=100.0f)
        float MoveSpeed = 5.0f;

        ENG_PROPERTY()
        bool IsSprinting = false;

        ENG_FUNCTION(Callable, ConsoleCommand, Category="Movement")
        void SetMoveSpeed(float speed) { MoveSpeed = speed; }

        ENG_FUNCTION(Pure, Callable)
        float GetMoveSpeed() const { return MoveSpeed; }

#include "PlayerControllerComponent.generated.h"
    };

    struct CameraSpringArmComponent {
        float TargetArmLength = 3.5f;
        glm::vec3 SocketOffset = { 0.0f, 1.6f, 0.0f };
        glm::vec3 TargetOffset = { 0.0f, 0.0f, 0.0f };
        bool EnableCameraLag = true;
        float CameraLagSpeed = 10.0f;
        bool DoCollisionTest = true;
        float ProbeSize = 0.25f;
        bool InheritPitch = true;
        bool InheritYaw = true;
        bool InheritRoll = false;

        // Controller Rotation & Orbit State
        float Pitch = 15.0f;
        float Yaw = 0.0f;
        float Roll = 0.0f;
        float MinPitch = -80.0f;
        float MaxPitch = 80.0f;
        float MouseSensitivity = 0.18f;
        glm::vec3 CurrentArmPos = { 0.0f, 0.0f, 0.0f };
        bool ArmInitialized = false;
        entt::entity CachedCameraEntity = entt::null;

        CameraSpringArmComponent() = default;
        CameraSpringArmComponent(const CameraSpringArmComponent&) = default;
        ENG_COMPONENT(CameraSpringArmComponent, 1,
            Reflect::MakeField("TargetArmLength", &CameraSpringArmComponent::TargetArmLength),
            Reflect::MakeField("SocketOffset", &CameraSpringArmComponent::SocketOffset),
            Reflect::MakeField("TargetOffset", &CameraSpringArmComponent::TargetOffset),
            Reflect::MakeField("EnableCameraLag", &CameraSpringArmComponent::EnableCameraLag),
            Reflect::MakeField("CameraLagSpeed", &CameraSpringArmComponent::CameraLagSpeed),
            Reflect::MakeField("DoCollisionTest", &CameraSpringArmComponent::DoCollisionTest),
            Reflect::MakeField("ProbeSize", &CameraSpringArmComponent::ProbeSize),
            Reflect::MakeField("InheritPitch", &CameraSpringArmComponent::InheritPitch),
            Reflect::MakeField("InheritYaw", &CameraSpringArmComponent::InheritYaw),
            Reflect::MakeField("InheritRoll", &CameraSpringArmComponent::InheritRoll),
            Reflect::MakeField("Pitch", &CameraSpringArmComponent::Pitch),
            Reflect::MakeField("Yaw", &CameraSpringArmComponent::Yaw),
            Reflect::MakeField("MinPitch", &CameraSpringArmComponent::MinPitch),
            Reflect::MakeField("MaxPitch", &CameraSpringArmComponent::MaxPitch),
            Reflect::MakeField("MouseSensitivity", &CameraSpringArmComponent::MouseSensitivity)
        )
    };

    struct PhysicalMaterialComponent {
        EPhysicalSurface SurfaceType = EPhysicalSurface::Default;
        float Friction = 0.6f;
        float Restitution = 0.2f;
        float Density = 1000.0f;
        std::string MaterialName = "Default";

        PhysicalMaterialComponent() = default;
        PhysicalMaterialComponent(const PhysicalMaterialComponent&) = default;
        PhysicalMaterialComponent(EPhysicalSurface surface) : SurfaceType(surface) {}

        ENG_COMPONENT(PhysicalMaterialComponent, 1,
            Reflect::MakeField("SurfaceType", &PhysicalMaterialComponent::SurfaceType),
            Reflect::MakeField("Friction", &PhysicalMaterialComponent::Friction),
            Reflect::MakeField("Restitution", &PhysicalMaterialComponent::Restitution),
            Reflect::MakeField("Density", &PhysicalMaterialComponent::Density),
            Reflect::MakeField("MaterialName", &PhysicalMaterialComponent::MaterialName)
        )
    };

    struct PhysicsImpactSoundComponent {
        std::string SoundPath = "EngineContent/Sounds/Impact_Wood.wav";
        float MinImpactVelocity = 1.0f;
        float MaxImpactVelocity = 15.0f;
        float VolumeScale = 1.0f;
        float Cooldown = 0.12f;
        float LastImpactTime = -1.0f;
        EPhysicalSurface SurfaceType = EPhysicalSurface::Wood;
        std::string LastPlayedSound = "";
        float LastImpactVelocity = 0.0f;
        float LastImpactVolume = 0.0f;
        EPhysicalSurface LastHitSurface = EPhysicalSurface::Default;

        PhysicsImpactSoundComponent() = default;
        PhysicsImpactSoundComponent(const PhysicsImpactSoundComponent&) = default;
        ENG_COMPONENT(PhysicsImpactSoundComponent, 1,
            Reflect::MakeField("SoundPath", &PhysicsImpactSoundComponent::SoundPath),
            Reflect::MakeField("MinImpactVelocity", &PhysicsImpactSoundComponent::MinImpactVelocity),
            Reflect::MakeField("MaxImpactVelocity", &PhysicsImpactSoundComponent::MaxImpactVelocity),
            Reflect::MakeField("VolumeScale", &PhysicsImpactSoundComponent::VolumeScale),
            Reflect::MakeField("Cooldown", &PhysicsImpactSoundComponent::Cooldown),
            Reflect::MakeField("SurfaceType", &PhysicsImpactSoundComponent::SurfaceType)
        )
    };

    struct NavMeshBoundsComponent {
        glm::vec3 Center = { 0.0f, 0.0f, 0.0f };
        glm::vec3 Extents = { 40.0f, 10.0f, 40.0f };
        bool DynamicUpdate = true;

        NavMeshBoundsComponent() = default;
        NavMeshBoundsComponent(const NavMeshBoundsComponent&) = default;
        ENG_COMPONENT(NavMeshBoundsComponent, 1,
            Reflect::MakeField("Center", &NavMeshBoundsComponent::Center),
            Reflect::MakeField("Extents", &NavMeshBoundsComponent::Extents),
            Reflect::MakeField("DynamicUpdate", &NavMeshBoundsComponent::DynamicUpdate)
        )
    };

    struct FloatingHealthBarComponent {
        bool Enabled = true;
        float HeightOffset = 2.1f;
        float BarWidth = 1.0f;
        float BarHeight = 0.08f;
        bool ShowPoise = true;
        float PoiseBarHeight = 0.04f;
        glm::vec4 HealthColor = { 0.2f, 0.85f, 0.3f, 1.0f };
        glm::vec4 LowHealthColor = { 0.85f, 0.2f, 0.2f, 1.0f };
        glm::vec4 PoiseColor = { 0.95f, 0.8f, 0.2f, 1.0f };
        glm::vec4 BackgroundColor = { 0.12f, 0.12f, 0.12f, 0.85f };
        bool BillboardToCamera = true;
        bool HideWhenFull = false;
        bool FadeOutOnDeath = true;
        float FadeDuration = 1.5f;
        float FadeTimer = 0.0f;

        FloatingHealthBarComponent() = default;
        FloatingHealthBarComponent(const FloatingHealthBarComponent&) = default;
        ENG_COMPONENT(FloatingHealthBarComponent, 1,
            Reflect::MakeField("Enabled", &FloatingHealthBarComponent::Enabled),
            Reflect::MakeField("HeightOffset", &FloatingHealthBarComponent::HeightOffset),
            Reflect::MakeField("BarWidth", &FloatingHealthBarComponent::BarWidth),
            Reflect::MakeField("BarHeight", &FloatingHealthBarComponent::BarHeight),
            Reflect::MakeField("ShowPoise", &FloatingHealthBarComponent::ShowPoise),
            Reflect::MakeField("BillboardToCamera", &FloatingHealthBarComponent::BillboardToCamera),
            Reflect::MakeField("HideWhenFull", &FloatingHealthBarComponent::HideWhenFull)
        )
    };

    enum class GPUParticleType : uint32_t {
        Sparks = 0,
        Smoke  = 1,
        Fire   = 2,
        Rain   = 3,
        Custom = 4
    };

    struct ParticleEmitterComponent {
        GPUParticleType Type = GPUParticleType::Sparks;
        uint32_t MaxParticles = 10000;
        float SpawnRate = 250.0f;
        float Lifetime = 2.5f;
        float Size = 0.15f;
        float InitialSpeed = 8.0f;
        float Spread = 0.75f;
        glm::vec3 Gravity = { 0.0f, -9.81f, 0.0f };
        float Bounce = 0.55f;
        float CollisionDamping = 0.85f;
        float CollisionThickness = 0.25f;
        bool EnableDepthCollision = true;
        bool Active = true;
        glm::vec4 ColorStart = { 1.0f, 0.8f, 0.3f, 1.0f };
        glm::vec4 ColorEnd = { 1.0f, 0.2f, 0.05f, 0.0f };

        ParticleEmitterComponent() = default;
        ParticleEmitterComponent(const ParticleEmitterComponent&) = default;
        ENG_COMPONENT(ParticleEmitterComponent, 1,
            Reflect::MakeField("Type", &ParticleEmitterComponent::Type),
            Reflect::MakeField("MaxParticles", &ParticleEmitterComponent::MaxParticles),
            Reflect::MakeField("SpawnRate", &ParticleEmitterComponent::SpawnRate),
            Reflect::MakeField("Lifetime", &ParticleEmitterComponent::Lifetime),
            Reflect::MakeField("Size", &ParticleEmitterComponent::Size),
            Reflect::MakeField("InitialSpeed", &ParticleEmitterComponent::InitialSpeed),
            Reflect::MakeField("Spread", &ParticleEmitterComponent::Spread),
            Reflect::MakeField("Gravity", &ParticleEmitterComponent::Gravity),
            Reflect::MakeField("Bounce", &ParticleEmitterComponent::Bounce),
            Reflect::MakeField("CollisionDamping", &ParticleEmitterComponent::CollisionDamping),
            Reflect::MakeField("CollisionThickness", &ParticleEmitterComponent::CollisionThickness),
            Reflect::MakeField("EnableDepthCollision", &ParticleEmitterComponent::EnableDepthCollision),
            Reflect::MakeField("Active", &ParticleEmitterComponent::Active),
            Reflect::MakeField("ColorStart", &ParticleEmitterComponent::ColorStart),
            Reflect::MakeField("ColorEnd", &ParticleEmitterComponent::ColorEnd)
        )
    };

    /// Auto-destroys transient spawned VFX/particle burst entities after TimeRemaining elapses.
    struct TransientVFXComponent {
        float TimeRemaining = 1.0f;

        TransientVFXComponent() = default;
        TransientVFXComponent(const TransientVFXComponent&) = default;
        ENG_COMPONENT(TransientVFXComponent, 1,
            Reflect::MakeField("TimeRemaining", &TransientVFXComponent::TimeRemaining)
        )
    };

    enum class DecalBlendMode : uint32_t {
        Translucent = 0, // Albedo, Normal, Roughness, Metallic blended with surface
        Stain       = 1, // Multiplies Albedo (dirt, blood, mud, scorched markings)
        NormalOnly  = 2, // Perturbs normal map & roughness (wetness, footprints, puddles, cracks)
        Emissive    = 3, // Additive glowing decals (sci-fi runes, glowing signs, neon embers)
        AlbedoOnly  = 4  // Color overlay without altering normals
    };

    struct ENGIVIX_API DecalComponent {
        bool Enabled = true;
        DecalBlendMode BlendMode = DecalBlendMode::Translucent;
        glm::vec4 DecalColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        float Opacity = 1.0f;
        float Roughness = 0.5f;
        float Metallic = 0.0f;
        float NormalStrength = 1.0f;
        float EmissiveIntensity = 0.0f;
        glm::vec3 EmissiveColor = { 1.0f, 1.0f, 1.0f };
        float AngleCutoff = 0.1f;    // Cosine cutoff for angle attenuation
        float AngleFadeRange = 0.2f; // Fade transition range
        int32_t SortOrder = 0;       // Higher sort order renders on top
        std::string AlbedoTexturePath;
        std::string NormalTexturePath;
        std::string MaterialTexturePath;
        Ref<Texture2D> AlbedoTexture = nullptr;
        Ref<Texture2D> NormalTexture = nullptr;
        Ref<Texture2D> MaterialTexture = nullptr;

        DecalComponent();
        ~DecalComponent();
        DecalComponent(const DecalComponent&);
        DecalComponent& operator=(const DecalComponent&);
        DecalComponent(DecalComponent&&) noexcept;
        DecalComponent& operator=(DecalComponent&&) noexcept;
        ENG_COMPONENT(DecalComponent, 1,
            Reflect::MakeField("Enabled", &DecalComponent::Enabled),
            Reflect::MakeField("BlendMode", &DecalComponent::BlendMode),
            Reflect::MakeField("DecalColor", &DecalComponent::DecalColor),
            Reflect::MakeField("Opacity", &DecalComponent::Opacity),
            Reflect::MakeField("Roughness", &DecalComponent::Roughness),
            Reflect::MakeField("Metallic", &DecalComponent::Metallic),
            Reflect::MakeField("NormalStrength", &DecalComponent::NormalStrength),
            Reflect::MakeField("EmissiveIntensity", &DecalComponent::EmissiveIntensity),
            Reflect::MakeField("EmissiveColor", &DecalComponent::EmissiveColor),
            Reflect::MakeField("AngleCutoff", &DecalComponent::AngleCutoff).Advanced(),
            Reflect::MakeField("AngleFadeRange", &DecalComponent::AngleFadeRange).Advanced(),
            Reflect::MakeField("SortOrder", &DecalComponent::SortOrder),
            Reflect::MakeField("AlbedoTexturePath", &DecalComponent::AlbedoTexturePath),
            Reflect::MakeField("NormalTexturePath", &DecalComponent::NormalTexturePath),
            Reflect::MakeField("MaterialTexturePath", &DecalComponent::MaterialTexturePath)
        )
    };

    struct VolumetricCloudsComponent {
        bool Enabled = true;
        float CloudCoverage = 0.45f;         // 0.0 (clear sky) to 1.0 (heavy overcast)
        float CloudDensity = 0.02f;          // Cloud mass density multiplier
        float CloudHeightMin = 1500.0f;      // Cloud base altitude in meters
        float CloudHeightMax = 4000.0f;      // Cloud top altitude in meters
        glm::vec3 WindDirection = { 1.0f, 0.0f, 0.5f }; // Wind vector
        float WindSpeed = 25.0f;             // Wind speed in m/s
        float Absorption = 0.0035f;          // Beer-Lambert light extinction coefficient
        float Scattering = 0.005f;           // Henyey-Greenstein scattering coefficient
        float ScatteringAnisotropy = 0.7f;   // Forward scattering asymmetry factor g
        float DetailScale = 0.0005f;         // Micro-detail noise frequency
        float DetailStrength = 0.35f;        // Detail erosion strength
        uint32_t RaySteps = 48;              // Primary view raymarch steps
        uint32_t LightSteps = 6;             // Secondary shadow/light steps to sun
        float SilverLiningIntensity = 0.8f;  // Forward rim lighting boost
        float SilverLiningSpread = 0.7f;     // Phase angular spread
        float MultiScattering = 0.5f;        // Multi-scattering approximation factor
        float WeatherScale = 0.00008f;       // Macro weather map frequency
        glm::vec3 BaseColor = { 1.0f, 1.0f, 1.0f }; // Cloud base albedo tint

        VolumetricCloudsComponent() = default;
        VolumetricCloudsComponent(const VolumetricCloudsComponent&) = default;
        ENG_COMPONENT(VolumetricCloudsComponent, 1,
            Reflect::MakeField("Enabled", &VolumetricCloudsComponent::Enabled),
            Reflect::MakeField("CloudCoverage", &VolumetricCloudsComponent::CloudCoverage),
            Reflect::MakeField("CloudDensity", &VolumetricCloudsComponent::CloudDensity),
            Reflect::MakeField("CloudHeightMin", &VolumetricCloudsComponent::CloudHeightMin),
            Reflect::MakeField("CloudHeightMax", &VolumetricCloudsComponent::CloudHeightMax),
            Reflect::MakeField("WindDirection", &VolumetricCloudsComponent::WindDirection),
            Reflect::MakeField("WindSpeed", &VolumetricCloudsComponent::WindSpeed),
            Reflect::MakeField("Absorption", &VolumetricCloudsComponent::Absorption).Advanced(),
            Reflect::MakeField("Scattering", &VolumetricCloudsComponent::Scattering).Advanced(),
            Reflect::MakeField("ScatteringAnisotropy", &VolumetricCloudsComponent::ScatteringAnisotropy).Advanced(),
            Reflect::MakeField("DetailScale", &VolumetricCloudsComponent::DetailScale).Advanced(),
            Reflect::MakeField("DetailStrength", &VolumetricCloudsComponent::DetailStrength).Advanced(),
            Reflect::MakeField("RaySteps", &VolumetricCloudsComponent::RaySteps),
            Reflect::MakeField("LightSteps", &VolumetricCloudsComponent::LightSteps).Advanced(),
            Reflect::MakeField("SilverLiningIntensity", &VolumetricCloudsComponent::SilverLiningIntensity),
            Reflect::MakeField("SilverLiningSpread", &VolumetricCloudsComponent::SilverLiningSpread).Advanced(),
            Reflect::MakeField("MultiScattering", &VolumetricCloudsComponent::MultiScattering).Advanced(),
            Reflect::MakeField("WeatherScale", &VolumetricCloudsComponent::WeatherScale).Advanced(),
            Reflect::MakeField("BaseColor", &VolumetricCloudsComponent::BaseColor)
        )
    };

    struct DayNightCycleComponent {
        bool Enabled = true;
        float TimeOfDay = 12.0f;              // 0.0f - 24.0f hours (12 = solar noon)
        float DayDurationInSeconds = 120.0f;  // Real seconds for a full 24h day (0 = paused)
        float TimeScale = 1.0f;               // Speed multiplier
        float SunInclination = 60.0f;         // Sun maximum elevation tilt in degrees
        float SunAzimuth = 15.0f;             // Solar orbital azimuth in degrees
        glm::vec3 SunColorDay = { 1.0f, 0.96f, 0.88f };
        glm::vec3 SunColorSunset = { 1.0f, 0.42f, 0.12f };
        glm::vec3 SunColorDusk = { 0.45f, 0.15f, 0.2f };
        glm::vec3 MoonColor = { 0.35f, 0.45f, 0.70f };
        glm::vec3 AmbientDay = { 0.15f, 0.18f, 0.25f };
        glm::vec3 AmbientNight = { 0.015f, 0.02f, 0.04f };
        float SunIntensity = 20.0f;
        float MoonIntensity = 1.5f;
        float StarsIntensity = 1.0f;

        // Runtime computed states
        glm::vec3 SunDirection = { 0.0f, -1.0f, 0.0f };
        glm::vec3 MoonDirection = { 0.0f, 1.0f, 0.0f };
        glm::vec3 CurrentLightDirection = { 0.0f, -1.0f, 0.0f };
        glm::vec3 CurrentLightColor = { 1.0f, 0.96f, 0.88f };
        float CurrentLightIntensity = 20.0f;
        glm::vec3 CurrentAmbientColor = { 0.15f, 0.18f, 0.25f };
        glm::vec3 CurrentSkyTint = { 1.0f, 1.0f, 1.0f };
        glm::vec3 CurrentHorizonTint = { 1.0f, 1.0f, 1.0f };
        float StarsVisibility = 0.0f;

        void Evaluate(float time) {
            const float PI_VAL = 3.14159265358979323846f;
            float theta = ((time - 6.0f) / 24.0f) * 2.0f * PI_VAL;
            float incRad = glm::radians(SunInclination);
            float azRad = glm::radians(SunAzimuth);

            float sunY = std::sin(theta) * std::sin(incRad);
            float r = std::cos(theta);
            float sunX = r * std::cos(azRad) - std::sin(theta) * std::cos(incRad) * std::sin(azRad);
            float sunZ = r * std::sin(azRad) + std::sin(theta) * std::cos(incRad) * std::cos(azRad);
            glm::vec3 sunDirToLight = glm::normalize(glm::vec3(sunX, sunY, sunZ));
            if (glm::length(sunDirToLight) < 0.001f) sunDirToLight = glm::vec3(0.0f, 1.0f, 0.0f);

            SunDirection = -sunDirToLight;
            MoonDirection = sunDirToLight;

            float sunElevation = sunDirToLight.y;

            if (sunElevation > 0.2f) {
                CurrentLightDirection = SunDirection;
                CurrentLightColor = SunColorDay;
                CurrentLightIntensity = SunIntensity;
                CurrentAmbientColor = AmbientDay;
                CurrentSkyTint = glm::vec3(1.0f, 1.0f, 1.0f);
                CurrentHorizonTint = glm::vec3(1.0f, 1.0f, 1.0f);
                StarsVisibility = 0.0f;
            } else if (sunElevation > 0.0f) {
                float t = sunElevation / 0.2f;
                CurrentLightDirection = SunDirection;
                CurrentLightColor = glm::mix(SunColorSunset, SunColorDay, t);
                CurrentLightIntensity = glm::mix(SunIntensity * 0.5f, SunIntensity, t);
                CurrentAmbientColor = glm::mix(AmbientNight * 2.0f, AmbientDay, t);
                CurrentSkyTint = glm::mix(glm::vec3(0.85f, 0.45f, 0.35f), glm::vec3(1.0f, 1.0f, 1.0f), t);
                CurrentHorizonTint = glm::mix(glm::vec3(1.0f, 0.55f, 0.2f), glm::vec3(1.0f, 1.0f, 1.0f), t);
                StarsVisibility = 0.0f;
            } else if (sunElevation > -0.1f) {
                float t = (sunElevation + 0.1f) / 0.1f;
                CurrentLightDirection = SunDirection;
                CurrentLightColor = glm::mix(SunColorDusk, SunColorSunset, t);
                CurrentLightIntensity = glm::mix(MoonIntensity, SunIntensity * 0.5f, t);
                CurrentAmbientColor = glm::mix(AmbientNight, AmbientNight * 2.0f, t);
                CurrentSkyTint = glm::mix(glm::vec3(0.15f, 0.15f, 0.3f), glm::vec3(0.85f, 0.45f, 0.35f), t);
                CurrentHorizonTint = glm::mix(glm::vec3(0.35f, 0.18f, 0.25f), glm::vec3(1.0f, 0.55f, 0.2f), t);
                StarsVisibility = (1.0f - t) * StarsIntensity;
            } else {
                CurrentLightDirection = MoonDirection;
                CurrentLightColor = MoonColor;
                CurrentLightIntensity = MoonIntensity;
                CurrentAmbientColor = AmbientNight;
                CurrentSkyTint = glm::vec3(0.04f, 0.06f, 0.12f);
                CurrentHorizonTint = glm::vec3(0.08f, 0.10f, 0.18f);
                StarsVisibility = StarsIntensity;
            }
        }

        void Update(float deltaTime) {
            if (!Enabled) return;
            if (DayDurationInSeconds > 0.001f) {
                float hoursPerSecond = 24.0f / DayDurationInSeconds;
                TimeOfDay += hoursPerSecond * TimeScale * deltaTime;
                while (TimeOfDay >= 24.0f) TimeOfDay -= 24.0f;
                while (TimeOfDay < 0.0f) TimeOfDay += 24.0f;
            }
            Evaluate(TimeOfDay);
        }

        DayNightCycleComponent() {
            Evaluate(TimeOfDay);
        }
        DayNightCycleComponent(const DayNightCycleComponent&) = default;
        ENG_COMPONENT(DayNightCycleComponent, 1,
            Reflect::MakeField("Enabled", &DayNightCycleComponent::Enabled),
            Reflect::MakeField("TimeOfDay", &DayNightCycleComponent::TimeOfDay),
            Reflect::MakeField("DayDurationInSeconds", &DayNightCycleComponent::DayDurationInSeconds),
            Reflect::MakeField("TimeScale", &DayNightCycleComponent::TimeScale),
            Reflect::MakeField("SunInclination", &DayNightCycleComponent::SunInclination),
            Reflect::MakeField("SunAzimuth", &DayNightCycleComponent::SunAzimuth),
            Reflect::MakeField("SunColorDay", &DayNightCycleComponent::SunColorDay),
            Reflect::MakeField("SunColorSunset", &DayNightCycleComponent::SunColorSunset),
            Reflect::MakeField("SunColorDusk", &DayNightCycleComponent::SunColorDusk),
            Reflect::MakeField("MoonColor", &DayNightCycleComponent::MoonColor),
            Reflect::MakeField("AmbientDay", &DayNightCycleComponent::AmbientDay),
            Reflect::MakeField("AmbientNight", &DayNightCycleComponent::AmbientNight),
            Reflect::MakeField("SunIntensity", &DayNightCycleComponent::SunIntensity),
            Reflect::MakeField("MoonIntensity", &DayNightCycleComponent::MoonIntensity),
            Reflect::MakeField("StarsIntensity", &DayNightCycleComponent::StarsIntensity)
        )
    };

    struct MeshletComponent {
        bool Enabled = true;
        bool EnableConeCulling = true;
        bool EnableDistanceLOD = true;
        bool EnableHiZCulling = true;
        float LODDistanceBias = 1.0f;
        float MaxDrawDistance = 1000.0f;
        uint32_t MeshletCount = 0;

        MeshletComponent() = default;
        MeshletComponent(const MeshletComponent&) = default;
        ENG_COMPONENT(MeshletComponent, 1,
            Reflect::MakeField("Enabled", &MeshletComponent::Enabled),
            Reflect::MakeField("EnableConeCulling", &MeshletComponent::EnableConeCulling),
            Reflect::MakeField("EnableDistanceLOD", &MeshletComponent::EnableDistanceLOD),
            Reflect::MakeField("EnableHiZCulling", &MeshletComponent::EnableHiZCulling),
            Reflect::MakeField("LODDistanceBias", &MeshletComponent::LODDistanceBias),
            Reflect::MakeField("MaxDrawDistance", &MeshletComponent::MaxDrawDistance),
            Reflect::MakeField("MeshletCount", &MeshletComponent::MeshletCount)
        )
    };

    struct RayTracingComponent {
        bool Enabled = true;
        bool EnableShadows = true;
        bool EnableReflections = true;
        float ShadowPenumbraAngle = 1.5f;        // Light penumbra soft angle (degrees)
        uint32_t ShadowSamples = 4;              // Samples per pixel for RT shadows
        float ReflectionMaxDistance = 100.0f;    // Maximum ray tracing reflection distance
        float ReflectionRoughnessCutoff = 0.6f;  // Surfaces with roughness above this skip RT reflections
        uint32_t ReflectionSamples = 1;          // Reflection rays per pixel

        RayTracingComponent() = default;
        RayTracingComponent(const RayTracingComponent&) = default;
        ENG_COMPONENT(RayTracingComponent, 1,
            Reflect::MakeField("Enabled", &RayTracingComponent::Enabled),
            Reflect::MakeField("EnableShadows", &RayTracingComponent::EnableShadows),
            Reflect::MakeField("EnableReflections", &RayTracingComponent::EnableReflections),
            Reflect::MakeField("ShadowPenumbraAngle", &RayTracingComponent::ShadowPenumbraAngle),
            Reflect::MakeField("ShadowSamples", &RayTracingComponent::ShadowSamples),
            Reflect::MakeField("ReflectionMaxDistance", &RayTracingComponent::ReflectionMaxDistance),
            Reflect::MakeField("ReflectionRoughnessCutoff", &RayTracingComponent::ReflectionRoughnessCutoff),
            Reflect::MakeField("ReflectionSamples", &RayTracingComponent::ReflectionSamples)
        )
    };

    enum class SSSProfileType : uint32_t {
        Skin = 0,           // Human skin with deep red/orange blood diffusion
        Foliage = 1,        // Two-sided foliage/leaves with green/yellow transmission
        Marble = 2,         // White/cream translucent stone/wax
        Custom = 3          // Custom subsurface color and radius
    };

    struct SubsurfaceScatteringComponent {
        bool Enabled = true;
        SSSProfileType Profile = SSSProfileType::Skin;
        glm::vec3 SubsurfaceColor = glm::vec3(0.95f, 0.45f, 0.35f);    // Deep scattering tint (skin hemoglobin / blood)
        glm::vec3 TransmissionColor = glm::vec3(1.0f, 0.25f, 0.15f);  // Backlit transmission glow (ears / nostrils)
        float ScatteringRadius = 1.2f;                                 // Diffusion distance in world units (mm scale)
        float Thickness = 0.5f;                                        // Surface thickness / transmission depth scale
        float CurvatureScale = 1.0f;                                   // Normal curvature enhancement for pre-integrated skin
        float TransmissionIntensity = 1.0f;                            // Backlit transmission glow intensity
        float Distortion = 0.85f;                                      // Normal distortion for backlit refraction
        uint32_t SampleCount = 11;                                     // Kernel samples for screen-space blur (separable SSS)

        SubsurfaceScatteringComponent() = default;
        SubsurfaceScatteringComponent(const SubsurfaceScatteringComponent&) = default;
        ENG_COMPONENT(SubsurfaceScatteringComponent, 1,
            Reflect::MakeField("Enabled", &SubsurfaceScatteringComponent::Enabled),
            Reflect::MakeField("SubsurfaceColor", &SubsurfaceScatteringComponent::SubsurfaceColor),
            Reflect::MakeField("TransmissionColor", &SubsurfaceScatteringComponent::TransmissionColor),
            Reflect::MakeField("ScatteringRadius", &SubsurfaceScatteringComponent::ScatteringRadius),
            Reflect::MakeField("Thickness", &SubsurfaceScatteringComponent::Thickness),
            Reflect::MakeField("CurvatureScale", &SubsurfaceScatteringComponent::CurvatureScale),
            Reflect::MakeField("TransmissionIntensity", &SubsurfaceScatteringComponent::TransmissionIntensity),
            Reflect::MakeField("Distortion", &SubsurfaceScatteringComponent::Distortion),
            Reflect::MakeField("SampleCount", &SubsurfaceScatteringComponent::SampleCount)
        )
    };

}
