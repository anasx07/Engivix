@echo off
setlocal enabledelayedexpansion

:: Only kill EngivixEditor if it is currently running (to release file lock for linker)
tasklist /FI "IMAGENAME eq EngivixEditor.exe" 2>NUL | find /I /N "EngivixEditor.exe">NUL
if "!ERRORLEVEL!"=="0" (
    echo [Engivix] Closing running Editor instance...
    taskkill /F /IM EngivixEditor.exe >nul 2>&1
)

:: Reconfigure only if explicitly requested (--reconfigure or -r) or if build dir missing
if "%1"=="--reconfigure" (
    echo [Engivix] Reconfiguring CMake project...
    cmake -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
    if !ERRORLEVEL! neq 0 (
        echo [Engivix] CMake configuration failed!
        pause
        exit /b !ERRORLEVEL!
    )
)
if "%1"=="-r" (
    echo [Engivix] Reconfiguring CMake project...
    cmake -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
    if !ERRORLEVEL! neq 0 (
        echo [Engivix] CMake configuration failed!
        pause
        exit /b !ERRORLEVEL!
    )
)
if not exist "build\CMakeCache.txt" (
    echo [Engivix] Initializing CMake build directory...
    cmake -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
    if !ERRORLEVEL! neq 0 (
        echo [Engivix] CMake configuration failed!
        pause
        exit /b !ERRORLEVEL!
    )
)

:: Fast Incremental Build using all available CPU threads
echo [Engivix] Building EngivixEditor (Release Fast Incremental)...
cmake --build build --config Release --target EngivixEditor --parallel

if !ERRORLEVEL! neq 0 (
    echo [Engivix] Release build failed!
    pause
    exit /b !ERRORLEVEL!
)

echo [Engivix] Release Editor build succeeded!
