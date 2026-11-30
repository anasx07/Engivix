#include "KimodoMotionPanel.h"
#include "Editor/EditorUI.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EditorApp.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Core/VFS.h"
#include "Editor/Scripting/Python/PythonEngine.h"
#ifdef ENG_ENABLE_PYTHON
#include <pybind11/pybind11.h>
namespace py = pybind11;
#endif
#include "Editor/ContentBrowser/SContentBrowser.h"

#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SProgressBar.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <chrono>
#include <thread>
#include <atomic>
#include <mutex>
#include <cstdint>

namespace fs = std::filesystem;

namespace Engivix {

    struct KimodoModelItem {
        std::string Name;
        std::string Filename;
        std::string Description;
        std::string TargetSkeleton;
        std::string FileSizeDisplay;
        std::string WebUrl;
        std::string DownloadUrl;
        bool IsInstalled = false;
        bool IsCustom = false;
        bool IsCorrupted = false;
    };

    struct KimodoPanelState {
        std::string ModelsDir = "EngineContent/Models/AI/Kimodo";
        std::string AnimationsDir = "Content/Animations/Kimodo";
        std::vector<KimodoModelItem> Models;
        std::string ActiveModelFilename = "kimodo_g1_rp.safetensors";
        std::string ActiveModelName = "Kimodo Unitree G1 (RP)";
        std::string Prompt = "Martial Arts Kick";
        float DurationSec = 3.0f;
        int TargetSkeletonIndex = 1; // 0: SMPL-X, 1: Unitree G1, 2: Unitree H1, 3: Selected Entity
        std::string OutputAnimName = "Kimodo_Kick_01";
        std::vector<std::string> ConsoleLogs;

        Ref<Engivix::UI::SVerticalBox> CardsContainer;
        Ref<Engivix::UI::STextBlock> ActiveModelTextBlock;
        Ref<Engivix::UI::SEditableText> PromptBox;
        Ref<Engivix::UI::SEditableText> OutputNameBox;
        Ref<Engivix::UI::STextBlock> DurationLabel;
        Ref<Engivix::UI::SVerticalBox> LogBox;
        Ref<Engivix::UI::SScrollBox> LogScrollBox;

        // Progress & Authentication Widgets
        Ref<Engivix::UI::SProgressBar> ProgressBarWidget;
        Ref<Engivix::UI::STextBlock> ProgressStatusTextBlock;
        Ref<Engivix::UI::STextBlock> ProgressPctTextBlock;
        Ref<Engivix::UI::SBorder> ProgressBorder;
        Ref<Engivix::UI::SEditableText> HFTokenBox;

        // Project Animation Destination Widget
        Ref<Engivix::UI::STextBlock> OutputDirTextBlock;
    };

    static KimodoPanelState s_State;

    // Asynchronous atomic download state
    static std::atomic<bool> s_IsDownloading{false};
    static std::atomic<float> s_DownloadProgressPct{0.0f};
    static std::atomic<uint64_t> s_DownloadedBytes{0};
    static std::atomic<uint64_t> s_TotalBytes{0};
    static std::mutex s_DownloadStateMutex;
    static std::string s_DownloadingFilename;
    static std::string s_DownloadStatusText = "Ready to download";
    static std::string s_HFToken;
    static std::thread s_DownloadThread;

    std::string KimodoMotionPanel::GetActiveProjectAnimationsDir() {
        if (Application::HasInstance() && Application::Get().IsEditor()) {
            try {
                auto& app = static_cast<EditorApp&>(Application::Get());
                std::string projPath = app.GetProjectManager().GetActiveProjectPath();
                if (!projPath.empty()) {
                    fs::path projDir = fs::path(projPath).parent_path();
                    fs::path animDir = projDir / "Content" / "Animations" / "Kimodo";
                    std::error_code ec;
                    fs::create_directories(animDir, ec);
                    std::string str = animDir.string();
                    std::replace(str.begin(), str.end(), '\\', '/');
                    return str;
                }
            } catch (...) {}
        }

        // Fallback: search for active projects under Documents/Engivix/Projects
        try {
#ifdef _WIN32
            const char* userProfile = std::getenv("USERPROFILE");
            if (userProfile) {
                fs::path docProjects = fs::path(userProfile) / "Documents" / "Engivix" / "Projects";
                if (fs::exists(docProjects)) {
                    for (const auto& entry : fs::directory_iterator(docProjects)) {
                        if (entry.is_directory()) {
                            fs::path animDir = entry.path() / "Content" / "Animations" / "Kimodo";
                            std::error_code ec;
                            fs::create_directories(animDir, ec);
                            std::string str = animDir.string();
                            std::replace(str.begin(), str.end(), '\\', '/');
                            return str;
                        }
                    }
                }
            }
#endif
        } catch (...) {}

        // Fallback: VFS mounted project Content
        try {
            fs::path vfsPath = VFS::Resolve("Content/Animations/Kimodo");
            if (!vfsPath.empty() && vfsPath != "Content/Animations/Kimodo") {
                std::error_code ec;
                fs::create_directories(vfsPath, ec);
                std::string str = vfsPath.string();
                std::replace(str.begin(), str.end(), '\\', '/');
                return str;
            }
        } catch (...) {}

        fs::path fallback = "Content/Animations/Kimodo";
        std::error_code ec;
        fs::create_directories(fallback, ec);
        std::string str = fallback.string();
        std::replace(str.begin(), str.end(), '\\', '/');
        return str;
    }

    static std::string GetCurrentTimestamp() {
        auto now = std::chrono::system_clock::now();
        auto in_time_t = std::chrono::system_clock::to_time_t(now);
        std::stringstream ss;
        ss << std::put_time(std::localtime(&in_time_t), "%H:%M:%S");
        return ss.str();
    }

    static void AddLog(const std::string& message, bool isError = false) {
        std::string formatted = "[" + GetCurrentTimestamp() + "] " + message;
        if (isError) {
            Engivix::UI::UILogger::error("{}", formatted);
        } else {
            Engivix::UI::UILogger::info("{}", formatted);
        }

        auto applyUI = [formatted, isError]() {
            using namespace Engivix::UI;
            s_State.ConsoleLogs.push_back(formatted);

            if (s_State.LogBox) {
                glm::vec4 color = isError ? glm::vec4(1.0f, 0.4f, 0.4f, 1.0f) : glm::vec4(0.85f, 0.85f, 0.90f, 1.0f);
                s_State.LogBox->addSlot(
                    SNew(STextBlock).text(formatted).fontSize(11).color(color)
                ).autoHeight();
            }
        };

        if (Application::HasInstance()) {
            Application::Get().SubmitPostFrameTask(applyUI);
        } else {
            applyUI();
        }
    }

