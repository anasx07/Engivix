#pragma once
#include "Engivix/Scene/Entity.h"
#include "Engivix/Input.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Scene/Components.h"
#include <string>
#include <vector>
#include <any>

// Forward declarations for physics
class b2Body;
namespace JPH { class PhysicsSystem; class BodyID; }

namespace Engivix {

    enum class ReflectableType {
        Float, Int, Bool, Vec2, Vec3, Vec4, String
    };

    struct Attribute {
        enum class AttrType {
            Range, Tooltip, Header
        };

        AttrType Type = AttrType::Tooltip;
        float Min = 0.0f;
        float Max = 0.0f;
        std::string Text;

        static Attribute Range(float min, float max) {
            Attribute attr;
            attr.Type = AttrType::Range;
            attr.Min = min;
            attr.Max = max;
            return attr;
        }

        static Attribute Tooltip(const std::string& tooltip) {
            Attribute attr;
            attr.Type = AttrType::Tooltip;
            attr.Text = tooltip;
            return attr;
        }

        static Attribute Header(const std::string& header) {
            Attribute attr;
            attr.Type = AttrType::Header;
            attr.Text = header;
            return attr;
        }
    };

    struct ReflectableVariable {
        std::string Name;
        ReflectableType Type = ReflectableType::Float;
        void* Data = nullptr;
        std::vector<Attribute> Attributes;

        ReflectableVariable(const std::string& name, ReflectableType type, void* data, const std::vector<Attribute>& attributes = {})
            : Name(name), Type(type), Data(data), Attributes(attributes) {}
    };

    struct ReflectedDelegate {
        std::string Name;
        std::string Signature;
        std::function<EventHandle(std::function<void()>)> ConnectStub;
    };

    struct ReflectedMethod {
        std::string Name;
        std::function<void()> Callback;
    };

    class ENGIVIX_API ScriptableEntity
    {
    public:
        virtual ~ScriptableEntity() {}

        // --- Collision Events ---
        virtual void OnCollisionBegin(Entity other) {}
        virtual void OnCollisionEnd(Entity other) {}
        virtual void OnTriggerEnter(Entity other) {}
        virtual void OnTriggerExit(Entity other) {}
        virtual void OnAnimNotify(const AnimNotifyEvent& notify) {}
        virtual void CallMethod(const std::string& methodName) {}

        // --- Component Access ---
        template<typename T>
        T& GetComponent() { return m_Entity.GetComponent<T>(); }

        template<typename T>
        const T& GetComponent() const { return m_Entity.GetComponent<T>(); }

        template<typename T>
        bool HasComponent() const { return m_Entity.HasComponent<T>(); }

        Entity GetEntity() const { return m_Entity; }
        Scene* GetScene() const { return m_Entity.GetScene(); }

        Entity GetParent() const { return m_Entity.GetParent(); }
        Entity GetChild(const std::string& name) const { return m_Entity.GetChild(name); }
        Entity GetNode(const std::string& path) const { return m_Entity.GetNode(path); }

        const std::vector<ReflectableVariable>& GetReflectedVariables() const { return m_ReflectedVariables; }
        const std::vector<ReflectedDelegate>& GetReflectedDelegates() const { return m_ReflectedDelegates; }
        const std::vector<ReflectedMethod>& GetReflectedMethods() const { return m_ReflectedMethods; }

        // --- Transform Shortcuts ---
        glm::vec3& GetTranslation() { return GetComponent<TransformComponent>().Translation; }
        void SetTranslation(const glm::vec3& translation) { GetComponent<TransformComponent>().Translation = translation; }
        
        glm::vec3& GetRotation() { return GetComponent<TransformComponent>().Rotation; }
        void SetRotation(const glm::vec3& rotation) { GetComponent<TransformComponent>().Rotation = rotation; }
        
        glm::vec3& GetScale() { return GetComponent<TransformComponent>().Scale; }
        void SetScale(const glm::vec3& scale) { GetComponent<TransformComponent>().Scale = scale; }

        // --- Lifecycle ---
        void Destroy() {
            if (Scene* scene = m_Entity.GetScene(); scene && m_Entity.IsValid()) {
                scene->DestroyEntity(m_Entity);
            }
        }
        
        bool IsEnabled() const { return m_Enabled; }
        void SetEnabled(bool enabled) {
            if (m_Enabled != enabled) {
                m_Enabled = enabled;
                if (m_Enabled) {
                    OnEnable();
                } else {
                    OnDisable();
                }
            }
        }

