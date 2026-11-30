#pragma once
#include "Engivix/Core.h"
#include "Engivix/Physics/IPhysicsWorld.h"
#include <memory>
#include <glm/glm.hpp>

namespace Engivix {
    class Scene;

    class ENG_PHYSICS2D_API PhysicsWorld2D : public IPhysicsWorld {
    public:
        static void Init();
        static void Shutdown();

        PhysicsWorld2D(Scene* scene);
        ~PhysicsWorld2D() override;

        PhysicsSpace GetSpace() const override { return PhysicsSpace::TwoDimensional; }

        void OnRuntimeStart() override;
        void OnRuntimeStop() override;
        void OnUpdateRuntime(float deltaTime) override;

        void AddLinearImpulse(uint32_t entityID, const glm::vec3& impulse) override;
        void SetLinearVelocity(uint32_t entityID, const glm::vec3& velocity) override;
        HitResult Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance) override;
        void DestroyBody(uint32_t entityID) override;

        void AddLinearImpulse2D(uint32_t entityID, const glm::vec2& impulse);
        void SetLinearVelocity2D(uint32_t entityID, const glm::vec2& velocity);

    private:
        Scene* m_Scene = nullptr;
        void* m_PhysicsWorld = nullptr;
        void* m_ContactListener = nullptr;
    };
}