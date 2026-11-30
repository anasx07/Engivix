#include "Engivix/Physics/PhysicsWorld2D.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include <box2d/box2d.h>

namespace Engivix {

    class Box2DContactListener : public b2ContactListener {
    public:
        Scene* m_Scene = nullptr;
        void BeginContact(b2Contact* contact) override {
            entt::entity a = (entt::entity)contact->GetFixtureA()->GetBody()->GetUserData().pointer;
            entt::entity b = (entt::entity)contact->GetFixtureB()->GetBody()->GetUserData().pointer;
            DispatchEvent(a, b, true); DispatchEvent(b, a, true);
        }
        void EndContact(b2Contact* contact) override {
            entt::entity a = (entt::entity)contact->GetFixtureA()->GetBody()->GetUserData().pointer;
            entt::entity b = (entt::entity)contact->GetFixtureB()->GetBody()->GetUserData().pointer;
            DispatchEvent(a, b, false); DispatchEvent(b, a, false);
        }
    private:
        void DispatchEvent(entt::entity entity, entt::entity other, bool begin) {
            if (!m_Scene || !m_Scene->GetRegistry().valid(entity) || !m_Scene->GetRegistry().valid(other)) return;
            if (m_Scene->GetRegistry().all_of<NativeScriptComponent>(entity)) {
                auto& nsc = m_Scene->GetRegistry().get<NativeScriptComponent>(entity);
                if (nsc.Instance) { if (begin) nsc.Instance->OnCollisionBegin({ other, m_Scene }); else nsc.Instance->OnCollisionEnd({ other, m_Scene }); }
            }
        }
    };

    PhysicsWorld2D::PhysicsWorld2D(Scene* scene) : m_Scene(scene) {}

    PhysicsWorld2D::~PhysicsWorld2D() {
        OnRuntimeStop();
    }

    void PhysicsWorld2D::OnRuntimeStart() {
        m_PhysicsWorld = new b2World({ 0.0f, -9.81f });
        auto* listener2d = new Box2DContactListener();
        listener2d->m_Scene = m_Scene;
        ((b2World*)m_PhysicsWorld)->SetContactListener(listener2d);
        m_ContactListener = listener2d;

        auto view2d = m_Scene->GetRegistry().view<Rigidbody2DComponent>();
        for (auto e : view2d) {
            Entity entity = { e, m_Scene };
            auto& transform = entity.GetComponent<TransformComponent>();
            auto& rb2d = entity.GetComponent<Rigidbody2DComponent>();
            b2BodyDef bodyDef;
            bodyDef.type = (b2BodyType)rb2d.Type;
            bodyDef.position.Set(transform.Translation.x, transform.Translation.y);
            bodyDef.angle = transform.Rotation.z;
            bodyDef.userData.pointer = (uintptr_t)e;
            b2Body* body = ((b2World*)m_PhysicsWorld)->CreateBody(&bodyDef);
            body->SetFixedRotation(rb2d.FixedRotation);
            rb2d.RuntimeBody = body;
            if (entity.HasComponent<BoxCollider2DComponent>()) {
                auto& bc2d = entity.GetComponent<BoxCollider2DComponent>();
                b2PolygonShape boxShape;
                boxShape.SetAsBox(bc2d.Size.x * transform.Scale.x * 0.5f, bc2d.Size.y * transform.Scale.y * 0.5f, b2Vec2(bc2d.Offset.x, bc2d.Offset.y), 0.0f);
                b2FixtureDef fixtureDef;
                fixtureDef.shape = &boxShape;
                fixtureDef.density = bc2d.Density;
                fixtureDef.friction = bc2d.Friction;
                fixtureDef.restitution = bc2d.Restitution;
                fixtureDef.restitutionThreshold = bc2d.RestitutionThreshold;
                bc2d.RuntimeFixture = body->CreateFixture(&fixtureDef);
            }
        }
    }

    void PhysicsWorld2D::OnRuntimeStop() {
        if (m_Scene) {
            auto view2d = m_Scene->GetRegistry().view<Rigidbody2DComponent>();
            for (auto e : view2d) {
                auto& rb2d = view2d.get<Rigidbody2DComponent>(e);
                rb2d.RuntimeBody = nullptr;
            }
            auto boxView = m_Scene->GetRegistry().view<BoxCollider2DComponent>();
            for (auto e : boxView) {
                auto& bc2d = boxView.get<BoxCollider2DComponent>(e);
                bc2d.RuntimeFixture = nullptr;
            }
        }
        if (m_PhysicsWorld) {
            delete (b2World*)m_PhysicsWorld;
            m_PhysicsWorld = nullptr;
        }
        if (m_ContactListener) {
            delete (Box2DContactListener*)m_ContactListener;
            m_ContactListener = nullptr;
        }
    }

