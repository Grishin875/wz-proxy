@echo off
setlocal


set REAL_ROOT=%~dp0..
subst Z: "%REAL_ROOT%" >nul 2>&1

set ROOT=Z:
set BUILD=%ROOT%\build\Release
set PORTABLE=%ROOT%\dist\WzProxy-portable
set ISCC=C:\Program Files (x86)\Inno Setup 6\ISCC.exe

echo ========================================
echo Building WzProxy distribution
echo ========================================

if not exist "%BUILD%\WzProxy.exe" (
    echo ERROR: WzProxy.exe not found in %BUILD%
    echo Build the project first!
    subst Z: /D >nul 2>&1
    pause
    exit /b 1
)


echo Step 1: Collecting dependencies...
call "%ROOT%\scripts\post_build.bat" "%BUILD%"


echo Step 2: Building portable folder...
if exist "%PORTABLE%" rmdir /S /Q "%PORTABLE%"
mkdir "%PORTABLE%"
xcopy /Y /E /I /Q "%BUILD%\*" "%PORTABLE%\" >nul
echo Portable ready: %PORTABLE%


echo Step 3: Building installer...
mkdir "%ROOT%\dist" 2>nul

if exist "%ISCC%" (
    subst Z: "%REAL_ROOT%" >nul 2>&1
    "%ISCC%" /DSrcDir=Z:\build\Release /DOutDir=Z:\dist Z:\installer\wzproxy.iss
    if %ERRORLEVEL%==0 (
        echo Installer ready: %ROOT%\dist\WzProxy-Setup.exe
    ) else (
        echo ERROR: Inno Setup failed
    )
) else (
    echo WARNING: ISCC.exe not found at %ISCC%
)

subst Z: /D >nul 2>&1

echo ========================================
echo Done!
echo   Portable : %PORTABLE%
echo   Installer: %ROOT%\dist\WzProxy-Setup.exe
echo ========================================
pause
endlocal
