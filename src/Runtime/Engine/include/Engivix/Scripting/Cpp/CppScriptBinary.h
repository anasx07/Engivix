#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/DynamicLibrary.h"
#include <string>

namespace Engivix {

	class ENGIVIX_API CppScriptBinary
	{
	public:
		explicit CppScriptBinary(std::string path);
		~CppScriptBinary() = default;

		CppScriptBinary(const CppScriptBinary&) = delete;
		CppScriptBinary& operator=(const CppScriptBinary&) = delete;
		CppScriptBinary(CppScriptBinary&& other) noexcept = default;
		CppScriptBinary& operator=(CppScriptBinary&& other) noexcept = default;

		bool Load();
		void Unload() { m_Library.Unload(); }
		bool IsLoaded() const { return m_Library.IsLoaded(); }
		bool NeedsReload() const { return m_Library.NeedsReload(); }
		const std::string& GetPath() const { return m_Library.GetPath(); }

		template<typename T>
		T* GetSymbol(const std::string& name) { return m_Library.GetSymbol<T>(name); }

	private:
		DynamicLibrary m_Library;
	};

}