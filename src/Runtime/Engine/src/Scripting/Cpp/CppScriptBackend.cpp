#include "Engivix/Scripting/Cpp/CppScriptBackend.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Core/Log.h"

namespace Engivix {

	CppScriptBackend::CppScriptBackend()
	{
	}

	bool CppScriptBackend::Supports(const std::string& scriptName)
	{
		if (scriptName.size() > 4 && scriptName.substr(scriptName.size() - 4) == ".lua")
			return false;

		if (scriptName.size() > 4 && scriptName.substr(scriptName.size() - 4) == ".dll")
			return true;

		auto scripts = ScriptEngine::GetAvailableScripts();
		for (const auto& name : scripts)
		{
			if (name == scriptName)
				return true;
		}
		return false;
	}

	ScriptableEntity* CppScriptBackend::CreateInstance(const std::string& scriptName)
	{
		auto* instance = ScriptEngine::CreateScript(scriptName);
		if (instance && m_OnScriptCreated)
			m_OnScriptCreated(scriptName);
		return instance;
	}

	std::vector<ReflectableVariable> CppScriptBackend::GetVariables(const std::string& scriptName)
	{
		return ScriptEngine::GetScriptVariables(scriptName);
	}

	bool CppScriptBackend::LoadBinary(const std::string& path)
	{
		for (auto& bin : m_Binaries)
		{
			if (bin && bin->GetPath() == path)
			{
				return ReloadBinary(*bin);
			}
		}

		auto binary = std::make_unique<CppScriptBinary>(path);
		if (!binary->IsLoaded())
		{
			if (!binary->Load())
			{
				ENG_CORE_ERROR("CppScriptBackend::LoadBinary: Failed to load binary from '{0}'", path);
				return false;
			}
		}

		using RegisterFunc = void(*)();
		if (void* symbol = binary->GetSymbol<void>("RegisterScripts"))
		{
			auto registerFunc = reinterpret_cast<RegisterFunc>(symbol);
			registerFunc();
		}

		ENG_CORE_INFO("CppScriptBackend::LoadBinary: Successfully loaded '{0}'", path);
		m_Binaries.push_back(std::move(binary));
		return true;
	}

	void CppScriptBackend::Reload()
	{
		for (auto& binary : m_Binaries)
		{
			if (binary)
				ReloadBinary(*binary);
		}
	}

	void CppScriptBackend::Update(float deltaTime)
	{
		(void)deltaTime;
		for (auto& binary : m_Binaries)
		{
			if (binary && binary->NeedsReload())
			{
				ENG_CORE_INFO("CppScriptBackend: Binary changed on disk, reloading: {0}", binary->GetPath());
				ReloadBinary(*binary);
			}
		}
	}

	bool CppScriptBackend::ReloadBinary(CppScriptBinary& binary)
	{
		binary.Unload();
		if (binary.Load())
		{
			using RegisterFunc = void(*)();
			if (void* symbol = binary.GetSymbol<void>("RegisterScripts"))
			{
				auto registerFunc = reinterpret_cast<RegisterFunc>(symbol);
				registerFunc();
			}
			ENG_CORE_INFO("CppScriptBackend: Successfully reloaded {0}", binary.GetPath());
			return true;
		}
		ENG_CORE_ERROR("CppScriptBackend: Failed to reload {0}", binary.GetPath());
		return false;
	}

}
