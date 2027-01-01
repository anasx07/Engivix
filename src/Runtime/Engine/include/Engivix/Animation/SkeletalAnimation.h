#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Animation/BlendSpace2D.h"
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Engivix {

    constexpr int MAX_BONES_SUPPORTED = 100;

    struct BoneInfo {
        int ID = -1;
        glm::mat4 OffsetMatrix = glm::mat4(1.0f);
    };

    struct KeyPosition {
        glm::vec3 Position = glm::vec3(0.0f);
        float TimeStamp = 0.0f;
    };

    struct KeyRotation {
        glm::quat Orientation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        float TimeStamp = 0.0f;
    };

    struct KeyScale {
        glm::vec3 Scale = glm::vec3(1.0f);
        float TimeStamp = 0.0f;
    };

    class ENGIVIX_API BoneChannel {
    public:
        std::string Name;
        std::vector<KeyPosition> Positions;
        std::vector<KeyRotation> Rotations;
        std::vector<KeyScale> Scales;

        glm::mat4 Interpolate(float animationTime) const;
        glm::vec3 InterpolatePosition(float animationTime) const;
        glm::quat InterpolateRotation(float animationTime) const;
        glm::vec3 InterpolateScale(float animationTime) const;

    private:
        int GetPositionIndex(float animationTime) const;
        int GetRotationIndex(float animationTime) const;
        int GetScaleIndex(float animationTime) const;
        float GetScaleFactor(float lastTimeStamp, float nextTimeStamp, float animationTime) const;
    };

    struct SkeletonNode {
        std::string Name;
        glm::mat4 Transformation = glm::mat4(1.0f);
        std::vector<SkeletonNode> Children;
    };

    // Cache-friendly topologically sorted bone node (ParentIndex < index for all non-root nodes).
    struct FlatBone {
        glm::mat4 LocalTransform = glm::mat4(1.0f);
        glm::mat4 OffsetMatrix = glm::mat4(1.0f);
        uint16_t ParentIndex = UINT16_MAX;
        int16_t BoneID = -1;
        uint8_t AimFlags = 0; // bit 0 = spine, bit 1 = head
        uint8_t Reserved = 0;
    };

    class ENGIVIX_API Skeleton : public Asset {
    public:
        Skeleton() = default;
        ~Skeleton() override = default;

        std::unordered_map<std::string, BoneInfo> BoneInfoMap;
        int BoneCounter = 0;
        SkeletonNode RootNode;
        glm::mat4 GlobalInverseTransform = glm::mat4(1.0f);

        bool HasBone(const std::string& name) const {
            return BoneInfoMap.find(name) != BoneInfoMap.end();
        }

        int GetBoneID(const std::string& name) const {
            auto it = BoneInfoMap.find(name);
            return (it != BoneInfoMap.end()) ? it->second.ID : -1;
        }

        const BoneInfo* GetBoneInfo(const std::string& name) const {
            auto it = BoneInfoMap.find(name);
            return (it != BoneInfoMap.end()) ? &it->second : nullptr;
        }

        void GetAllBoneNames(std::vector<std::string>& outNames) const;

        bool SaveToExskel(const std::string& exskelPath) const;
        static Ref<Skeleton> LoadFromExskel(const std::string& exskelPath);
        static Ref<Skeleton> ExtractFromFile(const std::string& filepath);
    };

    struct PhysicsAssetBody {
        std::string BoneName;
        std::string ParentBoneName;
        std::string ShapeType = "Capsule"; // "Capsule", "Box", "Sphere"
        float Radius = 0.08f;
        float HalfHeight = 0.15f;
        glm::vec3 LocalOffset{ 0.0f };
        glm::vec3 HalfExtents{ 0.08f, 0.15f, 0.08f };
        float Mass = 5.0f;
        float Friction = 0.6f;
        float Restitution = 0.1f;
    };

    struct PhysicsAssetConstraint {
        std::string BoneName;
        std::string ParentBoneName;
        float SwingLimitDegrees = 35.0f;
        float TwistLimitDegrees = 20.0f;
        float Stiffness = 0.0f;
        float Damping = 0.5f;
    };

    struct ENGIVIX_API PhysicsAsset {
        std::string Name;
        std::string SkeletonPath;
        std::string SourceMeshPath;
        std::vector<PhysicsAssetBody> Bodies;
        std::vector<PhysicsAssetConstraint> Constraints;

        bool SaveToFile(const std::string& exphysassetPath) const;
        static bool LoadFromFile(const std::string& exphysassetPath, PhysicsAsset& outAsset);
        static PhysicsAsset GenerateFromFile(const std::string& meshPath, const Ref<Skeleton>& skeleton = nullptr);
    };

    struct AnimNotifyEvent {
        std::string Name;
        float TimeStamp = 0.0f; // in seconds
        std::string Payload = "";

        bool operator==(const AnimNotifyEvent& other) const {
            return Name == other.Name && std::abs(TimeStamp - other.TimeStamp) < 0.0001f && Payload == other.Payload;
        }
    };

    class ENGIVIX_API AnimationClip : public Asset {
    public:
        AnimationClip() = default;
        ~AnimationClip() override = default;

        std::string Name;
        std::string FilePath;
        float Duration = 0.0f;        // in ticks
        float TicksPerSecond = 25.0f; // default ticks per second
        std::unordered_map<std::string, BoneChannel> Channels;
        Ref<Skeleton> SkeletonRef;
        std::vector<AnimNotifyEvent> Notifies;

        float GetDurationInSeconds() const {
            return (TicksPerSecond > 0.0001f) ? (Duration / TicksPerSecond) : Duration;
        }

        void AddNotify(const AnimNotifyEvent& notify) { Notifies.push_back(notify); }
        void AddNotify(const std::string& name, float timeStamp, const std::string& payload = "") {
            Notifies.push_back({ name, timeStamp, payload });
        }
        bool RemoveNotify(size_t index) {
            if (index < Notifies.size()) {
                Notifies.erase(Notifies.begin() + index);
                return true;
            }
            return false;
        }
        void ClearNotifies() { Notifies.clear(); }

        bool SaveNotifiesToExanim(const std::string& exanimPath) const;
        bool LoadNotifiesFromExanim(const std::string& exanimPath);
        size_t CompressChannels(float posEps = 1e-4f, float rotEps = 1e-4f, float scaleEps = 1e-4f);
        bool SaveToExanim(const std::string& exanimPath, const std::string& sourceMeshPath = "", int animationIndex = 0, bool compressed = false) const;

        const BoneChannel* FindChannel(const std::string& boneName) const {
            auto it = Channels.find(boneName);
            return (it != Channels.end()) ? &it->second : nullptr;
        }

        static Ref<AnimationClip> LoadFromFile(const std::string& filepath, Ref<Skeleton> skeleton = nullptr);
        static std::vector<Ref<AnimationClip>> LoadAllFromFile(const std::string& filepath, Ref<Skeleton> skeleton = nullptr);
        static void ClearCache();
        static void InvalidateCache(const std::string& filepath);

        // Dual-format cooked binary serialization for DerivedDataCache (AI/Editor keeps JSON .exanim)
        bool SerializeCookedBinary(std::vector<uint8_t>& outBytes) const;
        bool DeserializeCookedBinary(const uint8_t* data, size_t size);
    };

    class ENGIVIX_API Animator : public RefCounted {
    public:
        Animator(Ref<Skeleton> skeleton = nullptr);
        ~Animator() override;

        void UpdateAnimation(float dt);
        void PlayAnimation(Ref<AnimationClip> anim, bool loop = true);
        void CrossFade(Ref<AnimationClip> targetAnim, float blendDuration = 0.25f, bool loop = true);

        // Runtime AnimNotify Event Dispatching
        using AnimNotifyCallbackFn = std::function<void(const AnimNotifyEvent&)>;
        void SetNotifyCallback(AnimNotifyCallbackFn callback) { m_NotifyCallback = std::move(callback); }
        const std::vector<AnimNotifyEvent>& GetTriggeredNotifiesThisFrame() const { return m_TriggeredNotifiesThisFrame; }
        void ClearTriggeredNotifies() { m_TriggeredNotifiesThisFrame.clear(); }
        bool ActiveClipHasNotifyPrefix(const std::string& prefix) const;

        // BlendSpace 1D Locomotion (e.g. blend between Walk and Run by factor 0.0 to 1.0)
        void SetBlendSpace(Ref<AnimationClip> animA, Ref<AnimationClip> animB, float factor);
        void SetBlendSpaceFactor(float factor);

        // BlendSpace 2D Locomotion (Directional Strafing & Speed)
        void SetBlendSpace2D(Ref<BlendSpace2D> blendSpace);
        void SetBlendSpace2DPosition(const glm::vec2& position);
        void SetBlendSpace2DPosition(float direction, float speed) {
            SetBlendSpace2DPosition(glm::vec2(direction, speed));
        }
        glm::vec2 GetBlendSpace2DPosition() const { return m_BlendSpace2DPosition; }
        Ref<BlendSpace2D> GetBlendSpace2D() const { return m_BlendSpace2D; }
        bool IsBlendSpace2DActive() const { return m_IsBlendSpace2DActive; }

        // Aim Offset (Additive pitch and yaw applied to upper body spine/head bones)
        void SetAimOffset(float pitchRadians, float yawRadians = 0.0f, const std::string& spineBone = "Spine");
        void SetAimPitch(float pitchDegrees);

        // Bone Sockets: Returns the current world/character-space matrix of a bone (e.g. "RightHand")
        bool GetSocketTransform(const std::string& socketBoneName, glm::mat4& outTransform) const;

        // Upper-Body Layered Blending (UE5 Layered Blend Per Bone)
        // Plays a clip exclusively on the maskRootBone and its descendants (e.g. Spine -> Arms/Head)
        // while locomotion continues uninterrupted on the lower body!
        void PlayUpperBodyLayer(Ref<AnimationClip> clip, float weight = 1.0f, bool loop = false, const std::string& maskRootBone = "Spine");
        void SetUpperBodyLayerWeight(float weight);
        void ClearUpperBodyLayer();
        bool IsUpperBodyLayerActive() const;

        // Root Motion Extraction & Consumption (UE5 / Unity Mecanim standard)
        // Extracts XZ translation delta from the Hips/Root bone each UpdateAnimation(dt) and
        // removes the XZ offset from the visual pose so gameplay physics drives real movement.
        void SetRootMotionEnabled(bool enabled);
        bool IsRootMotionEnabled() const;
        glm::vec3 ConsumeRootMotionDelta();
        glm::vec3 GetRootMotionDelta() const;

        // Physical Hit-Reaction (RAGE Euphoria / UE5 Physical Animation PD-Controller)
        void TriggerHitReaction(const glm::vec3& hitDirectionLocal, float impulseMagnitude, const std::string& boneName = "");
        bool IsHitReactionActive() const;
        glm::quat GetHitReactionBoneOffset() const;

        // Pose-Search Motion Matching (Frostbite FC26 / UE5 Pose Search)
        void SetMotionMatchingEnabled(bool enabled);
        bool IsMotionMatchingEnabled() const;
        void ClearMotionDatabase();
        void AddMotionPose(const std::string& clipPath, float timestamp, const glm::vec2& localVelocityXZ, const glm::vec2& localFacingXZ);
        bool UpdateMotionMatching(const glm::vec2& desiredVelocityXZ, const glm::vec2& desiredFacingXZ, float deltaTime, float blendDuration = 0.15f);

        // Inertialization Blending (UE5.3+ / Gears of War 5 standard):
        // Single-clip evaluation with C2-smooth quintic pose-offset decay. Handles rapid interrupts
        // (Attack -> Dodge -> Run) cleanly with ZERO 2x clip evaluation cost!
        void SetInertializationEnabled(bool enabled);
        bool IsInertializationEnabled() const;
        void RequestInertialization(Ref<AnimationClip> targetAnim, float blendDuration = 0.18f, bool loop = true);
        bool IsInertializing() const;
        float GetInertializationWeight() const;
        glm::mat4 GetSocketTransform(const std::string& socketBoneName) const {
            glm::mat4 out(1.0f);
            GetSocketTransform(socketBoneName, out);
            return out;
        }
        bool GetBoneTransform(const std::string& boneName, glm::mat4& outTransform) const {
            return GetSocketTransform(boneName, outTransform);
        }
        const std::unordered_map<std::string, glm::mat4>& GetBoneGlobalTransforms() const;

        // Inverse Kinematics & Procedural Bone Posing
        void ApplyBoneOffset(const std::string& boneName, const glm::vec3& offsetModelSpace, bool propagateToDescendants = true);
        void ApplyBoneRotation(const std::string& boneName, const glm::quat& rotDeltaModelSpace, bool propagateToDescendants = true);
        bool ApplyTwoBoneIK(
            const std::string& rootBoneName,
            const std::string& midBoneName,
            const std::string& endBoneName,
            const glm::vec3& targetPosModelSpace,
            const glm::vec3& poleTargetModelSpace,
            float weight = 1.0f
        );
        void RecalculateFinalMatrices();

        // Timeline scrubbing & playback controls
        void Play() { m_IsPlaying = true; }
        void Pause() { m_IsPlaying = false; }
        void SetCurrentTime(float time);
        void SetCurrentTimeInSeconds(float seconds);
        float GetCurrentTimeInSeconds() const;
        float GetDuration() const { return m_CurrentAnimation ? m_CurrentAnimation->Duration : 0.0f; }
        float GetDurationInSeconds() const { return m_CurrentAnimation ? m_CurrentAnimation->GetDurationInSeconds() : 0.0f; }

        // Debug visualization & bone hierarchy inspection
        std::vector<std::pair<glm::vec3, glm::vec3>> GetDebugBoneLines() const;
        void GetAllBoneNames(std::vector<std::string>& outNames) const;
        std::vector<std::string> GetAllBoneNames() const {
            std::vector<std::string> names;
            GetAllBoneNames(names);
            return names;
        }

        void SetSkeleton(Ref<Skeleton> skeleton);
        Ref<Skeleton> GetSkeleton() const { return m_Skeleton; }
        Ref<AnimationClip> GetCurrentAnimation() const { return m_CurrentAnimation; }
        Ref<AnimationClip> GetTargetAnimation() const { return m_TargetAnimation; }
        bool IsCrossFading() const { return m_IsCrossFading; }

        const std::vector<glm::mat4>& GetFinalBoneMatrices() const { return m_FinalBoneMatrices; }

        bool IsPlaying() const { return m_IsPlaying; }
        void SetPlaying(bool playing) { m_IsPlaying = playing; }
        bool IsLooping() const { return m_IsLooping; }
        void SetLooping(bool looping) { m_IsLooping = looping; }
        void SetLoop(bool loop) { m_IsLooping = loop; }
        bool GetLoop() const { return m_IsLooping; }
        float GetPlaybackSpeed() const { return m_PlaybackSpeed; }
        void SetPlaybackSpeed(float speed) { m_PlaybackSpeed = speed; }
        float GetCurrentTime() const { return m_CurrentTime; }

    private:
        struct FlatCache;

        void EnsureFlatHierarchy() const;
        void RebuildFlatHierarchy();
        void RefreshAimFlags();
        const BoneChannel* const* GetFlatClipChannels(const AnimationClip* clip, size_t cacheSlot);
        void SyncBoneGlobalTransformsMap() const;
        void CalculateBoneTransformFlat();
        void CalculateBlendedBoneTransformFlat(
            const AnimationClip* animA, float timeA,
            const AnimationClip* animB, float timeB,
            float blendWeight
        );
        void CalculateMultiBlendedBoneTransformFlat(
            const std::vector<const AnimationClip*>& clips,
            const std::vector<float>& times,
            const std::vector<float>& weights
        );
        void CalculateBoneTransform(const SkeletonNode& node, const glm::mat4& parentTransform);
        void CalculateBlendedBoneTransform(
            const SkeletonNode& node,
            const glm::mat4& parentTransform,
            const AnimationClip* animA, float timeA,
            const AnimationClip* animB, float timeB,
            float blendWeight
        );
        void CalculateMultiBlendedBoneTransform(
            const SkeletonNode& node,
            const glm::mat4& parentTransform,
            const std::vector<const AnimationClip*>& clips,
            const std::vector<float>& times,
            const std::vector<float>& weights
        );
        void CheckAndTriggerNotifies(const AnimationClip* clip, float prevSec, float currSec, bool wrappedAround);

        Ref<Skeleton> m_Skeleton;
        Ref<AnimationClip> m_CurrentAnimation;
        Ref<AnimationClip> m_TargetAnimation;

        float m_CurrentTime = 0.0f;
        float m_TargetTime = 0.0f;
        float m_CrossFadeTimer = 0.0f;
        float m_CrossFadeDuration = 0.0f;
        bool m_IsCrossFading = false;

        bool m_IsBlendSpaceActive = false;
        float m_BlendSpaceFactor = 0.0f;

        Ref<BlendSpace2D> m_BlendSpace2D;
        glm::vec2 m_BlendSpace2DPosition = glm::vec2(0.0f);
        bool m_IsBlendSpace2DActive = false;
        float m_BlendSpace2DNormalizedPhase = 0.0f;

        float m_AimPitch = 0.0f;
        float m_AimYaw = 0.0f;
        std::string m_AimSpineBone = "Spine";
        std::string m_AimHeadBone = "Head";

        bool m_IsPlaying = true;
        bool m_IsLooping = true;
        float m_PlaybackSpeed = 1.0f;

        std::vector<glm::mat4> m_FinalBoneMatrices;
        mutable std::unordered_map<std::string, glm::mat4> m_BoneGlobalTransforms;

        // PIMPL cache for flattened topological hierarchy & clip bindings (keeps DLL ABI stable)
        std::unique_ptr<FlatCache> m_FlatCache;

        AnimNotifyCallbackFn m_NotifyCallback;
        std::vector<AnimNotifyEvent> m_TriggeredNotifiesThisFrame;
        bool m_HasPrevSampled = false;
    };

} // namespace Engivix
