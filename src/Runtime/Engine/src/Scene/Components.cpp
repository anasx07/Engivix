#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Animation/BlendSpace2D.h"
#include "Engivix/UI/IGUI.h"

namespace Engivix {

    MeshRendererComponent::MeshRendererComponent() = default;
    MeshRendererComponent::~MeshRendererComponent() = default;
    MeshRendererComponent::MeshRendererComponent(const MeshRendererComponent&) = default;
    MeshRendererComponent& MeshRendererComponent::operator=(const MeshRendererComponent&) = default;
    MeshRendererComponent::MeshRendererComponent(MeshRendererComponent&&) noexcept = default;
    MeshRendererComponent& MeshRendererComponent::operator=(MeshRendererComponent&&) noexcept = default;

    SkeletalMeshComponent::SkeletalMeshComponent() = default;
    SkeletalMeshComponent::~SkeletalMeshComponent() = default;
    SkeletalMeshComponent::SkeletalMeshComponent(const SkeletalMeshComponent&) = default;
    SkeletalMeshComponent& SkeletalMeshComponent::operator=(const SkeletalMeshComponent&) = default;
    SkeletalMeshComponent::SkeletalMeshComponent(SkeletalMeshComponent&&) noexcept = default;
    SkeletalMeshComponent& SkeletalMeshComponent::operator=(SkeletalMeshComponent&&) noexcept = default;

    AnimatorComponent::AnimatorComponent() {
        RuntimeAnimator = CreateRef<Animator>();
    }

    AnimatorComponent::~AnimatorComponent() = default;

    AnimatorComponent::AnimatorComponent(const AnimatorComponent& other)
        : RuntimeAnimator(other.RuntimeAnimator ? other.RuntimeAnimator : CreateRef<Animator>()),
          CurrentAnimationPath(other.CurrentAnimationPath),
          TargetAnimationPath(other.TargetAnimationPath),
          IsPlaying(other.IsPlaying),
          IsLooping(other.IsLooping),
          PlaybackSpeed(other.PlaybackSpeed),
          BlendWeight(other.BlendWeight),
          AimPitch(other.AimPitch),
          AimYaw(other.AimYaw),
          SocketBoneName(other.SocketBoneName),
          AnimGraphPath(other.AnimGraphPath),
          CurrentAnimState(other.CurrentAnimState),
          RuntimeBlendSpace2D(other.RuntimeBlendSpace2D),
          BlendSpace2DPath(other.BlendSpace2DPath),
          BlendSpaceDirection(other.BlendSpaceDirection),
          BlendSpaceSpeed(other.BlendSpaceSpeed),
          CachedSocketTransform(other.CachedSocketTransform),
          HasCachedSocketTransform(other.HasCachedSocketTransform)
    {}

    AnimatorComponent& AnimatorComponent::operator=(const AnimatorComponent& other) = default;
    AnimatorComponent::AnimatorComponent(AnimatorComponent&&) noexcept = default;
    AnimatorComponent& AnimatorComponent::operator=(AnimatorComponent&&) noexcept = default;

    bool AnimatorComponent::TryGetSocketTransform(const std::string& boneName, glm::mat4& outTransform) const {
        if (HasCachedSocketTransform && boneName == SocketBoneName) {
            outTransform = CachedSocketTransform;
            return true;
        }
        if (RuntimeAnimator) {
            return RuntimeAnimator->GetSocketTransform(boneName, outTransform);
        }
        return false;
    }

    void AnimatorComponent::Play(Ref<AnimationClip> clip, bool loop) {
        if (!RuntimeAnimator) RuntimeAnimator = CreateRef<Animator>();
        RuntimeAnimator->PlayAnimation(clip, loop);
        IsPlaying = true;
        IsLooping = loop;
        if (clip) CurrentAnimationPath = clip->FilePath;
    }

    void AnimatorComponent::Play(const std::string& animPath, Ref<Skeleton> skeleton, bool loop) {
        if (!RuntimeAnimator) RuntimeAnimator = CreateRef<Animator>(skeleton);
        else if (skeleton) RuntimeAnimator->SetSkeleton(skeleton);
        CurrentAnimationPath = animPath;
        IsPlaying = true;
        IsLooping = loop;
        if (skeleton) {
            auto clip = AnimationClip::LoadFromFile(animPath, skeleton);
            if (clip) RuntimeAnimator->PlayAnimation(clip, loop);
        }
    }

    void AnimatorComponent::PlayAnimation(Ref<AnimationClip> clip, bool loop) {
        Play(clip, loop);
    }

    void AnimatorComponent::PlayAnimation(const std::string& animPath, Ref<Skeleton> skeleton, bool loop) {
        Play(animPath, skeleton, loop);
    }

    void AnimatorComponent::CrossFade(Ref<AnimationClip> targetClip, float duration, bool loop) {
        if (!RuntimeAnimator) RuntimeAnimator = CreateRef<Animator>();
        RuntimeAnimator->CrossFade(targetClip, duration, loop);
        IsPlaying = true;
        IsLooping = loop;
        if (targetClip) TargetAnimationPath = targetClip->FilePath;
    }

    void AnimatorComponent::CrossFade(const std::string& targetAnimPath, Ref<Skeleton> skeleton, float duration, bool loop) {
        if (!RuntimeAnimator) RuntimeAnimator = CreateRef<Animator>(skeleton);
        else if (skeleton && !RuntimeAnimator->GetSkeleton()) RuntimeAnimator->SetSkeleton(skeleton);
        TargetAnimationPath = targetAnimPath;
        IsPlaying = true;
        IsLooping = loop;
        if (skeleton) {
            auto clip = AnimationClip::LoadFromFile(targetAnimPath, skeleton);
            if (clip) RuntimeAnimator->CrossFade(clip, duration, loop);
        }
    }

