#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Reflect/ClassDB.h"
#include <string>
#include <vector>
#include <functional>

namespace Engivix {

	class ENGIVIX_API IScriptBackend
	{
	public:
		using ScriptCreatedCallback = std::function<void(const std::string&)>;
		using ScriptDestroyedCallback = std::function<void(const std::string&)>;

		virtual ~IScriptBackend() = default;

		virtual const char* GetName() const = 0;

		virtual bool Supports(const std::string& scriptName) = 0;

		virtual ScriptableEntity* CreateInstance(const std::string& scriptName) = 0;

		virtual std::vector<ReflectableVariable> GetVariables(const std::string& scriptName) = 0;

		virtual Variant GetProperty(const std::string& scriptName, ScriptableEntity* instance, const std::string& propertyName) {
			if (!instance) return Variant();
			return ClassDB::GetProperty(scriptName, propertyName, instance);
		}

		virtual bool SetProperty(const std::string& scriptName, ScriptableEntity* instance, const std::string& propertyName, const Variant& value) {
			if (!instance) return false;
			return ClassDB::SetProperty(scriptName, propertyName, instance, value);
		}

		virtual Variant InvokeMethod(const std::string& scriptName, ScriptableEntity* instance, const std::string& methodName, const std::vector<Variant>& args = {}) {
			if (!instance) return Variant();
			return ClassDB::Invoke(scriptName, methodName, instance, args);
		}

		virtual void Reload() {}

		virtual void Update(float /*deltaTime*/) {}

		void SetOnScriptCreated(ScriptCreatedCallback callback) { m_OnScriptCreated = std::move(callback); }
		void SetOnScriptDestroyed(ScriptDestroyedCallback callback) { m_OnScriptDestroyed = std::move(callback); }

	protected:
		ScriptCreatedCallback m_OnScriptCreated;
		ScriptDestroyedCallback m_OnScriptDestroyed;
	};

}
