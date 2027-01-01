#pragma once
#include <string>
#include <optional>

#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h> 
#endif

namespace Engivix {

class NativeDialogs {
public:
    static std::optional<std::string> OpenFile(const wchar_t* filterName = L"Engivix Scene (*.escene)", const wchar_t* filterSpec = L"*.escene") {
#ifdef _WIN32
        std::string result = "";
        
        HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return std::nullopt;
        bool needsCoUninit = (hr == S_OK || hr == S_FALSE);

        IFileOpenDialog* pFileOpen = nullptr;
        hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, 
            IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));

        if (SUCCEEDED(hr)) {
            FILEOPENDIALOGOPTIONS options;
            hr = pFileOpen->GetOptions(&options);
            if (SUCCEEDED(hr)) {
                pFileOpen->SetOptions(options | FOS_FILEMUSTEXIST);
            }

            COMDLG_FILTERSPEC fileTypes[] = {
                { filterName, filterSpec },
                { L"All Files (*.*)", L"*.*" }
            };
            pFileOpen->SetFileTypes(ARRAYSIZE(fileTypes), fileTypes);

            hr = pFileOpen->Show(NULL);

            if (SUCCEEDED(hr)) {
                IShellItem* pItem = nullptr;
                hr = pFileOpen->GetResult(&pItem);
                if (SUCCEEDED(hr)) {
                    PWSTR pszFilePath = nullptr;
                    hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
                    if (SUCCEEDED(hr) && pszFilePath) {
                        int size_needed = WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, NULL, 0, NULL, NULL);
                        if (size_needed > 0) {
                            result.resize(size_needed - 1);
                            WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, &result[0], size_needed, NULL, NULL);
                        }
                        CoTaskMemFree(pszFilePath);
                    }
                    pItem->Release();
                }
            }
            pFileOpen->Release();
        }

        if (needsCoUninit) CoUninitialize();

        if (!result.empty()) {
            std::replace(result.begin(), result.end(), '\\', '/');
            return result;
        }
#endif
        return std::nullopt;
    }

    static std::optional<std::string> SaveFile(const wchar_t* filterName = L"Engivix Vehicle Config (*.exveh)", const wchar_t* filterSpec = L"*.exveh", const wchar_t* defaultExt = L"exveh") {
#ifdef _WIN32
        std::string result;
        HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return std::nullopt;
        bool needsCoUninit = (hr == S_OK || hr == S_FALSE);

        IFileSaveDialog* pFileSave = nullptr;
        hr = CoCreateInstance(CLSID_FileSaveDialog, NULL, CLSCTX_ALL, IID_IFileSaveDialog, reinterpret_cast<void**>(&pFileSave));
        if (SUCCEEDED(hr)) {
            COMDLG_FILTERSPEC fileTypes[] = {
                { filterName, filterSpec },
                { L"All Files (*.*)", L"*.*" }
            };
            pFileSave->SetFileTypes(ARRAYSIZE(fileTypes), fileTypes);
            pFileSave->SetDefaultExtension(defaultExt);
            hr = pFileSave->Show(NULL);
            if (SUCCEEDED(hr)) {
                IShellItem* pItem = nullptr;
                hr = pFileSave->GetResult(&pItem);
                if (SUCCEEDED(hr)) {
                    PWSTR pszFilePath = nullptr;
                    hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
                    if (SUCCEEDED(hr)) {
                        int size_needed = WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, NULL, 0, NULL, NULL);
                        if (size_needed > 0) {
                            result.resize(size_needed - 1);
                            WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, &result[0], size_needed, NULL, NULL);
                        }
                        CoTaskMemFree(pszFilePath);
                    }
                    pItem->Release();
                }
            }
            pFileSave->Release();
        }
        if (needsCoUninit) CoUninitialize();
        return result.empty() ? std::nullopt : std::optional<std::string>(result);
#else
        (void)filterName; (void)filterSpec; (void)defaultExt;
        return std::nullopt;
