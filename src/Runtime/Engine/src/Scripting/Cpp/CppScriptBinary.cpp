#include "Engivix/Scripting/Cpp/CppScriptBinary.h"
#include "Engivix/Core/Log.h"

namespace Engivix {

	CppScriptBinary::CppScriptBinary(std::string path)
	{
		if (!m_Library.Load(path)) {
			m_Library.Unload();
		}
	}

	bool CppScriptBinary::Load()
	{
		if (m_Library.IsLoaded()) return true;
		if (m_Library.GetPath().empty()) return false;

		if (m_Library.Load(m_Library.GetPath())) {
			ENG_CORE_INFO("CppScriptBinary: loaded {0}", m_Library.GetPath());
			return true;
		}
		ENG_CORE_ERROR("CppScriptBinary: failed to load {0}", m_Library.GetPath());
		return false;
	}

}