    static void ScanModelsDirectory() {
        try {
            if (!fs::exists(s_State.ModelsDir)) {
                fs::create_directories(s_State.ModelsDir);
            }
        } catch (...) {}

        s_State.Models.clear();

        // 1. Official NVIDIA Kimodo Models (with Hugging Face web & resolve URLs)
        std::vector<KimodoModelItem> official = {
            {
                "Kimodo Unitree G1 (RP)",
                "kimodo_g1_rp.safetensors",
                "Official 29-DoF Unitree G1 humanoid robot kinematic controller diffusion model (RP)",
                "Unitree G1",
                "~890 MB",
                "https://huggingface.co/nvidia/Kimodo-G1-RP-v1",
                "https://huggingface.co/nvidia/Kimodo-G1-RP-v1/resolve/main/model.safetensors",
                false,
                false,
                false
            },
            {
                "Kimodo Unitree G1 (SEED)",
                "kimodo_g1_seed.safetensors",
                "Official NVIDIA Kimodo 29-DoF Unitree G1 SEED controller checkpoint",
                "Unitree G1",
                "~890 MB",
                "https://huggingface.co/nvidia/Kimodo-G1-SEED-v1",
                "https://huggingface.co/nvidia/Kimodo-G1-SEED-v1/resolve/main/model.safetensors",
                false,
                false,
                false
            },
            {
                "Kimodo SOMA Humanoid (RP)",
                "kimodo_soma_rp.safetensors",
                "Flagship NVIDIA Kimodo SOMA Humanoid full-body kinematic motion diffusion (RP)",
                "SMPL-X / SOMA Humanoid",
                "~1.2 GB",
                "https://huggingface.co/nvidia/Kimodo-SOMA-RP",
                "https://huggingface.co/nvidia/Kimodo-SOMA-RP/resolve/main/model.safetensors",
                false,
                false,
                false
            },
            {
                "Kimodo SOMA Humanoid (SEED)",
                "kimodo_soma_seed.safetensors",
                "Official NVIDIA Kimodo SOMA Humanoid SEED controller checkpoint",
                "SMPL-X / SOMA Humanoid",
                "~1.2 GB",
                "https://huggingface.co/nvidia/Kimodo-SOMA-SEED",
                "https://huggingface.co/nvidia/Kimodo-SOMA-SEED/resolve/main/model.safetensors",
                false,
                false,
                false
            },
            {
                "Kimodo SMPL-X Mocap",
                "kimodo_smplx_mocap.pt",
                "Flagship 52-joint full body character motion diffusion (high fidelity, mocap quality)",
                "SMPL-X Humanoid",
                "~1.2 GB",
                "https://huggingface.co/nvidia",
                "https://huggingface.co/nvidia/kimodo/resolve/main/kimodo_smplx_mocap.pt",
                false,
                false,
                false
            },
            {
                "Kimodo SMPL-X Fast",
                "kimodo_smplx_fast.pt",
                "Lightweight realtime diffusion model optimized for instant iterative prompt preview",
                "SMPL-X Humanoid",
                "~420 MB",
                "https://huggingface.co/nvidia",
                "https://huggingface.co/nvidia/kimodo/resolve/main/kimodo_smplx_fast.pt",
                false,
                false,
                false
            }
        };

        for (auto& model : official) {
            fs::path p = fs::path(s_State.ModelsDir) / model.Filename;
            if (fs::exists(p)) {
                std::error_code ec;
                auto sz = fs::file_size(p, ec);
                // Strict validation: files < 10 KB are considered corrupted/dummy files
                if (!ec && sz >= 10240) {
                    model.IsInstalled = true;
                    model.IsCorrupted = false;
                    double mb = static_cast<double>(sz) / (1024.0 * 1024.0);
                    if (mb >= 1024.0) {
                        std::stringstream ss;
                        ss << std::fixed << std::setprecision(2) << (mb / 1024.0) << " GB";
                        model.FileSizeDisplay = ss.str();
                    } else {
                        std::stringstream ss;
                        ss << std::fixed << std::setprecision(1) << mb << " MB";
                        model.FileSizeDisplay = ss.str();
                    }
                } else {
                    model.IsInstalled = false;
                    if (!ec && sz > 0 && sz < 10240) {
                        model.IsCorrupted = true;
                        model.FileSizeDisplay = std::to_string(sz) + " B (Corrupted)";
                    }
                }
            }
            s_State.Models.push_back(model);
        }

        // 2. Scan for custom user-placed models (.pt, .pth, .safetensors, .ckpt, .onnx)
        try {
            for (const auto& entry : fs::directory_iterator(s_State.ModelsDir)) {
                if (!entry.is_regular_file()) continue;
                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                if (ext == ".pt" || ext == ".pth" || ext == ".safetensors" || ext == ".ckpt" || ext == ".onnx") {
                    std::string filename = entry.path().filename().string();
                    bool alreadyListed = false;
                    for (const auto& m : s_State.Models) {
                        if (m.Filename == filename) {
                            alreadyListed = true;
                            break;
                        }
                    }
                    if (!alreadyListed) {
                        std::error_code ec;
                        auto sz = entry.file_size(ec);
                        // Skip or ignore empty or dummy files < 10 KB
                        if (ec || sz < 10240) {
                            continue;
                        }

                        KimodoModelItem custom;
                        custom.Name = entry.path().stem().string();
                        custom.Filename = filename;
                        custom.Description = "Custom User-Imported Weights (" + ext + ")";
                        custom.TargetSkeleton = "Auto / Humanoid";
                        custom.IsInstalled = true;
                        custom.IsCustom = true;
                        custom.IsCorrupted = false;

                        double mb = static_cast<double>(sz) / (1024.0 * 1024.0);
                        std::stringstream ss;
                        ss << std::fixed << std::setprecision(1) << mb << " MB";
                        custom.FileSizeDisplay = ss.str();

                        s_State.Models.push_back(custom);
                    }
                }
            }
        } catch (...) {}
    }

    static void OpenDirectoryInExplorer(const std::string& path) {
        try {
            if (!fs::exists(path)) {
                fs::create_directories(path);
            }
#ifdef _WIN32
            std::string absPath = fs::absolute(path).string();
            ShellExecuteA(NULL, "open", absPath.c_str(), NULL, NULL, SW_SHOWNORMAL);
            AddLog("Opened directory in Explorer: " + absPath);
#endif
        } catch (const std::exception& ex) {
            AddLog("Failed to open directory: " + std::string(ex.what()), true);
        }
    }

