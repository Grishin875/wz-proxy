@echo off
setlocal

set BUILD_DIR=%~1
if "%BUILD_DIR%"=="" set BUILD_DIR=%~dp0..\build\Release

set EXE=%BUILD_DIR%\WzProxy.exe
set VCPKG=C:\vcpkg\installed\x64-windows
set WINDEPLOYQT=%VCPKG%\tools\Qt6\bin\windeployqt.exe

echo ========================================
echo Post-Build: Copying dependencies
echo BUILD_DIR=%BUILD_DIR%
echo ========================================

if not exist "%EXE%" (
    echo ERROR: %EXE% not found
    exit /b 1
)


if exist "%WINDEPLOYQT%" (
    echo Running windeployqt...
    "%WINDEPLOYQT%" --release --no-translations --no-system-d3d-compiler --no-opengl-sw "%EXE%"
) else (
    echo WARNING: windeployqt not found at %WINDEPLOYQT%
)


echo Copying Qt plugins...
for %%P in (platforms styles tls imageformats) do (
    if exist "%VCPKG%\Qt6\plugins\%%P" (
        mkdir "%BUILD_DIR%\%%P" 2>nul
        xcopy /Y /I /Q "%VCPKG%\Qt6\plugins\%%P\*.dll" "%BUILD_DIR%\%%P\" >nul 2>&1
    )
)


echo Copying vcpkg DLLs...
for %%F in ("%VCPKG%\bin\*.dll") do (
    if not exist "%BUILD_DIR%\%%~nxF" (
        copy /Y "%%F" "%BUILD_DIR%\" >nul 2>&1
    )
)


echo Copying VC Runtime...
for %%F in (msvcp140.dll msvcp140_1.dll msvcp140_2.dll vcruntime140.dll vcruntime140_1.dll) do (
    if exist "C:\Windows\System32\%%F" (
        copy /Y "C:\Windows\System32\%%F" "%BUILD_DIR%\" >nul 2>&1
    )
)


(
echo WzProxy - Telegram WebSocket Proxy
echo ===================================
echo Portable version for Windows
echo.
echo How to use:
echo 1. Run WzProxy.exe
echo 2. In Telegram Desktop: Settings - Advanced - Connection type
echo    - Use custom proxy - SOCKS5 - 127.0.0.1:1080
echo.
echo Config and logs: %%APPDATA%%\WzProxy
) > "%BUILD_DIR%\README.txt"

echo ========================================
echo Post-Build Complete!
echo ========================================
endlocal
