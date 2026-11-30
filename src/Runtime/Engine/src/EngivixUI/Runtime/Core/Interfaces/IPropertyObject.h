#pragma once
#include <string>
#include <functional>
#include <glm/glm.hpp>
#include <vector>
#include "EngivixUI/Runtime/Data/BindableProperty.h"

namespace Engivix::UI {

    class IPropertyVisitor {
    public:
        virtual ~IPropertyVisitor() = default;

        virtual void category(const std::string& name) = 0;
        
        // Basic Types (legacy - direct reference binding)
        virtual void text(const std::string& name, std::string& value) = 0;
        virtual void text(const std::string& name, std::function<std::string()> get, std::function<void(std::string)> set) = 0;
        
        virtual void vector3(const std::string& name, glm::vec3& value) = 0;
        virtual void vector3(const std::string& name, std::function<glm::vec3()> get, std::function<void(glm::vec3)> set) = 0;
        
        virtual void floating(const std::string& name, float& value) = 0;
        virtual void floating(const std::string& name, std::function<float()> get, std::function<void(float)> set) = 0;
        
        // ====================================================================
        // Reactive Property Binding (NEW - automatic UI sync)
        // ====================================================================
        
        // BindableProperty overloads - widgets auto-update when property changes
        virtual void property(const std::string& name, TBindableProperty<float>& prop) {
            // Default implementation: fall back to getter/setter
            floating(name, 
                [&prop]() { return prop.Get(); },
                [&prop](float v) { prop.Set(v); });
        }
        
        virtual void property(const std::string& name, TBindableProperty<std::string>& prop) {
            text(name,
                [&prop]() { return prop.Get(); },
                [&prop](const std::string& v) { prop.Set(v); });
        }
        
        virtual void property(const std::string& name, TBindableProperty<glm::vec3>& prop) {
            vector3(name,
                [&prop]() { return prop.Get(); },
                [&prop](const glm::vec3& v) { prop.Set(v); });
        }
        
        virtual void property(const std::string& name, TBindableProperty<glm::vec2>& prop) {
            // Default: treat as vec3 with z=0
            vector3(name,
                [&prop]() { return glm::vec3(prop.Get(), 0.0f); },
                [&prop](const glm::vec3& v) { prop.Set(glm::vec2(v.x, v.y)); });
        }
        
        virtual void property(const std::string& name, TBindableProperty<int>& prop) {
            floating(name,
                [&prop]() { return static_cast<float>(prop.Get()); },
                [&prop](float v) { prop.Set(static_cast<int>(v)); });
        }
        
        virtual void property(const std::string& name, TBindableProperty<bool>& prop) {
            // Default: show as checkbox (float 0/1 for now)
            floating(name,
                [&prop]() { return prop.Get() ? 1.0f : 0.0f; },
                [&prop](float v) { prop.Set(v > 0.5f); });
        }
    };

    class IPropertyObject {
    public:
        virtual ~IPropertyObject() = default;
        
        // The object describes itself to the visitor
        virtual void inspect(IPropertyVisitor& visitor) = 0;
    };

}