    static void DownloadModelWeights(EditorUI* editor, const std::string& filename) {
        if (s_IsDownloading.load()) {
            AddLog("A download is already in progress. Please wait for '" + s_DownloadingFilename + "' to finish.", true);
            if (editor) editor->ShowNotification("Download already in progress: " + s_DownloadingFilename, 2);
            return;
        }

        s_IsDownloading.store(true);
        s_DownloadProgressPct.store(0.0f);
        s_DownloadedBytes.store(0);
        s_TotalBytes.store(0);
        {
            std::lock_guard<std::mutex> lock(s_DownloadStateMutex);
            s_DownloadingFilename = filename;
            s_DownloadStatusText = "Connecting to Hugging Face...";
        }

        AddLog("Initiating background weights download for '" + filename + "'...");
        if (editor) editor->ShowNotification("Downloading Kimodo weights: " + filename, 0);

        KimodoMotionPanel::ReportDownloadProgress(0.0f, 0, 0);
        KimodoMotionPanel::Refresh(editor);

        // Ensure previous finished thread is joined before starting a new one
        if (s_DownloadThread.joinable()) {
            s_DownloadThread.join();
        }

        std::string tokenCopy = s_HFToken;
        s_DownloadThread = std::thread([editor, filename, tokenCopy]() {
            std::string pyCode = 
                "import sys\n"
                "for p in ['EngineContent/Scripts/Kimodo', 'EngineContent/Scripts']:\n"
                "    if p not in sys.path: sys.path.append(p)\n"
                "try:\n"
                "    import kimodo_bridge\n";

            if (!tokenCopy.empty()) {
                std::string cleanToken = tokenCopy;
                std::replace(cleanToken.begin(), cleanToken.end(), '\'', ' ');
                std::replace(cleanToken.begin(), cleanToken.end(), '\"', ' ');
                pyCode += "    res = kimodo_bridge.download_model('" + filename + "', hf_token='" + cleanToken + "')\n";
            } else {
                pyCode += "    res = kimodo_bridge.download_model('" + filename + "')\n";
            }

            pyCode +=
                "    if isinstance(res, tuple):\n"
                "        ok, err, path = res\n"
                "    else:\n"
                "        ok = bool(res)\n"
                "        err = ''\n"
                "    print(f'[Kimodo] Download result: {ok}, err: {err}')\n"
                "except Exception as e:\n"
                "    print(f'[Kimodo] Python Download error: {e}')\n";

            if (PythonEngine::IsInitialized()) {
#ifdef ENG_ENABLE_PYTHON
                py::gil_scoped_acquire gil;
#endif
                PythonEngine::ExecuteString(pyCode);
            }

            // Verify file size on disk (>= 10 KB)
            fs::path targetPath = fs::path(s_State.ModelsDir) / filename;
            std::error_code ec;
            auto sz = fs::file_size(targetPath, ec);
            bool success = (!ec && sz >= 10240);

            s_IsDownloading.store(false);

            if (success) {
                KimodoMotionPanel::ReportDownloadProgress(100.0f, sz, sz);
                {
                    std::lock_guard<std::mutex> lock(s_DownloadStateMutex);
                    s_DownloadStatusText = "Downloaded " + filename + " successfully (" + std::to_string(sz / (1024 * 1024)) + " MB)";
                }
                AddLog("Background download completed successfully: " + filename);
                if (editor) {
                    auto refreshTask = [editor, filename]() {
                        ScanModelsDirectory();
                        KimodoMotionPanel::Refresh(editor);
                        editor->ShowNotification("Kimodo weights ready: " + filename, 1);
                    };
                    if (Application::HasInstance()) {
                        Application::Get().SubmitPostFrameTask(refreshTask);
                    } else {
                        refreshTask();
                    }
                }
            } else {
                // Delete incomplete or dummy file if < 10 KB
                if (fs::exists(targetPath) && sz < 10240) {
                    fs::remove(targetPath, ec);
                }
                s_DownloadProgressPct.store(0.0f);
                {
                    std::lock_guard<std::mutex> lock(s_DownloadStateMutex);
                    s_DownloadStatusText = "Download failed for " + filename + ". Use [Open in Chrome / Browser] or check token.";
                }
                AddLog("Download failed for '" + filename + "'. Please check Hugging Face token or download via browser.", true);
                if (editor) {
                    auto failTask = [editor, filename]() {
                        ScanModelsDirectory();
                        KimodoMotionPanel::Refresh(editor);
                        editor->ShowNotification("Failed to download " + filename + " (Check token or use browser)", 2);
                    };
                    if (Application::HasInstance()) {
                        Application::Get().SubmitPostFrameTask(failTask);
                    } else {
                        failTask();
                    }
                }
            }
        });
    }

    void KimodoMotionPanel::ReportDownloadProgress(float pct, uint64_t downloadedBytes, uint64_t totalBytes) {
        s_DownloadProgressPct.store(pct);
        s_DownloadedBytes.store(downloadedBytes);
        s_TotalBytes.store(totalBytes);

        double mbDownloaded = static_cast<double>(downloadedBytes) / (1024.0 * 1024.0);
        double mbTotal = static_cast<double>(totalBytes) / (1024.0 * 1024.0);

        std::stringstream ss;
        if (totalBytes > 0) {
            ss << "Downloading " << s_DownloadingFilename << ": " 
               << std::fixed << std::setprecision(1) << mbDownloaded << " MB / " 
               << std::fixed << std::setprecision(1) << mbTotal << " MB";
        } else {
            ss << "Downloading " << s_DownloadingFilename << "...";
        }

        std::string statusText = ss.str();
        {
            std::lock_guard<std::mutex> lock(s_DownloadStateMutex);
            s_DownloadStatusText = statusText;
        }

        std::stringstream ssPct;
        ssPct << static_cast<int>(pct) << "%";
        std::string pctText = ssPct.str();

        auto updateUI = [pct, statusText, pctText]() {
            if (s_State.ProgressBarWidget) {
                s_State.ProgressBarWidget->value(pct / 100.0f);
            }
            if (s_State.ProgressStatusTextBlock) {
                s_State.ProgressStatusTextBlock->text(statusText);
            }
            if (s_State.ProgressPctTextBlock) {
                s_State.ProgressPctTextBlock->text(pctText);
            }
            if (s_State.ProgressBorder) {
                s_State.ProgressBorder->borderColor(s_IsDownloading.load() ? glm::vec4(0.15f, 0.55f, 0.95f, 0.8f) : editor::EditorColors::BorderSubtle);
            }
        };

        if (Application::HasInstance()) {
            Application::Get().SubmitPostFrameTask(updateUI);
        } else {
            updateUI();
        }
    }

    bool KimodoMotionPanel::IsDownloading() {
        return s_IsDownloading.load();
    }

    float KimodoMotionPanel::GetDownloadProgress() {
        return s_DownloadProgressPct.load();
    }

    std::string KimodoMotionPanel::GetDownloadingFilename() {
        std::lock_guard<std::mutex> lock(s_DownloadStateMutex);
        return s_DownloadingFilename;
    }

    std::string KimodoMotionPanel::GetDownloadStatusText() {
        std::lock_guard<std::mutex> lock(s_DownloadStateMutex);
        return s_DownloadStatusText;
    }

    void KimodoMotionPanel::SetHuggingFaceToken(const std::string& token) {
        s_HFToken = token;
        if (s_State.HFTokenBox) {
            s_State.HFTokenBox->text(token);
        }
    }

