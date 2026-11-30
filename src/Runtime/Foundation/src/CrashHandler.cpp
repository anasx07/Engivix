#include "Engivix/Core/CrashHandler.h"
#include "Engivix/Core/Log.h"
#include <exception>
#include <cstdio>
#include <cstring>

namespace Engivix {
    static CrashHandler::EmergencyCallback s_EmergencyCrashCallback = nullptr;

    void CrashHandler::SetEmergencyCrashCallback(EmergencyCallback callback) {
        s_EmergencyCrashCallback = callback;
    }

    static void TerminateHandler() {
        if (s_EmergencyCrashCallback) {
            try {
                s_EmergencyCrashCallback();
            } catch (...) {}
        }
        std::exception_ptr exptr = std::current_exception();
        char message[1024] = "std::terminate called due to an unhandled exception.";
        if (exptr) {
            try {
                std::rethrow_exception(exptr);
            } catch (const std::exception& e) {
                snprintf(message, sizeof(message), "Unhandled C++ Exception: %s", e.what());
            } catch (...) {
                std::snprintf(message, sizeof(message), "%s", "Unhandled C++ Exception: Unknown type");
            }
        }
        CrashHandler::TriggerCrash(message, __FILE__, __LINE__);
    }
}

#ifdef ENG_PLATFORM_WINDOWS
#include <windows.h>
#include <shellapi.h>
#include <dbghelp.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>

#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "comctl32.lib")

namespace Engivix {