#endif
    }

    static std::optional<std::string> PickFolder() {
#ifdef _WIN32
        std::string result = "";
        
        // Initialize COM
        HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return std::nullopt;
        bool needsCoUninit = (hr == S_OK || hr == S_FALSE);

        IFileOpenDialog* pFileOpen;

        // Create the FileOpenDialog object.
        hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, 
            IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));

        if (SUCCEEDED(hr)) {
            // Set options to pick folders.
            FILEOPENDIALOGOPTIONS options;
            hr = pFileOpen->GetOptions(&options);
            if (SUCCEEDED(hr)) {
                pFileOpen->SetOptions(options | FOS_PICKFOLDERS);
            }

            // Show the Open dialog box.
            hr = pFileOpen->Show(NULL);

            // Get the file name from the dialog box.
            if (SUCCEEDED(hr)) {
                IShellItem* pItem;
                hr = pFileOpen->GetResult(&pItem);
                if (SUCCEEDED(hr)) {
                    PWSTR pszFilePath;
                    hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);

                    if (SUCCEEDED(hr)) {
                        // Convert WCHAR to std::string
                        int size_needed = WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, NULL, 0, NULL, NULL);
                        if (size_needed > 0) {
                            result.resize(size_needed - 1);
                            WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, &result[0], size_needed, NULL, NULL);
                        }
                        CoTaskMemFree(pszFilePath);
                    }
                    pItem->Release();
                }
            }
            pFileOpen->Release();
        }

        if (needsCoUninit) CoUninitialize();

        if (!result.empty()) return result;
#endif
        return std::nullopt;
    }

    static std::vector<std::string> PickFiles() {
        std::vector<std::string> result;
#ifdef _WIN32
        // Initialize COM
        HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return result;
        bool needsCoUninit = (hr == S_OK || hr == S_FALSE);

        IFileOpenDialog* pFileOpen;

        // Create the FileOpenDialog object.
        hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, 
            IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));

        if (SUCCEEDED(hr)) {
            // Set options for multiple files
            FILEOPENDIALOGOPTIONS options;
            hr = pFileOpen->GetOptions(&options);
            if (SUCCEEDED(hr)) {
                pFileOpen->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST);
            }

            // Set filters
            COMDLG_FILTERSPEC fileTypes[] = {
                { L"Supported Assets", L"*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.wav;*.mp3;*.ogg;*.obj;*.fbx;*.gltf;*.glb;*.lua;*.cpp;*.h;*.exlvl" },
                { L"Images", L"*.png;*.jpg;*.jpeg;*.tga;*.bmp" },
                { L"Audio", L"*.wav;*.mp3;*.ogg" },
                { L"Models", L"*.obj;*.fbx;*.gltf;*.glb" },
                { L"Scripts", L"*.lua;*.cpp;*.h" },
                { L"All Files", L"*.*" }
            };
            pFileOpen->SetFileTypes(ARRAYSIZE(fileTypes), fileTypes);

            // Show the Open dialog box.
            hr = pFileOpen->Show(NULL);

            if (SUCCEEDED(hr)) {
                IShellItemArray* pItemArray;
                hr = pFileOpen->GetResults(&pItemArray);
                if (SUCCEEDED(hr)) {
                    DWORD count;
                    pItemArray->GetCount(&count);
                    for (DWORD i = 0; i < count; i++) {
                        IShellItem* pItem;
                        pItemArray->GetItemAt(i, &pItem);
                        PWSTR pszFilePath;
                        hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
                        if (SUCCEEDED(hr)) {
                            int size_needed = WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, NULL, 0, NULL, NULL);
                            if (size_needed > 0) {
                                std::string path;
                                path.resize(size_needed - 1);
                                WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, &path[0], size_needed, NULL, NULL);
                                result.push_back(path);
                            }
                            CoTaskMemFree(pszFilePath);
                        }
                        pItem->Release();
                    }
                    pItemArray->Release();
                }
            }
            pFileOpen->Release();
        }
        if (needsCoUninit) CoUninitialize();
#endif
        return result;
    }
};

}