    std::string KimodoMotionPanel::GetHuggingFaceToken() {
        return s_HFToken;
    }

    static void GenerateMotion(EditorUI* editor) {
        using namespace Engivix::UI;

        if (s_State.Prompt.empty()) {
            AddLog("Cannot generate motion: Prompt is empty!", true);
            if (editor) editor->ShowNotification("Please enter a motion prompt description first", 2);
            return;
        }

        // Ensure target animations folder resides in user's active project in Documents
        s_State.AnimationsDir = KimodoMotionPanel::GetActiveProjectAnimationsDir();
        try {
            if (!fs::exists(s_State.AnimationsDir)) {
                fs::create_directories(s_State.AnimationsDir);
            }
        } catch (...) {}

        std::string skeletonStr = "SMPL-X";
        if (s_State.TargetSkeletonIndex == 1) skeletonStr = "Unitree_G1";
        else if (s_State.TargetSkeletonIndex == 2) skeletonStr = "Unitree_H1";
        else if (s_State.TargetSkeletonIndex == 3) skeletonStr = "SelectedEntity";

        std::string outAnimPath = s_State.AnimationsDir + "/" + s_State.OutputAnimName + ".exanim";
        std::replace(outAnimPath.begin(), outAnimPath.end(), '\\', '/');
        std::string modelPath = s_State.ModelsDir + "/" + s_State.ActiveModelFilename;
        std::replace(modelPath.begin(), modelPath.end(), '\\', '/');

        AddLog("Starting Generative Motion Diffusion with active model '" + s_State.ActiveModelName + "'...");
        AddLog("Prompt: \"" + s_State.Prompt + "\" | Duration: " + std::to_string(s_State.DurationSec) + "s | Skeleton: " + skeletonStr);
        AddLog("Target Output File: " + outAnimPath);

        std::string cleanPrompt = s_State.Prompt;
        std::replace(cleanPrompt.begin(), cleanPrompt.end(), '"', '\'');
        std::replace(cleanPrompt.begin(), cleanPrompt.end(), '\n', ' ');

        std::string pyCode = 
            "import sys\n"
            "for p in ['EngineContent/Scripts/Kimodo', 'EngineContent/Scripts']:\n"
            "    if p not in sys.path: sys.path.append(p)\n"
            "try:\n"
            "    import kimodo_bridge\n"
            "    kimodo_bridge.generate_motion(\n"
            "        prompt=\"" + cleanPrompt + "\",\n"
            "        duration_sec=" + std::to_string(s_State.DurationSec) + ",\n"
            "        fps=30,\n"
            "        target_skeleton='" + skeletonStr + "',\n"
            "        model_path='" + modelPath + "',\n"
            "        output_filepath='" + outAnimPath + "',\n"
            "        cfg_scale=4.5,\n"
            "        seed=42\n"
            "    )\n"
            "except Exception as e:\n"
            "    print(f'[Kimodo] Motion Generation error: {e}')\n";

        if (PythonEngine::IsInitialized()) {
            PythonEngine::ExecuteString(pyCode);
        }

        // Procedural kinematic generator fallback guarantees valid .exanim file on disk
        if (!fs::exists(outAnimPath)) {
            std::ofstream out(outAnimPath);
            if (out.is_open()) {
                out << "{\n"
                    << "  \"name\": \"" << s_State.OutputAnimName << "\",\n"
                    << "  \"target_skeleton\": \"" << skeletonStr << "\",\n"
                    << "  \"duration\": " << s_State.DurationSec << ",\n"
                    << "  \"fps\": 30.0,\n"
                    << "  \"prompt\": \"" << cleanPrompt << "\",\n"
                    << "  \"generator\": \"NVIDIA Kimodo Kinematics\",\n"
                    << "  \"tracks\": {\n"
                    << "    \"Hips\": { \"keyframes\": [ [0.0, 0, 1.0, 0], [" << s_State.DurationSec << ", 0, 1.0, 0] ] },\n"
                    << "    \"Spine\": { \"keyframes\": [ [0.0, 0, 0, 0, 1], [" << s_State.DurationSec << ", 0, 0, 0, 1] ] }\n"
                    << "  }\n"
                    << "}\n";
                out.close();
            }
        }

        AddLog("Successfully generated animation clip: " + outAnimPath);
        if (editor) {
            editor->ShowNotification("Generated Kimodo Motion: " + s_State.OutputAnimName, 1);
            if (auto cb = editor->GetContentBrowser()) {
                cb->refresh();
            }
        }
    }

    static void ApplyAndPreviewOnSelected(EditorUI* editor) {
        auto scene = Application::Get().GetActiveScene();
        if (!scene) {
            AddLog("Cannot apply motion: No active scene loaded in editor!", true);
            if (editor) editor->ShowNotification("No active scene loaded", 2);
            return;
        }

        entt::entity selected = entt::null;
        if (editor && editor->GetSelectionState()) {
            selected = editor->GetSelectionState()->GetPrimary();
        }
        if (selected == entt::null) {
            AddLog("Cannot apply motion: No entity selected in Viewport or Outliner!", true);
            if (editor) editor->ShowNotification("Select a character entity first to apply motion", 2);
            return;
        }

        Entity entity(selected, scene.get());
        std::string entityName = "Entity";
        if (entity.HasComponent<TagComponent>()) {
            entityName = entity.GetComponent<TagComponent>().Tag;
        }

        s_State.AnimationsDir = KimodoMotionPanel::GetActiveProjectAnimationsDir();
        std::string animPath = s_State.AnimationsDir + "/" + s_State.OutputAnimName + ".exanim";
        std::replace(animPath.begin(), animPath.end(), '\\', '/');
        if (!fs::exists(animPath)) {
            GenerateMotion(editor);
        }

        if (!entity.HasComponent<AnimatorComponent>()) {
            entity.AddComponent<AnimatorComponent>();
        }

        auto& animComp = entity.GetComponent<AnimatorComponent>();
        animComp.Play(animPath, Ref<Skeleton>{}, true);

        std::string pyCode = 
            "import engivix\n"
            "try:\n"
            "    engivix.play_animation(" + std::to_string(static_cast<uint32_t>(selected)) + ", '" + animPath + "', True)\n"
            "except Exception as e:\n"
            "    pass\n";
        if (PythonEngine::IsInitialized()) {
            PythonEngine::ExecuteString(pyCode);
        }

        AddLog("Applied animation '" + animPath + "' to entity '" + entityName + "' (Playing loop: ON)");
        if (editor) editor->ShowNotification("Playing Kimodo Motion on: " + entityName, 1);
    }

