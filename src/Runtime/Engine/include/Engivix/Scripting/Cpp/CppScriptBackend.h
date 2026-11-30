#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scripting/Abstraction/IScriptBackend.h"
#include "Engivix/Scripting/Cpp/CppScriptBinary.h"
#include <string>
#include <vector>
#include <memory>

namespace Engivix {

	class ENGIVIX_API CppScriptBackend : public IScriptBackend
	{
	public:
		CppScriptBackend();

		CppScriptBackend(const CppScriptBackend&) = delete;
		CppScriptBackend& operator=(const CppScriptBackend&) = delete;

		const char* GetName() const override { return "CppScriptBackend"; }

		bool Supports(const std::string& scriptName) override;
		ScriptableEntity* CreateInstance(const std::string& scriptName) override;
		std::vector<ReflectableVariable> GetVariables(const std::string& scriptName) override;
		void Reload() override;
		void Update(float deltaTime) override;

		bool LoadBinary(const std::string& path);
		const std::vector<std::unique_ptr<CppScriptBinary>>& GetBinaries() const { return m_Binaries; }

	private:
		bool ReloadBinary(CppScriptBinary& binary);

		std::vector<std::unique_ptr<CppScriptBinary>> m_Binaries;
	};

}
