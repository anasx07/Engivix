@echo off
setlocal enabledelayedexpansion

REM ===========================================================================
REM  Engivix - 1-Click Standalone Release ZIP Builder (GitHub Releases ready)
REM  Packages build-ninja\bin into dist\Engivix-Release-Win64.zip
REM  - Excludes dev/test junk (Tests EXEs, logs, crash logs, Saved, cache, DDC)
REM  - Bundles DXC (dxcompiler.dll + dxil.dll) if VulkanSDK is installed
REM  - Bundles app-local VC++ 2022 runtime DLLs if Visual Studio is installed
REM ===========================================================================

set "REPO_ROOT=%~dp0.."
set "SRC_BIN=%REPO_ROOT%\build-ninja\bin"
set "DIST_ROOT=%REPO_ROOT%\dist"
set "STAGE_DIR=%DIST_ROOT%\Engivix-Release-Win64"
set "ZIP_PATH=%DIST_ROOT%\Engivix-Release-Win64.zip"

if not exist "%SRC_BIN%\EngivixEditor.exe" (
    echo [ERROR] "%SRC_BIN%\EngivixEditor.exe" not found!
    echo         Build Release first using Build_Ninja_Release_Editor.bat
    exit /b 1
)

echo [1/5] Preparing staging directory: %STAGE_DIR%
if exist "%STAGE_DIR%" rmdir /s /q "%STAGE_DIR%"
if exist "%ZIP_PATH%" del /f /q "%ZIP_PATH%"
mkdir "%STAGE_DIR%"

echo [2/5] Copying core executables and DLLs (excluding tests/logs/dev files)...
for %%F in (
    "Engivix.exe"
    "EngivixEditor.exe"
    "EngivixPlayer.exe"
    "EngivixProjectTool.exe"
    "ExCrashHandler.exe"
    "Engine.dll"
    "Engivix.Foundation.dll"
    "Engivix.Platform.dll"
    "Engivix.VFS.dll"
    "Engivix.Physics2D.dll"
    "Engivix.Physics3D.dll"
    "Engivix.Renderer.dll"
    "EngivixUI_Core.dll"
    "EngivixUI_Editor.dll"
    "EngivixEditorCore.dll"
    "EngivixEditorSupport.dll"
    "python3.dll"
    "python312.dll"
) do (
    if exist "%SRC_BIN%\%%~F" (
        copy /y "%SRC_BIN%\%%~F" "%STAGE_DIR%\" >nul
    ) else (
        echo [WARN] Missing optional file: %%~F
    )
)

echo [3/5] Copying runtime assets (EngineContent, Resources, Fonts, UIIcons, assets)...
for %%D in ("EngineContent" "Resources" "Fonts" "UIIcons" "assets") do (
    if exist "%SRC_BIN%\%%~D" (
        robocopy "%SRC_BIN%\%%~D" "%STAGE_DIR%\%%~D" /E /NFL /NDL /NJH /NJS /NC /NS /NP >nul
    )
)

echo [4/5] Bundling DXC (SM 6.x) and app-local VC++ runtime DLLs...
if defined VULKAN_SDK (
    if exist "%VULKAN_SDK%\Bin\dxcompiler.dll" copy /y "%VULKAN_SDK%\Bin\dxcompiler.dll" "%STAGE_DIR%\" >nul
    if exist "%VULKAN_SDK%\Bin\dxil.dll" copy /y "%VULKAN_SDK%\Bin\dxil.dll" "%STAGE_DIR%\" >nul
) else (
    for /d %%V in ("C:\VulkanSDK\*") do (
        if exist "%%~V\Bin\dxcompiler.dll" copy /y "%%~V\Bin\dxcompiler.dll" "%STAGE_DIR%\" >nul
        if exist "%%~V\Bin\dxil.dll" copy /y "%%~V\Bin\dxil.dll" "%STAGE_DIR%\" >nul
    )
)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -property installationPath`) do (
        set "VS_PATH=%%I"
    )
    if defined VS_PATH (
        for /f "delims=" %%R in ('dir /b /s "!VS_PATH!\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT\vcruntime140.dll" 2^>nul') do (
            set "CRT_DIR=%%~dpR"
        )
        if defined CRT_DIR (
            for %%C in ("vcruntime140.dll" "vcruntime140_1.dll" "msvcp140.dll" "msvcp140_1.dll" "concrt140.dll") do (
                if exist "!CRT_DIR!%%~C" copy /y "!CRT_DIR!%%~C" "%STAGE_DIR%\" >nul
            )
        )
    )
)

if exist "%REPO_ROOT%\README.md" copy /y "%REPO_ROOT%\README.md" "%STAGE_DIR%\" >nul

echo [5/5] Creating ZIP archive: %ZIP_PATH%
powershell -NoProfile -Command "Compress-Archive -Path '%STAGE_DIR%\*' -DestinationPath '%ZIP_PATH%' -CompressionLevel Optimal -Force"
if errorlevel 1 (
    echo [ERROR] Compress-Archive failed!
    exit /b 1
)

for %%Z in ("%ZIP_PATH%") do set "ZIP_BYTES=%%~zZ"
set /a ZIP_MB=%ZIP_BYTES% / 1048576
echo.
echo [SUCCESS] Created: %ZIP_PATH% (~%ZIP_MB% MB)
echo           Ready for GitHub Releases!
endlocal
exit /b 0
