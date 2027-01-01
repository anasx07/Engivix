@echo off
setlocal enabledelayedexpansion

echo ==========================================
echo  Engivix - Production Build Script (Release)
echo ==========================================

:: 1. Close running instances to prevent linker file locks
echo [Engivix] Closing running instances if any...
tasklist /FI "IMAGENAME eq EngivixEditor.exe" 2>NUL | find /I /N "EngivixEditor.exe">NUL
if "!ERRORLEVEL!"=="0" taskkill /F /IM EngivixEditor.exe >nul 2>&1
tasklist /FI "IMAGENAME eq EngivixPlayer.exe" 2>NUL | find /I /N "EngivixPlayer.exe">NUL
if "!ERRORLEVEL!"=="0" taskkill /F /IM EngivixPlayer.exe >nul 2>&1

:: 2. Reconfigure only if explicitly requested (--reconfigure or -r) or if build dir is missing
if "%1"=="--reconfigure" (
    echo [Engivix] Reconfiguring CMake project...
    cmake -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
    if !ERRORLEVEL! neq 0 (
        echo [Engivix] CMake configuration failed!
        exit /b !ERRORLEVEL!
    )
)
if "%1"=="-r" (
    echo [Engivix] Reconfiguring CMake project...
    cmake -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
    if !ERRORLEVEL! neq 0 (
        echo [Engivix] CMake configuration failed!
        exit /b !ERRORLEVEL!
    )
)
if not exist "build\CMakeCache.txt" (
    echo [Engivix] Initializing CMake build directory...
    cmake -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
    if !ERRORLEVEL! neq 0 (
        echo [Engivix] CMake configuration failed!
        exit /b !ERRORLEVEL!
    )
)

:: 3. Fast Incremental Build of all targets in Release configuration
echo.
echo [Engivix] Building all targets (Release Fast Incremental)...
cmake --build build --config Release --parallel

if !ERRORLEVEL! neq 0 (
    echo [Engivix] Release build failed!
    pause
    exit /b !ERRORLEVEL!
)

:: 4. Package Shaders into pak archive
echo.
echo [Engivix] Packaging Shaders to Pak archive...
set BIN_DIR=build\bin\Release
set TOOLS_DIR=build\tools\Release
set ASSETS_DIR=%BIN_DIR%\assets
set SHADERS_DIR=%ASSETS_DIR%\shaders

:: Ensure latest shaders from source exist in output directory
cmake -E copy_directory "Shaders" "%SHADERS_DIR%" >nul 2>&1

if exist "%TOOLS_DIR%\AssetPacker.exe" (
    "%TOOLS_DIR%\AssetPacker.exe" "%SHADERS_DIR%" "%ASSETS_DIR%\shaders.pak"
    if %ERRORLEVEL% neq 0 (
        echo [Engivix] Warning: Shader packaging failed, fallback loose shaders will be used.
    ) else (
        echo [Engivix] Successfully created %ASSETS_DIR%\shaders.pak
    )
) else (
    echo [Engivix] Note: AssetPacker not found; skipping shaders.pak creation.
)

echo.
echo ==========================================
echo [Engivix] Production Release Build Complete!
echo Executables located in: %BIN_DIR%
echo ==========================================