        bool IsTickWhenPaused() const { return m_TickWhenPaused; }
        void SetTickWhenPaused(bool tickWhenPaused) {
            m_TickWhenPaused = tickWhenPaused;
            if (m_Entity && m_Entity.HasComponent<NativeScriptComponent>()) {
                m_Entity.GetComponent<NativeScriptComponent>().TickWhenPaused = tickWhenPaused;
            }
        }

        TimerHandle SetTimer(float rate, std::function<void()> callback, bool loop = false);
        void ClearTimer(TimerHandle handle);

        Entity FindEntityByTag(const std::string& tag)
        {
            return m_Entity.GetScene()->FindEntityByTag(tag);
        }

        std::vector<Entity> FindEntitiesByTag(const std::string& tag)
        {
            return m_Entity.GetScene()->FindEntitiesByTag(tag);
        }

        // --- Input ---
        bool IsKeyPressed(KeyCode key) { return Input::IsKeyPressed(key); }
        bool IsKeyJustPressed(KeyCode key) { return Input::IsKeyJustPressed(key); }
        bool IsMouseButtonPressed(KeyCode button) { return Input::IsMouseButtonPressed(button); }
        glm::vec2 GetMousePosition() { return Input::GetMousePosition(); }

        // --- Logging ---
        template<typename... Args>
        void LogInfo(fmt::format_string<Args...> format, Args&&... args) { ENG_INFO(format, std::forward<Args>(args)...); }
        
        template<typename... Args>
        void LogWarn(fmt::format_string<Args...> format, Args&&... args) { ENG_WARN(format, std::forward<Args>(args)...); }
        
        template<typename... Args>
        void LogError(fmt::format_string<Args...> format, Args&&... args) { ENG_ERROR(format, std::forward<Args>(args)...); }

        // --- Physics Helpers ---
        void AddLinearImpulse2D(const glm::vec2& impulse);
        void SetLinearVelocity2D(const glm::vec2& velocity);
        
        void AddLinearImpulse3D(const glm::vec3& impulse);
        void SetLinearVelocity3D(const glm::vec3& velocity);

    protected:
        virtual void OnCreate() {}
        virtual void OnUpdate(float deltaTime) {}
        virtual void OnDestroy() {}
        virtual void OnEnable() {}
        virtual void OnDisable() {}
        virtual void OnFixedUpdate(float fixedDeltaTime) {}

        // --- Reflection ---
        void ReflectFloat(const std::string& name, float* var, const std::vector<Attribute>& attributes = {}) { m_ReflectedVariables.emplace_back(name, ReflectableType::Float, var, attributes); }
        void ReflectInt(const std::string& name, int* var, const std::vector<Attribute>& attributes = {}) { m_ReflectedVariables.emplace_back(name, ReflectableType::Int, var, attributes); }
        void ReflectBool(const std::string& name, bool* var, const std::vector<Attribute>& attributes = {}) { m_ReflectedVariables.emplace_back(name, ReflectableType::Bool, var, attributes); }
        void ReflectVec3(const std::string& name, glm::vec3* var, const std::vector<Attribute>& attributes = {}) { m_ReflectedVariables.emplace_back(name, ReflectableType::Vec3, var, attributes); }
        void ReflectColor(const std::string& name, glm::vec4* var, const std::vector<Attribute>& attributes = {}) { m_ReflectedVariables.emplace_back(name, ReflectableType::Vec4, var, attributes); }
        void ReflectString(const std::string& name, std::string* var, const std::vector<Attribute>& attributes = {}) { m_ReflectedVariables.emplace_back(name, ReflectableType::String, var, attributes); }

        template<typename... Args>
        void ReflectSignal(const std::string& name, MulticastDelegate<Args...>& delegate) {
            ReflectedDelegate rd;
            rd.Name = name;
            rd.Signature = "void(...)";
            rd.ConnectStub = [&delegate](std::function<void()> callback) {
                return delegate.Add([callback = std::move(callback)](Args...) {
                    if (callback) callback();
                });
            };
            m_ReflectedDelegates.push_back(std::move(rd));
        }

        void ReflectSlot(const std::string& name, std::function<void()> callback) {
            m_ReflectedMethods.push_back({ name, std::move(callback) });
        }

    private:
        Entity m_Entity;
        std::vector<ReflectableVariable> m_ReflectedVariables;
        std::vector<ReflectedDelegate> m_ReflectedDelegates;
        std::vector<ReflectedMethod> m_ReflectedMethods;
        bool m_Enabled = true;
        bool m_TickWhenPaused = false;
        friend class Scene;
        friend class PhysicsWorld;
        friend class LuaScript;
    };
}