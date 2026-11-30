#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Scripting/Abstraction/IScriptBackend.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Scene/Scene.h"
#include <string>
#include <vector>
#include <unordered_set>
#include <algorithm>
#include <filesystem>

namespace Engivix {

	ENGIVIX_API void CloseGlobalLuaState();

	class ENGIVIX_API LuaScriptBackend : public IScriptBackend
	{
	public:
		LuaScriptBackend() = default;
		~LuaScriptBackend() override {
			CloseGlobalLuaState();
		}

		const char* GetName() const override { return "LuaScriptBackend"; }

		bool Supports(const std::string& scriptName) override {
			if (scriptName.size() > 4) {
				auto ext = scriptName.substr(scriptName.size() - 4);
				return ext == ".lua";
			}
			return false;
		}

		ScriptableEntity* CreateInstance(const std::string& scriptName) override {
			auto* instance = new LuaScript(scriptName);
			m_ActiveScripts.insert(scriptName);
			if (m_OnScriptCreated) m_OnScriptCreated(scriptName);
			return instance;
		}

		std::vector<ReflectableVariable> GetVariables(const std::string& scriptName) override {
			(void)scriptName;
			return {};
		}

		void Reload() override {
			for (const auto& path : m_ActiveScripts) {
				if (std::filesystem::exists(path)) {
					ENG_CORE_INFO("LuaScriptBackend: hot-reload available for {0}", path);
				}
			}
		}

		void OnScriptModified(const std::string& path) {
			std::string normalizedPath = path;
			std::replace(normalizedPath.begin(), normalizedPath.end(), '\\', '/');

			// Retrieve the active scene and dynamically query active script instances
			auto scene = Service<SceneManager>::Get().GetActiveScene();
			if (scene) {
				auto view = scene->GetRegistry().view<NativeScriptComponent>();
				view.each([&](auto entity, auto& nsc) {
					if (nsc.Instance) {
						auto* luaScript = dynamic_cast<LuaScript*>(nsc.Instance);
						if (luaScript) {
							std::string instPath = luaScript->GetFilePath();
							std::replace(instPath.begin(), instPath.end(), '\\', '/');
							if (instPath == normalizedPath) {
								luaScript->TriggerReload();
							}
						}
					}
				});
			}
		}

	private:
		std::unordered_set<std::string> m_ActiveScripts;
	};

}