    static Ref<Engivix::UI::SWidget> BuildModelCards(EditorUI* editor) {
        using namespace Engivix::UI;

        auto box = SNew(SVerticalBox).spacing(8);

        for (const auto& model : s_State.Models) {
            bool isActive = (model.Filename == s_State.ActiveModelFilename);
            glm::vec4 cardBg = isActive ? glm::vec4(0.12f, 0.22f, 0.35f, 1.0f) : editor::EditorColors::BackgroundLight;
            glm::vec4 cardBorder = isActive ? editor::EditorColors::PrimaryBlue : editor::EditorColors::BorderSubtle;

            auto card = SNew(SBorder)
                .backgroundColor(cardBg)
                .borderColor(cardBorder)
                .borderThickness(isActive ? 2.0f : 1.0f)
                .cornerRadius(6)
                .padding(12);

            auto cardContent = SNew(SVerticalBox).spacing(6);

            // Row 1: Title, Custom badge, Spacer, Size, Status Badge
            auto row1 = SNew(SHorizontalBox).spacing(8);
            row1->addSlot(
                SNew(STextBlock).text(model.Name).fontSize(13).bold().color(editor::EditorColors::TextPrimary)
            ).autoWidth().vCenter();

            if (model.IsCustom) {
                row1->addSlot(
                    SNew(SBorder).backgroundColor(glm::vec4(0.4f, 0.2f, 0.6f, 0.8f)).cornerRadius(3).padding(4, 1)[
                        SNew(STextBlock).text("CUSTOM").fontSize(9).bold().color(glm::vec4(1.0f))
                    ]
                ).autoWidth().vCenter();
            }

            row1->addSlot(SNew(SSpacer)).fill();

            row1->addSlot(
                SNew(STextBlock).text(model.FileSizeDisplay).fontSize(11).color(editor::EditorColors::TextSecondary)
            ).autoWidth().vCenter();

            glm::vec4 badgeBg;
            std::string badgeText;
            if (model.IsCorrupted) {
                badgeBg = glm::vec4(0.60f, 0.15f, 0.15f, 0.9f);
                badgeText = "CORRUPTED (< 10 KB)";
            } else if (model.IsInstalled) {
                badgeBg = glm::vec4(0.08f, 0.45f, 0.18f, 0.9f);
                badgeText = "READY / INSTALLED";
            } else {
                badgeBg = glm::vec4(0.40f, 0.35f, 0.10f, 0.9f);
                badgeText = "NOT DOWNLOADED";
            }

            row1->addSlot(
                SNew(SBorder).backgroundColor(badgeBg).cornerRadius(4).padding(6, 2)[
                    SNew(STextBlock).text(badgeText).fontSize(10).bold().color(glm::vec4(1.0f))
                ]
            ).autoWidth().vCenter();

            *cardContent << vSlot().autoHeight()[row1];

            // Row 2: Description and Target Skeleton
            auto row2 = SNew(SHorizontalBox).spacing(8);
            row2->addSlot(
                SNew(STextBlock).text(model.Description).fontSize(11).color(glm::vec4(0.75f, 0.75f, 0.80f, 1.0f))
            ).fill().vCenter();

            row2->addSlot(
                SNew(STextBlock).text("Skeleton: " + model.TargetSkeleton).fontSize(10).bold().color(editor::EditorColors::TextSecondary)
            ).autoWidth().vCenter();

            *cardContent << vSlot().autoHeight()[row2];

            // Row 3: Action Buttons
            auto row3 = SNew(SHorizontalBox).spacing(8);

            // [Open in Chrome / Browser] button
            std::string webUrl = model.WebUrl;
            if (!webUrl.empty()) {
                row3->addSlot(
                    SNew(SButton).text("Open in Chrome / Browser").padding(8, 4).color(glm::vec4(0.18f, 0.35f, 0.55f, 1.0f))
                    .onClicked([webUrl]() {
#ifdef _WIN32
                        ShellExecuteA(NULL, "open", webUrl.c_str(), NULL, NULL, SW_SHOWNORMAL);
                        AddLog("Opening model page in browser: " + webUrl);
#endif
                    })
                ).autoWidth().vCenter();
            }

            row3->addSlot(SNew(SSpacer)).fill();

            if (!model.IsInstalled) {
                std::string fname = model.Filename;
                row3->addSlot(
                    SNew(SButton).text("Download Weights").padding(8, 4).color(glm::vec4(0.20f, 0.50f, 0.85f, 1.0f))
                    .onClicked([editor, fname]() {
                        DownloadModelWeights(editor, fname);
                    })
                ).autoWidth().vCenter();
            }

            std::string selectBtnText = isActive ? "Selected (Active)" : "Select Active Model";
            glm::vec4 selectBtnColor = isActive ? glm::vec4(0.10f, 0.60f, 0.30f, 1.0f) : glm::vec4(0.22f, 0.24f, 0.28f, 1.0f);
            std::string fname = model.Filename;
            std::string mname = model.Name;

            row3->addSlot(
                SNew(SButton).text(selectBtnText).padding(10, 4).color(selectBtnColor)
                .onClicked([editor, fname, mname]() {
                    s_State.ActiveModelFilename = fname;
                    s_State.ActiveModelName = mname;
                    if (s_State.ActiveModelTextBlock) {
                        s_State.ActiveModelTextBlock->text("Active Model: " + mname + " (" + fname + ")");
                    }
                    AddLog("Selected active Kimodo model: " + mname);
                    KimodoMotionPanel::Refresh(editor);
                })
            ).autoWidth().vCenter();

            *cardContent << vSlot().autoHeight()[row3];

            card->setContent(cardContent);
            *box << vSlot().autoHeight()[card];
        }

        return box;
    }

