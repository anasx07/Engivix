#pragma once

#include "Engivix/Core.h"
#include <string>
#include <functional>
#include <vector>

namespace Engivix {

    class ENG_EDITOR_CORE_API PythonEngine {
    public:
        static void Init();
        static void Shutdown();
        static bool IsInitialized();

        // Execute raw python code string (e.g. from editor console)
        static bool ExecuteString(const std::string& code, std::string* outResult = nullptr);

        // Execute a python script file (.py)
        static bool ExecuteFile(const std::string& filepath);

        // Output callback for capturing stdout/stderr into editor console
        using OutputCallback = std::function<void(const std::string& text, bool isError)>;
        static void SetOutputCallback(OutputCallback callback);
        static const OutputCallback& GetOutputCallback() { return s_OutputCallback; }

        // Kimodo model download progress tracking
        struct DownloadProgress {
            float Pct = 0.0f;
            uint64_t DownloadedBytes = 0;
            uint64_t TotalBytes = 0;
            bool IsDownloading = false;
        };
        using DownloadProgressCallback = std::function<void(float pct, uint64_t downloadedBytes, uint64_t totalBytes)>;
        static void SetDownloadProgressCallback(DownloadProgressCallback callback);
        static void ReportDownloadProgress(float pct, uint64_t downloadedBytes, uint64_t totalBytes);
        static DownloadProgress GetDownloadProgress();

    private:
        static bool s_Initialized;
        static OutputCallback s_OutputCallback;
        static DownloadProgress s_DownloadProgress;
        static DownloadProgressCallback s_DownloadProgressCallback;
    };

}