    void PhysicsWorld2D::DestroyBody(uint32_t entityID) {
        if (!m_PhysicsWorld || !m_Scene) return;

        entt::entity e = (entt::entity)entityID;
        if (!m_Scene->GetRegistry().valid(e)) return;

        if (m_Scene->GetRegistry().all_of<Rigidbody2DComponent>(e)) {
            auto& rb2d = m_Scene->GetRegistry().get<Rigidbody2DComponent>(e);
            if (rb2d.RuntimeBody) {
                ((b2World*)m_PhysicsWorld)->DestroyBody((b2Body*)rb2d.RuntimeBody);
                rb2d.RuntimeBody = nullptr;
            }
        }

        if (m_Scene->GetRegistry().all_of<BoxCollider2DComponent>(e)) {
            auto& bc2d = m_Scene->GetRegistry().get<BoxCollider2DComponent>(e);
            bc2d.RuntimeFixture = nullptr;
        }
    }

    void PhysicsWorld2D::OnUpdateRuntime(float deltaTime) {
        if (!m_PhysicsWorld) return;
        ((b2World*)m_PhysicsWorld)->Step(deltaTime, 6, 2);
        bool anyDynamicMoved = false;
        auto view = m_Scene->GetRegistry().view<Rigidbody2DComponent>();
        for (auto e : view) {
            Entity entity = { e, m_Scene };
            auto& transform = entity.GetComponent<TransformComponent>();
            auto& rb2d = entity.GetComponent<Rigidbody2DComponent>();
            b2Body* body = (b2Body*)rb2d.RuntimeBody;
            if (!body) continue;
            const auto& position = body->GetPosition();
            transform.Translation.x = position.x;
            transform.Translation.y = position.y;
            transform.Rotation.z = body->GetAngle();
            anyDynamicMoved = true;
        }
        if (anyDynamicMoved) {
            m_Scene->MarkSceneTransformDirty();
        }
    }

    void PhysicsWorld2D::AddLinearImpulse(uint32_t entityID, const glm::vec3& impulse) {
        AddLinearImpulse2D(entityID, { impulse.x, impulse.y });
    }

    void PhysicsWorld2D::SetLinearVelocity(uint32_t entityID, const glm::vec3& velocity) {
        SetLinearVelocity2D(entityID, { velocity.x, velocity.y });
    }

    HitResult PhysicsWorld2D::Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance) {
        HitResult result;
        if (!m_PhysicsWorld) return result;

        if (direction.x == 0.0f && direction.y == 0.0f) {
            return result; // Prevent Box2D zero-length direction crashes!
        }

        auto* world = static_cast<b2World*>(m_PhysicsWorld);
        b2Vec2 start(origin.x, origin.y);
        b2Vec2 end(origin.x + direction.x * distance, origin.y + direction.y * distance);

        class RayCastCallback : public b2RayCastCallback {
        public:
            float ReportFixture(b2Fixture* fixture, const b2Vec2& point, const b2Vec2& normal, float fraction) override {
                if (fixture && fixture->GetBody()) {
                    HitEntityID = static_cast<uint32_t>(fixture->GetBody()->GetUserData().pointer);
                    HitPoint = { point.x, point.y, 0.0f };
                    HitNormal = { normal.x, normal.y, 0.0f };
                    HitFraction = fraction;
                    HitFound = true;
                }
                return fraction;
            }
            uint32_t HitEntityID = 0xffffffff;
            glm::vec3 HitPoint{0.0f};
            glm::vec3 HitNormal{0.0f};
            float HitFraction = 1.0f;
            bool HitFound = false;
        };

        RayCastCallback callback;
        world->RayCast(&callback, start, end);

        if (callback.HitFound) {
            result.Hit = true;
            result.EntityID = callback.HitEntityID;
            result.Position = callback.HitPoint;
            result.Normal = callback.HitNormal;
            result.Distance = callback.HitFraction * distance;
        }
        return result;
    }

    void PhysicsWorld2D::AddLinearImpulse2D(uint32_t entityID, const glm::vec2& impulse) {
        if (m_Scene->GetRegistry().all_of<Rigidbody2DComponent>((entt::entity)entityID)) {
            auto& rb2d = m_Scene->GetRegistry().get<Rigidbody2DComponent>((entt::entity)entityID);
            if (rb2d.RuntimeBody) {
                ((b2Body*)rb2d.RuntimeBody)->ApplyLinearImpulseToCenter({ impulse.x, impulse.y }, true);
            }
        }
    }

    void PhysicsWorld2D::SetLinearVelocity2D(uint32_t entityID, const glm::vec2& velocity) {
        if (m_Scene->GetRegistry().all_of<Rigidbody2DComponent>((entt::entity)entityID)) {
            auto& rb2d = m_Scene->GetRegistry().get<Rigidbody2DComponent>((entt::entity)entityID);
            if (rb2d.RuntimeBody) {
                ((b2Body*)rb2d.RuntimeBody)->SetLinearVelocity({ velocity.x, velocity.y });
            }
        }
    }

    void PhysicsWorld2D::Init() {
        PhysicsWorld::Register2D([](Scene* scene) -> std::unique_ptr<IPhysicsWorld> {
            return std::make_unique<PhysicsWorld2D>(scene);
        });
    }

    void PhysicsWorld2D::Shutdown() {}

    struct Physics2DRegistration {
        Physics2DRegistration() {
            PhysicsWorld2D::Init();
        }
    };
    static Physics2DRegistration s_2DRegistration;

}