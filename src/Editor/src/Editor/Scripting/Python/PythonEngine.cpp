#include "Editor/Scripting/Python/PythonEngine.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef ENG_ENABLE_PYTHON
#include <pybind11/embed.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

namespace py = pybind11;

namespace Engivix {

    bool PythonEngine::s_Initialized = false;
    PythonEngine::OutputCallback PythonEngine::s_OutputCallback = nullptr;
    PythonEngine::DownloadProgress PythonEngine::s_DownloadProgress{};
    PythonEngine::DownloadProgressCallback PythonEngine::s_DownloadProgressCallback = nullptr;
    static std::mutex s_DownloadProgressMutex;

    class PythonStreamRedirector {
    public:
        PythonStreamRedirector(bool isError = false) : m_IsError(isError) {}

        void write(const std::string& text) {
            if (text.empty() || text == "\n") return;
            if (PythonEngine::GetOutputCallback()) {
                PythonEngine::GetOutputCallback()(text, m_IsError);
            } else {
                if (m_IsError) {
                    ENG_ERROR("[Python] {}", text);
                } else {
                    ENG_INFO("[Python] {}", text);
                }
            }
        }

        void flush() {}

    private:
        bool m_IsError = false;
    };

    void PythonEngine::SetOutputCallback(OutputCallback callback) {
        s_OutputCallback = callback;
    }

    bool PythonEngine::IsInitialized() {
        return s_Initialized;
    }

    void PythonEngine::Init() {
        if (s_Initialized) return;

        try {
            // Find ThirdParty/Python3 home directory
            std::filesystem::path pythonHome;
            std::filesystem::path current = std::filesystem::current_path();

            for (int i = 0; i < 5; ++i) {
                if (std::filesystem::exists(current / "ThirdParty" / "Python3" / "include")) {
                    pythonHome = current / "ThirdParty" / "Python3";
                    break;
                }
                if (!current.has_parent_path() || current == current.parent_path()) break;
                current = current.parent_path();
            }

            if (!pythonHome.empty()) {
                std::wstring wHome = std::filesystem::absolute(pythonHome).lexically_normal().wstring();
                Py_SetPythonHome(wHome.c_str());
            }

            py::initialize_interpreter();

            // Set up sys.path and stdout/stderr redirection
            py::module_ sys = py::module_::import("sys");

            if (!pythonHome.empty()) {
                auto pathList = sys.attr("path");
                std::string libDir = (std::filesystem::absolute(pythonHome) / "Lib").lexically_normal().string();
                std::string dllsDir = (std::filesystem::absolute(pythonHome) / "DLLs").lexically_normal().string();
                pathList.attr("append")(libDir);
                pathList.attr("append")(dllsDir);
            }

            // Add EngineContent/Scripts and EngineContent/Scripts/Kimodo to sys.path
            {
                auto pathList = sys.attr("path");
                std::string scriptsDir = VFS::Resolve("EngineContent/Scripts");
                if (scriptsDir.empty()) {
                    scriptsDir = (std::filesystem::current_path() / "EngineContent" / "Scripts").lexically_normal().string();
                }
                if (std::filesystem::exists(scriptsDir)) {
                    pathList.attr("append")(scriptsDir);
                    std::string kimodoScripts = (std::filesystem::path(scriptsDir) / "Kimodo").lexically_normal().string();
                    if (std::filesystem::exists(kimodoScripts)) {
                        pathList.attr("append")(kimodoScripts);
                    }
                }
            }

            // Redirect stdout and stderr to Engivix logs & console
            py::module_ internalModule = py::module_::create_extension_module("_engivix_redirect", "", new PyModuleDef());
            py::class_<PythonStreamRedirector>(internalModule, "StreamRedirector")
                .def(py::init<bool>(), py::arg("isError") = false)
                .def("write", &PythonStreamRedirector::write)
                .def("flush", &PythonStreamRedirector::flush);

            py::object stdoutObj = py::cast(PythonStreamRedirector(false));
            py::object stderrObj = py::cast(PythonStreamRedirector(true));
            sys.attr("stdout") = stdoutObj;
            sys.attr("stderr") = stderrObj;

            s_Initialized = true;
            ENG_CORE_INFO("PythonEngine: Embedded CPython 3.12 runtime initialized successfully.");
        }
        catch (const std::exception& e) {
            ENG_CORE_ERROR("PythonEngine: Failed to initialize Python runtime: {}", e.what());
        }
    }