    static const char* GetExceptionName(DWORD code) {
        switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:         return "Access Violation (0xC0000005)";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:     return "Array Bounds Exceeded";
        case EXCEPTION_BREAKPOINT:                return "Breakpoint";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:        return "Float Divide By Zero";
        case EXCEPTION_ILLEGAL_INSTRUCTION:       return "Illegal Instruction";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:        return "Integer Divide By Zero";
        case EXCEPTION_INT_OVERFLOW:              return "Integer Overflow";
        case EXCEPTION_PRIV_INSTRUCTION:          return "Privileged Instruction";
        case EXCEPTION_STACK_OVERFLOW:            return "Stack Overflow";
        case EXCEPTION_IN_PAGE_ERROR:             return "In Page Error";
        default:                                  return "Unknown Exception";
        }
    }

    static LONG s_CrashInProgress = 0;
    static thread_local char s_FatalMessage[1024] = {};
    static thread_local char s_FatalFile[MAX_PATH] = {};
    static thread_local int s_FatalLine = 0;
    static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ei);

    [[noreturn]] static void RaiseFatalAccessViolation() {
        ULONG_PTR args[2] = {};
        args[0] = 0; // Read
        args[1] = 0; // Address
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 2, args);
        ExitProcess(1);
    }

    [[noreturn]] static void RaiseFatalAccessViolationWithFilter() {
        __try {
            RaiseFatalAccessViolation();
        } __except(CrashFilter(GetExceptionInformation())) {
            ExitProcess(1);
        }
        ExitProcess(1);
    }

    static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ei) {
        if (InterlockedCompareExchange(&s_CrashInProgress, 1, 0) != 0) {
            // Another thread is already capturing the crash report & waiting on ExCrashHandler;
            // sleep indefinitely so we don't clobber the report file or spawn duplicate dialogs.
            Sleep(INFINITE);
            return EXCEPTION_EXECUTE_HANDLER;
        }

        if (s_EmergencyCrashCallback) {
            __try {
                s_EmergencyCrashCallback();
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }

        char reportBuffer[8192];
        int offset = 0;
        int remaining = sizeof(reportBuffer);

        #define WRITE_REPORT(...) do { \
            int written = snprintf(reportBuffer + offset, remaining, __VA_ARGS__); \
            if (written > 0) { \
                if (written >= remaining) { \
                    offset += remaining - 1; \
                    remaining = 1; \
                } else { \
                    offset += written; \
                    remaining -= written; \
                } \
            } \
        } while(0)

        DWORD code = ei->ExceptionRecord->ExceptionCode;
        void* addr = ei->ExceptionRecord->ExceptionAddress;

        const char* name = GetExceptionName(code);
        if (strcmp(name, "Unknown Exception") == 0) {
            WRITE_REPORT("Exception: Unknown Exception (0x%08lX)\n", code);
        } else {
            WRITE_REPORT("Exception: %s\n", name);
        }

        if (s_FatalMessage[0]) {
            WRITE_REPORT("Fatal Error: %s\n", s_FatalMessage);
            WRITE_REPORT("Source:     %s:%d\n\n", s_FatalFile, s_FatalLine);
        }

        WRITE_REPORT("Address:    0x%p\n\n", addr);
        WRITE_REPORT("Stack Trace:\n");
        for (int i = 0; i < 60; ++i) {
            WRITE_REPORT("-");
        }
        WRITE_REPORT("\n");

        HANDLE p = GetCurrentProcess();
        HANDLE t = GetCurrentThread();

        CONTEXT ctx = {};
        if (ei && ei->ContextRecord) {
            ctx = *ei->ContextRecord;
            // If RIP jumped to null (e.g. null function pointer call), pop return address from [RSP] so StackWalk64 can unwind caller frames
            if (ctx.Rip == 0 && ctx.Rsp != 0) {
                __try {
                    DWORD64 retAddr = *reinterpret_cast<DWORD64*>(ctx.Rsp);
                    if (retAddr != 0) {
                        ctx.Rip = retAddr;
                        ctx.Rsp += sizeof(DWORD64);
                    }
                } __except (EXCEPTION_EXECUTE_HANDLER) {}
            }
        } else {
            RtlCaptureContext(&ctx);
        }

        STACKFRAME64 frame = {};
        frame.AddrPC.Offset = ctx.Rip;
        frame.AddrPC.Mode = AddrModeFlat;
        frame.AddrFrame.Offset = ctx.Rbp;
        frame.AddrFrame.Mode = AddrModeFlat;
        frame.AddrStack.Offset = ctx.Rsp;
        frame.AddrStack.Mode = AddrModeFlat;

        static char sb[sizeof(SYMBOL_INFO) + MAX_SYM_NAME];
        auto* sym = (SYMBOL_INFO*)sb;
        memset(sb, 0, sizeof(sb));
        sym->MaxNameLen = MAX_SYM_NAME;
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);

        IMAGEHLP_LINE64 line = { sizeof(IMAGEHLP_LINE64) };

        for (int i = 0; i < 64; i++) {
            if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, p, t, &frame, &ctx, NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL)) {
                break;
            }
            DWORD64 a = frame.AddrPC.Offset;
            if (a == 0) break;
            DWORD dispLine = 0; DWORD64 dispSym = 0;
            WRITE_REPORT("  [%d] ", i);
            if (SymFromAddr(p, a, &dispSym, sym))
                WRITE_REPORT("%s", sym->Name);
            else
                WRITE_REPORT("???");
            WRITE_REPORT("  0x%I64x", a);
            if (SymGetLineFromAddr64(p, a, &dispLine, &line))
                WRITE_REPORT("  %s:%lu", line.FileName, line.LineNumber);
            WRITE_REPORT("\n");
        }

        WRITE_REPORT("\n");
        for (int i = 0; i < 60; ++i) {
            WRITE_REPORT("-");
        }
        WRITE_REPORT("\n");
        WRITE_REPORT("Crash log saved to: EngivixCrashLog.txt\n");

        #undef WRITE_REPORT

        // Save full report to persistent log (using raw Win32 APIs to avoid heap)
        HANDLE hLog = CreateFileA("EngivixCrashLog.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hLog != INVALID_HANDLE_VALUE) {
            DWORD bytesWritten = 0;
            WriteFile(hLog, reportBuffer, (DWORD)strlen(reportBuffer), &bytesWritten, NULL);
            CloseHandle(hLog);
        }

        // Write crash data to temp file for external handler
        char tempPath[MAX_PATH];
        GetTempPathA(MAX_PATH, tempPath);
        char crashFile[MAX_PATH];
        snprintf(crashFile, sizeof(crashFile), "%sEngivix_CrashReport.txt", tempPath);

        HANDLE hReport = CreateFileA(crashFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hReport != INVALID_HANDLE_VALUE) {
            DWORD bytesWritten = 0;
            WriteFile(hReport, reportBuffer, (DWORD)strlen(reportBuffer), &bytesWritten, NULL);
            CloseHandle(hReport);
        }

        // Find ExCrashHandler.exe in the same directory as the executable
        char exePath[MAX_PATH];
        GetModuleFileNameA(NULL, exePath, MAX_PATH);

        char handlerPath[MAX_PATH];
        memcpy(handlerPath, exePath, MAX_PATH);
        char* lastSlash = strrchr(handlerPath, '\\');
        if (!lastSlash) lastSlash = strrchr(handlerPath, '/');
        if (lastSlash) {
            size_t remaining = sizeof(handlerPath) - (lastSlash + 1 - handlerPath);
            strncpy_s(lastSlash + 1, remaining, "ExCrashHandler.exe", _TRUNCATE);
        } else {
            strncpy_s(handlerPath, sizeof(handlerPath), "ExCrashHandler.exe", _TRUNCATE);
        }

        // Launch external crash handler
        char cmdLine[MAX_PATH + 64];
        snprintf(cmdLine, sizeof(cmdLine), "--crash-report \"%s\"", crashFile);

        SHELLEXECUTEINFOA sei = { sizeof(sei) };
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = "open";
        sei.lpFile = handlerPath;
        sei.lpParameters = cmdLine;
        sei.nShow = SW_SHOWNORMAL;

        if (ShellExecuteExA(&sei) && sei.hProcess) {
            // Wait for crash handler to close before terminating
            WaitForSingleObject(sei.hProcess, INFINITE);
            CloseHandle(sei.hProcess);
        } else {
            // Fallback: show raw message box if handler not found
            MessageBoxA(NULL, reportBuffer,
                "Engivix Engine - Fatal Error", MB_ICONERROR | MB_OK);
        }

        return EXCEPTION_EXECUTE_HANDLER;
    }

    void CrashHandler::Init() {
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
        char exeDir[MAX_PATH] = {};
        if (GetModuleFileNameA(NULL, exeDir, MAX_PATH) > 0) {
            if (char* slash = strrchr(exeDir, '\\')) *slash = '\0';
        }
        SymInitialize(GetCurrentProcess(), exeDir[0] ? exeDir : NULL, TRUE);
        SetUnhandledExceptionFilter(CrashFilter);
        std::set_terminate(TerminateHandler);
        ENG_CORE_INFO("CrashHandler: Initialized with custom crash reporter GUI.");
    }

    void CrashHandler::Shutdown() {
        SymCleanup(GetCurrentProcess());
    }

    [[noreturn]] void CrashHandler::TriggerCrash(const char* message, const char* file, int line) {
        strncpy_s(s_FatalMessage, sizeof(s_FatalMessage), message ? message : "Fatal error", _TRUNCATE);
        strncpy_s(s_FatalFile, sizeof(s_FatalFile), file ? file : "<unknown>", _TRUNCATE);
        s_FatalLine = line;
        ENG_CORE_FATAL("[FATAL ERROR] {} ({}:{})", message, file, line);
        RaiseFatalAccessViolationWithFilter();
    }
}

#else

namespace Engivix {
    void CrashHandler::Init() {
        std::set_terminate(TerminateHandler);
        ENG_CORE_WARN("CrashHandler: Custom reporter not supported on this platform.");
    }
    void CrashHandler::Shutdown() {
    }
    [[noreturn]] void CrashHandler::TriggerCrash(const char* message, const char* file, int line) {
        if (s_EmergencyCrashCallback) {
            try {
                s_EmergencyCrashCallback();
            } catch (...) {}
        }
        ENG_CORE_FATAL("[FATAL ERROR] {} ({}:{})", message, file, line);
        std::abort();
    }
}

#endif
