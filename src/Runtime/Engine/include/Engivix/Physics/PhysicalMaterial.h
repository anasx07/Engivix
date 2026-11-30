#pragma once

#include "Engivix/Core.h"
#include <string>
#include <unordered_map>
#include <cstdint>
#include <memory>
#include <glm/glm.hpp>

namespace Engivix {

    class Scene;
    class Entity;

    enum class EPhysicalSurface : uint8_t {
        Default = 0,
        Wood    = 1,
        Stone   = 2,
        Metal   = 3,
        Dirt    = 4,
        Flesh   = 5,
        Glass   = 6,
        Water   = 7,
        Count   = 8
    };

    ENGIVIX_API std::string PhysicalSurfaceToString(EPhysicalSurface surface);
    ENGIVIX_API EPhysicalSurface StringToPhysicalSurface(const std::string& str);

    struct ENGIVIX_API PhysicalImpactCue {
        std::string SoundPath = "EngineContent/Sounds/Impact_Wood.wav";
        float BaseVolume = 1.0f;
        float BasePitch = 1.0f;
        float PitchVariation = 0.05f;
    };

    struct ENGIVIX_API FootstepAudioCue {
        std::string SoundPath = "EngineContent/Sounds/Footstep.wav";
        float BaseVolume = 0.6f;
        float BasePitch = 1.0f;
        float PitchVariation = 0.08f;
    };

    struct ENGIVIX_API PhysicalImpactResult {
        std::string SoundPath;
        float Volume = 1.0f;
        float Pitch = 1.0f;
        bool ShouldPlay = false;
    };

    class ENGIVIX_API PhysicalImpactMatrix {
    public:
        static PhysicalImpactMatrix& Get();

        PhysicalImpactMatrix();
        ~PhysicalImpactMatrix() = default;

        void ResetDefaults();

        // Register or customize sound cue for pair (a, b) - commutative: (a, b) == (b, a)
        void SetImpactCue(EPhysicalSurface a, EPhysicalSurface b, const PhysicalImpactCue& cue);
        PhysicalImpactCue GetImpactCue(EPhysicalSurface a, EPhysicalSurface b) const;

        // Evaluate impact with velocity-based volume and pitch scaling
        PhysicalImpactResult EvaluateImpact(
            EPhysicalSurface a,
            EPhysicalSurface b,
            float relativeVelocity,
            float minVelocity = 0.5f,
            float maxVelocity = 15.0f,
            float volumeScale = 1.0f
        ) const;

        // Footstep audio cues per surface
        void SetFootstepCue(EPhysicalSurface surface, const FootstepAudioCue& cue);
        FootstepAudioCue GetFootstepCue(EPhysicalSurface surface) const;

        // Evaluate footstep on surface with random pitch variation and sprint volume scaling
        PhysicalImpactResult EvaluateFootstep(
            EPhysicalSurface surface,
            bool isSprinting = false,
            float volumeScale = 1.0f
        ) const;

        // Evaluate landing impact on surface based on downward vertical speed
        PhysicalImpactResult EvaluateLanding(
            EPhysicalSurface surface,
            float impactSpeed = 5.0f,
            float volumeScale = 1.0f
        ) const;

        // Commutative key generation: min(a, b) << 8 | max(a, b)
        static uint16_t MakePairKey(EPhysicalSurface a, EPhysicalSurface b);

        // Ensures default audio sound effects exist on disk (generates procedural WAVs if missing)
        static void EnsureDefaultAudioFilesExist(const std::string& baseDir = "EngineContent/Sounds");

        // Serialization
        bool SaveToFile(const std::string& filePath) const;
        bool LoadFromFile(const std::string& filePath);

        const std::unordered_map<uint16_t, PhysicalImpactCue>& GetMappings() const { return m_Matrix; }
        const std::unordered_map<uint8_t, FootstepAudioCue>& GetFootstepMappings() const { return m_FootstepMatrix; }

    private:
        std::unordered_map<uint16_t, PhysicalImpactCue> m_Matrix;
        PhysicalImpactCue m_DefaultCue;

        std::unordered_map<uint8_t, FootstepAudioCue> m_FootstepMatrix;
        FootstepAudioCue m_DefaultFootstepCue;
    };

    // Detects physical surface at given world position (e.g. beneath character feet)
    ENGIVIX_API EPhysicalSurface DetectSurfaceAtPosition(
        Scene* scene,
        const glm::vec3& worldPos,
        float rayDistance = 1.0f,
        uint32_t ignoreEntityID = 0xFFFFFFFF,
        Entity* outGroundEntity = nullptr
    );

} // namespace Engivix