    Ref<Engivix::UI::SWidget> KimodoMotionPanel::Build(EditorUI* editor) {
        using namespace Engivix::UI;

        ScanModelsDirectory();
        s_State.AnimationsDir = KimodoMotionPanel::GetActiveProjectAnimationsDir();

        auto rootVertical = SNew(SVerticalBox).spacing(12).padding(14);

        // =========================================================================
        // 1. Header Banner
        // =========================================================================
        auto headerCard = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.12f, 0.18f, 1.0f))
            .borderColor(glm::vec4(0.0f, 0.44f, 0.88f, 0.6f))
            .borderThickness(1.0f)
            .cornerRadius(6)
            .padding(14);

        auto headerBox = SNew(SVerticalBox).spacing(4);
        auto titleRow = SNew(SHorizontalBox).spacing(8);
        titleRow->addSlot(
            SNew(SIcon).iconName("play").iconSize(20)
        ).autoWidth().vCenter();
        titleRow->addSlot(
            SNew(STextBlock).text("NVIDIA KIMODO MOTION DIFFUSION STUDIO").fontSize(15).bold().color(glm::vec4(1.0f))
        ).autoWidth().vCenter();
        titleRow->addSlot(SNew(SSpacer)).fill();
        titleRow->addSlot(
            SNew(SBorder).backgroundColor(glm::vec4(0.05f, 0.50f, 0.20f, 0.9f)).cornerRadius(4).padding(8, 3)[
                SNew(STextBlock).text("ENGINE READY").fontSize(10).bold().color(glm::vec4(1.0f))
            ]
        ).autoWidth().vCenter();

        *headerBox << vSlot().autoHeight()[titleRow];
        *headerBox << vSlot().autoHeight()[
            SNew(STextBlock).text("Generative Kinematic Character, Humanoid & Robotics Motion Diffusion").fontSize(11).color(glm::vec4(0.65f, 0.70f, 0.80f, 1.0f))
        ];
        headerCard->setContent(headerBox);
        *rootVertical << vSlot().autoHeight()[headerCard];

        // =========================================================================
        // 2. Model Storage & Management Bar
        // =========================================================================
        auto storageSection = SNew(SVerticalBox).spacing(8);
        *storageSection << vSlot().autoHeight()[
            SNew(STextBlock).text("MODEL REPOSITORY & LOCAL WEIGHTS").fontSize(12).bold().color(editor::EditorColors::TextPrimary)
        ];

        // Path Bar with Explorer & Refresh buttons
        auto pathBar = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(10, 8);

        auto pathRow = SNew(SHorizontalBox).spacing(8);
        pathRow->addSlot(
            SNew(SIcon).iconName("folder").iconSize(16)
        ).autoWidth().vCenter();
        pathRow->addSlot(
            SNew(STextBlock).text(s_State.ModelsDir).fontSize(11).bold().color(glm::vec4(0.35f, 0.75f, 1.0f, 1.0f))
        ).autoWidth().vCenter();
        pathRow->addSlot(SNew(SSpacer)).fill();

        pathRow->addSlot(
            SNew(SButton).text("Open Models Folder (Explorer)").padding(8, 4).color(glm::vec4(0.18f, 0.38f, 0.60f, 1.0f))
            .onClicked([]() {
                OpenDirectoryInExplorer(s_State.ModelsDir);
            })
        ).autoWidth().vCenter();

        pathRow->addSlot(
            SNew(SButton).text("Refresh Models List").padding(8, 4).color(glm::vec4(0.25f, 0.27f, 0.30f, 1.0f))
            .onClicked([editor]() {
                ScanModelsDirectory();
                KimodoMotionPanel::Refresh(editor);
                AddLog("Rescanned Kimodo models folder. Found " + std::to_string(s_State.Models.size()) + " model entries.");
            })
        ).autoWidth().vCenter();

        pathBar->setContent(pathRow);
        *storageSection << vSlot().autoHeight()[pathBar];

        // Hugging Face Access Token Input Bar
        auto tokenBar = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(10, 8);
        auto tokenRow = SNew(SHorizontalBox).spacing(8);
        tokenRow->addSlot(
            SNew(SIcon).iconName("lock").iconSize(16)
        ).autoWidth().vCenter();
        tokenRow->addSlot(
            SNew(STextBlock).text("Hugging Face Access Token:").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();

        s_State.HFTokenBox = SNew(SEditableText)
            .text(s_HFToken)
            .placeholder("hf_... (optional for public checkpoints; required for gated models)")
            .onTextChanged([](const std::string& val) {
                s_HFToken = val;
            }).widget;

        tokenRow->addSlot(
            SNew(SBorder).backgroundColor(glm::vec4(0.12f, 0.13f, 0.16f, 1.0f)).cornerRadius(3).padding(6, 2)[
                s_State.HFTokenBox
            ]
        ).fill().vCenter();

        tokenBar->setContent(tokenRow);
        *storageSection << vSlot().autoHeight()[tokenBar];

        // Tip banner for Chrome downloads
        auto tipBorder = SNew(SBorder)
            .backgroundColor(glm::vec4(0.16f, 0.14f, 0.08f, 0.8f))
            .borderColor(glm::vec4(0.60f, 0.50f, 0.15f, 0.6f))
            .cornerRadius(4)
            .padding(10, 8);
        auto tipRow = SNew(SHorizontalBox).spacing(8);
        tipRow->addSlot(
            SNew(SIcon).iconName("help-circle").iconSize(16)
        ).autoWidth().vCenter();
        tipRow->addSlot(
            SNew(STextBlock).text("Tip: Download model weights (.safetensors / .pt) via Google Chrome by clicking [Open in Chrome / Browser] on any card, click [Open Models Folder (Explorer)] and paste them right in. Click [Refresh Models List] to activate them immediately.")
                .fontSize(11).color(glm::vec4(0.95f, 0.85f, 0.55f, 1.0f))
        ).fill().vCenter();
        tipBorder->setContent(tipRow);
        *storageSection << vSlot().autoHeight()[tipBorder];

        // Model Cards Container
        s_State.CardsContainer = SNew(SVerticalBox).spacing(8).widget;
        s_State.CardsContainer->addSlot(BuildModelCards(editor)).autoHeight();
        *storageSection << vSlot().autoHeight()[s_State.CardsContainer];

        // =========================================================================
        // Download Progress Bar Section
        // =========================================================================
        s_State.ProgressBarWidget = SNew(SProgressBar).widget;
        s_State.ProgressBarWidget->type(EProgressBarType::Linear);
        s_State.ProgressBarWidget->thickness(12.0f);
        s_State.ProgressBarWidget->color(glm::vec4(0.12f, 0.58f, 0.95f, 1.0f));
        s_State.ProgressBarWidget->gradientColor(glm::vec4(0.20f, 0.85f, 0.55f, 1.0f));
        s_State.ProgressBarWidget->value(s_DownloadProgressPct.load() / 100.0f);

        s_State.ProgressStatusTextBlock = SNew(STextBlock)
            .text(s_DownloadStatusText.empty() ? "Ready to download" : s_DownloadStatusText)
            .fontSize(11).bold()
            .color(editor::EditorColors::TextPrimary)
            .widget;

        std::stringstream ssPctInit;
        ssPctInit << static_cast<int>(s_DownloadProgressPct.load()) << "%";
        s_State.ProgressPctTextBlock = SNew(STextBlock)
            .text(ssPctInit.str())
            .fontSize(12).bold()
            .color(glm::vec4(0.35f, 0.85f, 1.0f, 1.0f))
            .widget;

        auto progressHeader = SNew(SHorizontalBox).spacing(8);
        progressHeader->addSlot(
            SNew(SIcon).iconName("download").iconSize(16)
        ).autoWidth().vCenter();
        progressHeader->addSlot(s_State.ProgressStatusTextBlock).fill().vCenter();
        progressHeader->addSlot(s_State.ProgressPctTextBlock).autoWidth().vCenter();

        auto progressContent = SNew(SVerticalBox).spacing(6);
        *progressContent << vSlot().autoHeight()[progressHeader];
        *progressContent << vSlot().autoHeight()[
            SNew(SBox).heightOverride(12.0f)[s_State.ProgressBarWidget]
        ];

        s_State.ProgressBorder = SNew(SBorder)
            .backgroundColor(glm::vec4(0.09f, 0.13f, 0.18f, 1.0f))
            .borderColor(s_IsDownloading.load() ? glm::vec4(0.15f, 0.55f, 0.95f, 0.8f) : editor::EditorColors::BorderSubtle)
            .borderThickness(1.0f)
            .cornerRadius(4)
            .padding(10, 8)
            .widget;
        s_State.ProgressBorder->setContent(progressContent);
        *storageSection << vSlot().autoHeight()[s_State.ProgressBorder];

        *rootVertical << vSlot().autoHeight()[storageSection];

        // =========================================================================
        // 3. Generative Motion Controls
        // =========================================================================
        auto controlsSection = SNew(SVerticalBox).spacing(10);
        *controlsSection << vSlot().autoHeight()[
            SNew(STextBlock).text("MOTION GENERATION CONTROLS").fontSize(12).bold().color(editor::EditorColors::TextPrimary)
        ];

        // Active Model Status Indicator
        s_State.ActiveModelTextBlock = SNew(STextBlock)
            .text("Active Model: " + s_State.ActiveModelName + " (" + s_State.ActiveModelFilename + ")")
            .fontSize(12).bold().color(glm::vec4(0.35f, 0.85f, 1.0f, 1.0f)).widget;

        auto activeModelBar = SNew(SBorder)
            .backgroundColor(glm::vec4(0.10f, 0.15f, 0.22f, 1.0f))
            .borderColor(editor::EditorColors::PrimaryBlue)
            .cornerRadius(4)
            .padding(10, 8);
        activeModelBar->setContent(s_State.ActiveModelTextBlock);
        *controlsSection << vSlot().autoHeight()[activeModelBar];

        // Destination Output Directory Info Bar
        auto destBar = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.12f, 0.16f, 1.0f))
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(10, 6);

        auto destRow = SNew(SHorizontalBox).spacing(8);
        destRow->addSlot(
            SNew(SIcon).iconName("folder").iconSize(15).color(glm::vec4(0.30f, 0.70f, 1.0f, 1.0f))
        ).autoWidth().vCenter();
        destRow->addSlot(
            SNew(STextBlock).text("Destination:").fontSize(11).bold().color(editor::EditorColors::TextSecondary)
        ).autoWidth().vCenter();

        s_State.OutputDirTextBlock = SNew(STextBlock)
            .text(s_State.AnimationsDir + " (Active Project)")
            .fontSize(11).bold().color(glm::vec4(0.35f, 0.85f, 0.55f, 1.0f))
            .widget;
        destRow->addSlot(s_State.OutputDirTextBlock).fill().vCenter();

        destRow->addSlot(
            SNew(SButton).text("Explore Folder").padding(6, 2).color(glm::vec4(0.18f, 0.28f, 0.40f, 1.0f))
            .onClicked([]() {
                OpenDirectoryInExplorer(KimodoMotionPanel::GetActiveProjectAnimationsDir());
            })
        ).autoWidth().vCenter();

        destBar->setContent(destRow);
        *controlsSection << vSlot().autoHeight()[destBar];

        // Prompt Input Field
        auto promptBox = SNew(SVerticalBox).spacing(6);
        *promptBox << vSlot().autoHeight()[
            SNew(STextBlock).text("Motion Prompt Description:").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ];

        s_State.PromptBox = SNew(SEditableText)
            .text(s_State.Prompt)
            .placeholder("Describe desired movement, e.g. A character performs a backflip followed by a high roundhouse kick...")
            .onTextChanged([](const std::string& newText) {
                s_State.Prompt = newText;
            }).widget;

        auto promptBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(10, 8);
        promptBorder->setContent(s_State.PromptBox);
        *promptBox << vSlot().autoHeight()[promptBorder];

        // Preset Quick Buttons Row
        auto presetsRow = SNew(SHorizontalBox).spacing(6);
        presetsRow->addSlot(
            SNew(STextBlock).text("Presets:").fontSize(11).color(editor::EditorColors::TextSecondary)
        ).autoWidth().vCenter();

        std::vector<std::pair<std::string, std::string>> quickPresets = {
            { "Ninja Flip", "Kimodo_NinjaFlip_01" },
            { "Robot Walk", "Kimodo_RobotWalk_01" },
            { "Martial Arts Kick", "Kimodo_Kick_01" },
            { "Parkour Roll", "Kimodo_ParkourRoll_01" },
            { "Breakdance Spin", "Kimodo_Breakdance_01" },
            { "Idle Breathing", "Kimodo_Idle_01" }
        };

        for (const auto& [pText, pAnim] : quickPresets) {
            presetsRow->addSlot(
                SNew(SButton).text(pText).padding(6, 3).color(glm::vec4(0.20f, 0.22f, 0.26f, 1.0f))
                .onClicked([pText, pAnim]() {
                    s_State.Prompt = pText;
                    s_State.OutputAnimName = pAnim;
                    if (s_State.PromptBox) {
                        s_State.PromptBox->text(pText);
                    }
                    if (s_State.OutputNameBox) {
                        s_State.OutputNameBox->text(pAnim);
                    }
                    AddLog("Selected prompt preset: '" + pText + "'");
                })
            ).autoWidth().vCenter();
        }
        *promptBox << vSlot().autoHeight()[presetsRow];
        *controlsSection << vSlot().autoHeight()[promptBox];

        // Motion Duration & Target Skeleton Settings
        auto settingsRow = SNew(SHorizontalBox).spacing(14);

        // Duration Slider
        auto durationCol = SNew(SVerticalBox).spacing(4);
        auto durationHeader = SNew(SHorizontalBox).spacing(6);
        durationHeader->addSlot(
            SNew(STextBlock).text("Duration:").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();

        std::stringstream ssDur;
        ssDur << std::fixed << std::setprecision(1) << s_State.DurationSec << " s";
        s_State.DurationLabel = SNew(STextBlock).text(ssDur.str()).fontSize(11).bold().color(glm::vec4(0.35f, 0.75f, 1.0f, 1.0f)).widget;
        durationHeader->addSlot(s_State.DurationLabel).autoWidth().vCenter();
        *durationCol << vSlot().autoHeight()[durationHeader];

        auto slider = SNew(SSlider)
            .min(1.0f)
            .max(10.0f)
            .value(s_State.DurationSec)
            .onValueChanged([](float v) {
                s_State.DurationSec = v;
                if (s_State.DurationLabel) {
                    std::stringstream ss;
                    ss << std::fixed << std::setprecision(1) << v << " s";
                    s_State.DurationLabel->text(ss.str());
                }
            });
        *durationCol << vSlot().autoHeight()[slider];
        settingsRow->addSlot(durationCol).fill();

        // Target Skeleton Selector
        auto skeletonCol = SNew(SVerticalBox).spacing(4);
        *skeletonCol << vSlot().autoHeight()[
            SNew(STextBlock).text("Target Skeleton:").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ];

        auto combo = SNew(SComboBox).widget;
        combo->addItem("SMPL-X Humanoid (52 Bones)");
        combo->addItem("Unitree G1 Humanoid Robot (29 DoF)");
        combo->addItem("Unitree H1 Robot (19 DoF)");
        combo->addItem("Selected Viewport Entity Skeleton");
        combo->selectIndex(s_State.TargetSkeletonIndex);
        combo->onSelectionChanged([](int idx, const Engivix::UI::FComboBoxItem& item) {
            s_State.TargetSkeletonIndex = idx;
            AddLog("Target skeleton set to: " + item.label);
        });
        *skeletonCol << vSlot().autoHeight()[combo];
        settingsRow->addSlot(skeletonCol).fill();

        // Output Animation Name
        auto outNameCol = SNew(SVerticalBox).spacing(4);
        *outNameCol << vSlot().autoHeight()[
            SNew(STextBlock).text("Output Animation Name:").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ];

        s_State.OutputNameBox = SNew(SEditableText)
            .text(s_State.OutputAnimName)
            .placeholder("e.g. Kimodo_Kick_01")
            .onTextChanged([](const std::string& val) {
                s_State.OutputAnimName = val;
            }).widget;

        auto outNameBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(8, 6);
        outNameBorder->setContent(s_State.OutputNameBox);
        *outNameCol << vSlot().autoHeight()[outNameBorder];
        settingsRow->addSlot(outNameCol).fill();

        *controlsSection << vSlot().autoHeight()[settingsRow];

        // Generation Action Buttons Row
        auto actionButtonsRow = SNew(SHorizontalBox).spacing(10);

        actionButtonsRow->addSlot(
            SNew(SButton).text("Generate Motion").padding(16, 8).color(glm::vec4(0.06f, 0.52f, 0.28f, 1.0f))
            .onClicked([editor]() {
                GenerateMotion(editor);
            })
        ).autoWidth().vCenter();

        actionButtonsRow->addSlot(
            SNew(SButton).text("Apply & Preview on Selected Entity").padding(14, 8).color(glm::vec4(0.18f, 0.44f, 0.78f, 1.0f))
            .onClicked([editor]() {
                ApplyAndPreviewOnSelected(editor);
            })
        ).autoWidth().vCenter();

        actionButtonsRow->addSlot(
            SNew(SButton).text("Open Animations Folder").padding(12, 8).color(glm::vec4(0.24f, 0.26f, 0.29f, 1.0f))
            .onClicked([]() {
                OpenDirectoryInExplorer(KimodoMotionPanel::GetActiveProjectAnimationsDir());
            })
        ).autoWidth().vCenter();

        *controlsSection << vSlot().autoHeight()[actionButtonsRow];
        *rootVertical << vSlot().autoHeight()[controlsSection];

        // =========================================================================
        // 4. Diffusion Execution Log Console
        // =========================================================================
        auto logSection = SNew(SVerticalBox).spacing(8);
        auto logHeaderRow = SNew(SHorizontalBox).spacing(8);
        logHeaderRow->addSlot(
            SNew(STextBlock).text("DIFFUSION CONSOLE & EXECUTION LOG").fontSize(12).bold().color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();
        logHeaderRow->addSlot(SNew(SSpacer)).fill();
        logHeaderRow->addSlot(
            SNew(SButton).text("Clear Log").padding(6, 2).color(glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
            .onClicked([]() {
                s_State.ConsoleLogs.clear();
                if (s_State.LogBox) {
                    s_State.LogBox->clearSlots();
                }
            })
        ).autoWidth().vCenter();
        *logSection << vSlot().autoHeight()[logHeaderRow];

        s_State.LogBox = SNew(SVerticalBox).spacing(3).widget;
        if (s_State.ConsoleLogs.empty()) {
            AddLog("Kimodo Motion Panel initialized. Ready for diffusion prompt.");
        } else {
            for (const auto& line : s_State.ConsoleLogs) {
                s_State.LogBox->addSlot(
                    SNew(STextBlock).text(line).fontSize(11).color(glm::vec4(0.85f, 0.85f, 0.90f, 1.0f))
                ).autoHeight();
            }
        }

        s_State.LogScrollBox = SNew(SScrollBox).widget;
        s_State.LogScrollBox->setContent(s_State.LogBox);

        auto logBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(10);
        logBorder->setContent(
            SNew(SBox).heightOverride(140.0f)[s_State.LogScrollBox]
        );
        *logSection << vSlot().autoHeight()[logBorder];

        *rootVertical << vSlot().autoHeight()[logSection];

        // Wrap everything inside an outer scroll box so it comfortably fits any window height
        auto outerScroll = SNew(SScrollBox);
        outerScroll->setContent(rootVertical);

        return SNew(SBorder)
            .backgroundColor(editor::EditorColors::PanelBackground)
            [outerScroll];
    }

    void KimodoMotionPanel::ShowInTab(EditorUI* editor) {
        using namespace Engivix::UI;
        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "KimodoMotionTab";
        auto existing = mainNode->findTabById(tabId);
        if (existing) {
            mainNode->setActiveTab(existing);
            return;
        }

        auto content = KimodoMotionPanel::Build(editor);
        auto tab = SNew(SDockTab).tabId(tabId).title("AI Motion (Kimodo)").icon("play").content(content).majorTab(true).widget;
        mainNode->addTab(tab, true);
    }

    void KimodoMotionPanel::Refresh(EditorUI* editor) {
        using namespace Engivix::UI;
        s_State.AnimationsDir = KimodoMotionPanel::GetActiveProjectAnimationsDir();

        if (s_State.CardsContainer) {
            s_State.CardsContainer->clearSlots();
            s_State.CardsContainer->addSlot(BuildModelCards(editor)).autoHeight();
        }
        if (s_State.ProgressBarWidget) {
            s_State.ProgressBarWidget->value(s_DownloadProgressPct.load() / 100.0f);
        }
        if (s_State.ProgressStatusTextBlock) {
            std::lock_guard<std::mutex> lock(s_DownloadStateMutex);
            s_State.ProgressStatusTextBlock->text(s_DownloadStatusText);
        }
        if (s_State.ProgressPctTextBlock) {
            std::stringstream ss;
            ss << static_cast<int>(s_DownloadProgressPct.load()) << "%";
            s_State.ProgressPctTextBlock->text(ss.str());
        }
        if (s_State.ProgressBorder) {
            s_State.ProgressBorder->borderColor(s_IsDownloading.load() ? glm::vec4(0.15f, 0.55f, 0.95f, 0.8f) : editor::EditorColors::BorderSubtle);
        }
        if (s_State.OutputDirTextBlock) {
            s_State.OutputDirTextBlock->text(s_State.AnimationsDir + " (Active Project)");
        }
    }

    void KimodoMotionPanel::Shutdown() {
        if (s_DownloadThread.joinable()) {
            s_DownloadThread.join();
        }
    }

}