    void AnimatorComponent::SetBlendSpace(Ref<AnimationClip> clipA, Ref<AnimationClip> clipB, float factor) {
        if (!RuntimeAnimator) RuntimeAnimator = CreateRef<Animator>();
        RuntimeAnimator->SetBlendSpace(clipA, clipB, factor);
        BlendWeight = factor;
        IsPlaying = true;
        if (clipA) CurrentAnimationPath = clipA->FilePath;
        if (clipB) TargetAnimationPath = clipB->FilePath;
    }

    void AnimatorComponent::SetBlendWeight(float weight) {
        BlendWeight = weight;
        if (RuntimeAnimator) RuntimeAnimator->SetBlendSpaceFactor(weight);
    }

    void AnimatorComponent::SetBlendSpace2D(Ref<BlendSpace2D> bs) {
        RuntimeBlendSpace2D = bs;
        if (RuntimeAnimator) {
            RuntimeAnimator->SetBlendSpace2D(bs);
            RuntimeAnimator->SetBlendSpace2DPosition(glm::vec2(BlendSpaceDirection, BlendSpaceSpeed));
        }
        if (bs) BlendSpace2DPath = bs->FilePath;
    }

    void AnimatorComponent::SetBlendSpace2D(const std::string& bsPath, Ref<Skeleton> skeleton) {
        BlendSpace2DPath = bsPath;
        auto bs = BlendSpace2D::CreateFromFile(bsPath, skeleton);
        if (bs) SetBlendSpace2D(bs);
    }

    void AnimatorComponent::SetBlendSpace2DPosition(float direction, float speed) {
        BlendSpaceDirection = direction;
        BlendSpaceSpeed = speed;
        if (RuntimeAnimator) {
            RuntimeAnimator->SetBlendSpace2DPosition(glm::vec2(direction, speed));
        }
    }

    void AnimatorComponent::SetAimOffset(float pitchDegrees, float yawDegrees) {
        AimPitch = pitchDegrees;
        AimYaw = yawDegrees;
        if (RuntimeAnimator) {
            RuntimeAnimator->SetAimOffset(glm::radians(pitchDegrees), glm::radians(yawDegrees));
        }
    }

    bool AnimatorComponent::GetSocketTransform(const std::string& socketName, glm::mat4& outTransform) const {
        if (RuntimeAnimator) {
            return RuntimeAnimator->GetSocketTransform(socketName, outTransform);
        }
        return false;
    }

    glm::mat4 AnimatorComponent::GetSocketTransform(const std::string& socketName) const {
        glm::mat4 out(1.0f);
        GetSocketTransform(socketName, out);
        return out;
    }

    void AnimatorComponent::Play() {
        if (RuntimeAnimator) RuntimeAnimator->Play();
        IsPlaying = true;
    }

    void AnimatorComponent::Pause() {
        if (RuntimeAnimator) RuntimeAnimator->Pause();
        IsPlaying = false;
    }

    void AnimatorComponent::SetCurrentTime(float time) {
        if (RuntimeAnimator) {
            RuntimeAnimator->SetCurrentTime(time);
        }
    }

    float AnimatorComponent::GetCurrentTime() const {
        return RuntimeAnimator ? RuntimeAnimator->GetCurrentTime() : 0.0f;
    }

    float AnimatorComponent::GetDuration() const {
        return RuntimeAnimator ? RuntimeAnimator->GetDuration() : 0.0f;
    }

    void AnimatorComponent::SetLoop(bool loop) {
        IsLooping = loop;
        if (RuntimeAnimator) RuntimeAnimator->SetLoop(loop);
    }

    void AnimatorComponent::SetPlaybackSpeed(float speed) {
        PlaybackSpeed = speed;
        if (RuntimeAnimator) RuntimeAnimator->SetPlaybackSpeed(speed);
    }

    std::vector<std::pair<glm::vec3, glm::vec3>> AnimatorComponent::GetDebugBoneLines() const {
        if (RuntimeAnimator) {
            return RuntimeAnimator->GetDebugBoneLines();
        }
        return {};
    }

    void AnimatorComponent::GetAllBoneNames(std::vector<std::string>& outNames) const {
        if (RuntimeAnimator) {
            RuntimeAnimator->GetAllBoneNames(outNames);
        } else {
            outNames.clear();
        }
    }

    ReflectionProbeComponent::ReflectionProbeComponent() = default;
    ReflectionProbeComponent::~ReflectionProbeComponent() = default;
    ReflectionProbeComponent::ReflectionProbeComponent(const ReflectionProbeComponent&) = default;
    ReflectionProbeComponent& ReflectionProbeComponent::operator=(const ReflectionProbeComponent&) = default;
    ReflectionProbeComponent::ReflectionProbeComponent(ReflectionProbeComponent&&) noexcept = default;
    ReflectionProbeComponent& ReflectionProbeComponent::operator=(ReflectionProbeComponent&&) noexcept = default;

    UIComponent::UIComponent() = default;
    UIComponent::~UIComponent() = default;
    UIComponent::UIComponent(const UIComponent&) = default;
    UIComponent& UIComponent::operator=(const UIComponent&) = default;
    UIComponent::UIComponent(UIComponent&&) noexcept = default;
    UIComponent& UIComponent::operator=(UIComponent&&) noexcept = default;

    DecalComponent::DecalComponent() = default;
    DecalComponent::~DecalComponent() = default;
    DecalComponent::DecalComponent(const DecalComponent&) = default;
    DecalComponent& DecalComponent::operator=(const DecalComponent&) = default;
    DecalComponent::DecalComponent(DecalComponent&&) noexcept = default;
    DecalComponent& DecalComponent::operator=(DecalComponent&&) noexcept = default;

}