    void PythonEngine::Shutdown() {
        if (!s_Initialized) return;

        try {
            py::finalize_interpreter();
            s_Initialized = false;
            ENG_CORE_INFO("PythonEngine: Embedded Python runtime shut down.");
        }
        catch (const std::exception& e) {
            ENG_CORE_ERROR("PythonEngine: Error during Python shutdown: {}", e.what());
        }
    }

    bool PythonEngine::ExecuteString(const std::string& code, std::string* outResult) {
        if (!s_Initialized) {
            ENG_CORE_ERROR("PythonEngine: Cannot execute code, runtime is not initialized!");
            return false;
        }

        try {
            py::gil_scoped_acquire gil;
            py::object scope = py::module_::import("__main__").attr("__dict__");
            
            // Try evaluating as expression first to capture result value if requested
            if (outResult) {
                try {
                    py::object evalResult = py::eval(code, scope);
                    if (!evalResult.is_none()) {
                        *outResult = py::str(evalResult).cast<std::string>();
                        return true;
                    }
                }
                catch (...) {
                    // Fall back to statement execution
                }
            }

            py::exec(code, scope);
            return true;
        }
        catch (py::error_already_set& e) {
            std::string errMsg = e.what();
            if (s_OutputCallback) {
                s_OutputCallback(errMsg, true);
            } else {
                ENG_CORE_ERROR("[Python Error] {}", errMsg);
            }
            return false;
        }
        catch (const std::exception& e) {
            std::string errMsg = e.what();
            if (s_OutputCallback) {
                s_OutputCallback(errMsg, true);
            } else {
                ENG_CORE_ERROR("[Python Error] {}", errMsg);
            }
            return false;
        }
    }

    bool PythonEngine::ExecuteFile(const std::string& filepath) {
        if (!s_Initialized) {
            ENG_CORE_ERROR("PythonEngine: Cannot execute file, runtime is not initialized!");
            return false;
        }

        std::string resolved = VFS::Resolve(filepath);
        if (resolved.empty()) {
            resolved = filepath;
        }

        std::ifstream file(resolved);
        if (!file.is_open()) {
            ENG_CORE_ERROR("PythonEngine: Failed to open script file: {}", filepath);
            return false;
        }

        std::stringstream buffer;
        buffer << file.rdbuf();
        return ExecuteString(buffer.str());
    }

    void PythonEngine::SetDownloadProgressCallback(DownloadProgressCallback callback) {
        std::lock_guard<std::mutex> lock(s_DownloadProgressMutex);
        s_DownloadProgressCallback = std::move(callback);
    }

    void PythonEngine::ReportDownloadProgress(float pct, uint64_t downloadedBytes, uint64_t totalBytes) {
        DownloadProgressCallback cb = nullptr;
        {
            std::lock_guard<std::mutex> lock(s_DownloadProgressMutex);
            s_DownloadProgress.Pct = pct;
            s_DownloadProgress.DownloadedBytes = downloadedBytes;
            s_DownloadProgress.TotalBytes = totalBytes;
            s_DownloadProgress.IsDownloading = (pct < 100.0f && (downloadedBytes < totalBytes || totalBytes == 0));
            cb = s_DownloadProgressCallback;
        }
        if (cb) {
            cb(pct, downloadedBytes, totalBytes);
        }
    }

    PythonEngine::DownloadProgress PythonEngine::GetDownloadProgress() {
        std::lock_guard<std::mutex> lock(s_DownloadProgressMutex);
        return s_DownloadProgress;
    }

}
#else
namespace Engivix {
    bool PythonEngine::s_Initialized = false;
    PythonEngine::OutputCallback PythonEngine::s_OutputCallback = nullptr;
    PythonEngine::DownloadProgress PythonEngine::s_DownloadProgress{};
    PythonEngine::DownloadProgressCallback PythonEngine::s_DownloadProgressCallback = nullptr;
    void PythonEngine::Init() {}
    void PythonEngine::Shutdown() {}
    bool PythonEngine::IsInitialized() { return false; }
    bool PythonEngine::ExecuteString(const std::string&, std::string*) { return false; }
    bool PythonEngine::ExecuteFile(const std::string&) { return false; }
    void PythonEngine::SetOutputCallback(OutputCallback) {}
    void PythonEngine::SetDownloadProgressCallback(DownloadProgressCallback) {}
    void PythonEngine::ReportDownloadProgress(float, uint64_t, uint64_t) {}
    PythonEngine::DownloadProgress PythonEngine::GetDownloadProgress() { return {}; }
}
#endif
