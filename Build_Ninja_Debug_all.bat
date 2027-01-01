@echo off
setlocal enabledelayedexpansion

set "BUILD_DIR=build-ninja-debug"
set "BUILD_TYPE=Debug"

echo [Engivix] Closing running instances if any...
tasklist /FI "IMAGENAME eq EngivixEditor.exe" 2>NUL | find /I /N "EngivixEditor.exe">NUL
if "!ERRORLEVEL!"=="0" taskkill /F /IM EngivixEditor.exe >nul 2>&1
tasklist /FI "IMAGENAME eq EngivixPlayer.exe" 2>NUL | find /I /N "EngivixPlayer.exe">NUL
if "!ERRORLEVEL!"=="0" taskkill /F /IM EngivixPlayer.exe >nul 2>&1

:: Locate MSVC vcvars64.bat dynamically via vswhere
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if "!VCVARS!"=="" (
    if exist "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" (
        set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if "!VCVARS!"=="" (
    echo [Engivix] ERROR: Could not locate Visual Studio vcvars64.bat!
    pause
    exit /b 1
)

call "!VCVARS!" >nul
if !ERRORLEVEL! neq 0 (
    echo [Engivix] ERROR: Failed to initialize MSVC environment!
    pause
    exit /b !ERRORLEVEL!
)

set "DO_CONFIG=0"
if "%1"=="--reconfigure" set "DO_CONFIG=1"
if "%1"=="-r" set "DO_CONFIG=1"
if not exist "%BUILD_DIR%\build.ninja" set "DO_CONFIG=1"

if "!DO_CONFIG!"=="1" (
    echo [Engivix] Configuring Ninja %BUILD_TYPE% in %BUILD_DIR%...
    cmake -S . -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=%BUILD_TYPE% -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
    if !ERRORLEVEL! neq 0 (
        echo [Engivix] CMake Ninja configuration failed!
        pause
        exit /b !ERRORLEVEL!
    )
)

echo [Engivix] Building all targets (Ninja %BUILD_TYPE% Incremental)...
cmake --build "%BUILD_DIR%" -j 8
if !ERRORLEVEL! neq 0 (
    echo [Engivix] Ninja %BUILD_TYPE% build failed!
    pause
    exit /b !ERRORLEVEL!
)

echo [Engivix] Running Automated Tests...
ctest --test-dir "%BUILD_DIR%" --output-on-failure
if !ERRORLEVEL! neq 0 (
    echo [Engivix] Some tests failed!
    pause
    exit /b !ERRORLEVEL!
)

echo [Engivix] Ninja %BUILD_TYPE% Build and Test sequence complete!
