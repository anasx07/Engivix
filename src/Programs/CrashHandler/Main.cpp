#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <fstream>
#include <sstream>
#include <string>
#include <filesystem>
#include <shellapi.h>
#include <utility>

#pragma comment(lib, "comctl32.lib")

static std::string s_CrashData;
static HWND s_Edit = nullptr;
static std::wstring s_ReportFilePath;
static std::wstring s_CrashLogFolderPath;

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        SetWindowTextA(h, "Engivix Crash Reporter");
        HFONT titleFont = CreateFontA(18,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,ANSI_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,"Segoe UI");
        CreateWindowA("STATIC","Engivix Engine Crash Reporter",WS_CHILD|WS_VISIBLE|SS_CENTER,20,16,520,28,h,nullptr,nullptr,nullptr);
        SendMessage(GetDlgItem(h,0),WM_SETFONT,(WPARAM)titleFont,TRUE);

        CreateWindowA("STATIC","The application has crashed. Details are shown below.\nA full report has been saved for the development team.",WS_CHILD|WS_VISIBLE|SS_LEFT,20,52,520,36,h,nullptr,nullptr,nullptr);

        s_Edit = CreateWindowExA(WS_EX_CLIENTEDGE,"EDIT",s_CrashData.c_str(),WS_CHILD|WS_VISIBLE|WS_VSCROLL|WS_HSCROLL|ES_LEFT|ES_MULTILINE|ES_AUTOVSCROLL|ES_AUTOHSCROLL|ES_READONLY,20,100,520,240,h,nullptr,nullptr,nullptr);
        HFONT mono = CreateFontA(13,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,ANSI_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,FIXED_PITCH|FF_MODERN,"Consolas");
        SendMessage(s_Edit,WM_SETFONT,(WPARAM)mono,TRUE);

        CreateWindowA("BUTTON","Copy to Clipboard",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,20,354,140,32,h,(HMENU)101,nullptr,nullptr);
        CreateWindowA("BUTTON","Open Log Folder",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,170,354,140,32,h,(HMENU)103,nullptr,nullptr);
        CreateWindowA("BUTTON","Close",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,400,354,140,32,h,(HMENU)102,nullptr,nullptr);
        return 0;
    }
    case WM_COMMAND:
        switch(LOWORD(w)) {
        case 101: // Copy
            if(OpenClipboard(h)){EmptyClipboard();HGLOBAL g=GlobalAlloc(GMEM_MOVEABLE,s_CrashData.size()+1);
            if(g){memcpy(GlobalLock(g),s_CrashData.c_str(),s_CrashData.size()+1);GlobalUnlock(g);SetClipboardData(CF_TEXT,g);}
            CloseClipboard();MessageBoxA(h,"Crash details copied to clipboard.","Copied",MB_OK|MB_ICONINFORMATION);}break;
        case 102: PostQuitMessage(0); break;
        case 103: // Open folder
            if(!s_CrashLogFolderPath.empty())
                ShellExecuteW(h,L"open",s_CrashLogFolderPath.c_str(),nullptr,nullptr,SW_SHOW);
            break;
        }return 0;
    case WM_CLOSE: PostQuitMessage(0); return 0;
    }
    return DefWindowProc(h,m,w,l);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE, LPSTR, int) {
    std::wstring reportPath;
    int argc;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring arg = argv[i];
            if (arg == L"--crash-report" && i + 1 < argc) {
                std::wstring wpath = argv[i + 1];
                reportPath = std::move(wpath);
                break;
            }
        }
        LocalFree(argv);
    }

    if (reportPath.empty()) {
        MessageBoxA(NULL, 
            "Engivix Crash Reporter\n\n"
            "This tool is launched automatically by the Engivix Engine\n"
            "to assist with crash reporting and diagnostics.\n\n"
            "It is not intended to be run manually.",
            "Engivix Crash Reporter", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    s_ReportFilePath = reportPath;

    // Read crash data
    std::ifstream in(std::filesystem::path(reportPath), std::ios::binary);
    if (in.is_open()) {
        std::stringstream ss;
        ss << in.rdbuf();
        s_CrashData = ss.str();
        in.close();
        // Delete the temp file after reading
        DeleteFileW(reportPath.c_str());
    } else {
        s_CrashData = "Failed to read crash report file.";
    }

    wchar_t crashLogPath[MAX_PATH] = {};
    DWORD crashLogPathLength = GetFullPathNameW(L"EngivixCrashLog.txt", MAX_PATH, crashLogPath, nullptr);
    if (crashLogPathLength > 0 && crashLogPathLength < MAX_PATH)
        s_CrashLogFolderPath = std::filesystem::path(crashLogPath).parent_path().wstring();

    // Register window class
    WNDCLASSA wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.lpszClassName = "EngivixCrashReporter";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);

    HWND hwnd = CreateWindowA("EngivixCrashReporter","Engivix Crash Reporter",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_VISIBLE|WS_MINIMIZEBOX,
        CW_USEDEFAULT,CW_USEDEFAULT,580,440,NULL,NULL,hi,NULL);

    RECT rc; GetWindowRect(hwnd,&rc);
    int sw=GetSystemMetrics(SM_CXSCREEN),sh=GetSystemMetrics(SM_CYSCREEN);
    SetWindowPos(hwnd,NULL,(sw-(rc.right-rc.left))/2,(sh-(rc.bottom-rc.top))/2,0,0,SWP_NOSIZE);

    MSG msg;
    while(GetMessage(&msg,NULL,0,0)){TranslateMessage(&msg);DispatchMessage(&msg);}
    return 0;
}
#else
int main() { return 0; }
#endif
