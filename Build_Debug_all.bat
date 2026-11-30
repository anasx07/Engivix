@echo off
setlocal

echo [Engivix] Closing running instances if any...
tasklist /FI "IMAGENAME eq EngivixEditor.exe" 2>NUL | find /I /N "EngivixEditor.exe">NUL
if "%ERRORLEVEL%"=="0" taskkill /F /IM EngivixEditor.exe >nul 2>&1
tasklist /FI "IMAGENAME eq EngivixPlayer.exe" 2>NUL | find /I /N "EngivixPlayer.exe">NUL
if "%ERRORLEVEL%"=="0" taskkill /F /IM EngivixPlayer.exe >nul 2>&1

:: Reconfigure only if explicitly requested (--reconfigure or -r)
if "%1"=="--reconfigure" (
    echo [Engivix] Reconfiguring CMake project...
    cmake -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
)
if "%1"=="-r" (
    echo [Engivix] Reconfiguring CMake project...
    cmake -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
)

echo [Engivix] Building all targets (Fast Incremental)...
cmake --build build --config Debug --parallel
cmake --build build --config Debug --target EngivixTests --parallel

if %ERRORLEVEL% neq 0 (
    echo [Engivix] Build failed!
    pause
    exit /b %ERRORLEVEL%
)

echo [Engivix] Running Automated Tests...
cd build
ctest -C Debug --output-on-failure
cd ..

echo [Engivix] Build and Test sequence complete.
