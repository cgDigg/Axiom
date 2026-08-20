@echo off
setlocal EnableExtensions

rem Build a WiX Toolset v3 MSI from build.json.
cd /d "%~dp0" || exit /b 1

set "EXE_ROOT=%CD%"
set "INSTALLER_DIR=%EXE_ROOT%\installer"
set "WXS_FILE=%INSTALLER_DIR%\Product.wxs"
set "WIXOBJ_FILE=%INSTALLER_DIR%\Product.wixobj"
set "MSI_FILE=%INSTALLER_DIR%\lang.msi"

if /i "%~1"=="--full" (
    echo [INFO] Building application files first...
    call "%EXE_ROOT%\build.bat"
    if errorlevel 1 goto :application_failed
)

call :find_python
if errorlevel 1 goto :python_missing

call :find_wix
if errorlevel 1 goto :wix_missing
if not exist "%WIXUI_DLL%" goto :wix_ui_missing

if not exist "%EXE_ROOT%\dist" (
    echo [ERROR] Release directory is missing: "%EXE_ROOT%\dist"
    echo [HINT]  Run build_msi.bat --full, or run build.bat first.
    exit /b 1
)

if not exist "%INSTALLER_DIR%" mkdir "%INSTALLER_DIR%"
if errorlevel 1 (
    echo [ERROR] Cannot create installer directory: "%INSTALLER_DIR%"
    exit /b 1
)

echo [INFO] Generating WiX v3 source...
%PYTHON_CMD% "%EXE_ROOT%\generate_wix.py" "%EXE_ROOT%\build.json" -o "%WXS_FILE%"
if errorlevel 1 goto :generate_failed

echo [INFO] Compiling Product.wxs with candle.exe...
"%CANDLE_EXE%" -nologo -arch x64 -ext "%WIXUI_DLL%" -out "%WIXOBJ_FILE%" "%WXS_FILE%"
if errorlevel 1 goto :candle_failed

echo [INFO] Linking lang.msi with light.exe...
"%LIGHT_EXE%" -nologo -ext "%WIXUI_DLL%" -cultures:en-us -out "%MSI_FILE%" "%WIXOBJ_FILE%"
if errorlevel 1 goto :light_failed

echo.
echo [SUCCESS] MSI generated successfully:
echo           "%MSI_FILE%"
exit /b 0


:find_python
where py >nul 2>&1
if not errorlevel 1 (
    set "PYTHON_CMD=py"
    exit /b 0
)
where python >nul 2>&1
if not errorlevel 1 (
    set "PYTHON_CMD=python"
    exit /b 0
)
exit /b 1


:find_wix
if defined WIX if exist "%WIX%\bin\candle.exe" if exist "%WIX%\bin\light.exe" (
    set "CANDLE_EXE=%WIX%\bin\candle.exe"
    set "LIGHT_EXE=%WIX%\bin\light.exe"
    set "WIXUI_DLL=%WIX%\bin\WixUIExtension.dll"
    exit /b 0
)

for %%V in (3.14 3.11 3.10) do (
    if exist "%ProgramFiles(x86)%\WiX Toolset v%%V\bin\candle.exe" if exist "%ProgramFiles(x86)%\WiX Toolset v%%V\bin\light.exe" (
        set "CANDLE_EXE=%ProgramFiles(x86)%\WiX Toolset v%%V\bin\candle.exe"
        set "LIGHT_EXE=%ProgramFiles(x86)%\WiX Toolset v%%V\bin\light.exe"
        set "WIXUI_DLL=%ProgramFiles(x86)%\WiX Toolset v%%V\bin\WixUIExtension.dll"
        exit /b 0
    )
)

where candle.exe >nul 2>&1
if errorlevel 1 exit /b 1
for /f "delims=" %%I in ('where candle.exe') do if not defined CANDLE_EXE set "CANDLE_EXE=%%I"
for %%I in ("%CANDLE_EXE%") do set "LIGHT_EXE=%%~dpIlight.exe"
for %%I in ("%CANDLE_EXE%") do set "WIXUI_DLL=%%~dpIWixUIExtension.dll"
if not exist "%LIGHT_EXE%" exit /b 1
exit /b 0


:python_missing
echo [ERROR] Python launcher or python.exe was not found in PATH.
exit /b 1

:wix_missing
echo [ERROR] WiX Toolset v3 candle.exe and light.exe were not found.
echo [HINT]  Install WiX Toolset v3, or set WIX to its installation directory.
echo [HINT]  Example: set "WIX=C:\Program Files (x86)\WiX Toolset v3.14"
exit /b 1

:wix_ui_missing
echo [ERROR] WixUIExtension.dll was not found beside candle.exe:
echo         "%WIXUI_DLL%"
echo [HINT]  The current WiX v3 installation is incomplete. Install the full WiX Toolset v3 package.
exit /b 1

:application_failed
echo [ERROR] Application build failed; MSI generation was cancelled.
exit /b 1

:generate_failed
echo [ERROR] WiX source generation failed.
exit /b 1

:candle_failed
echo [ERROR] candle.exe failed to compile the WiX source.
exit /b 1

:light_failed
echo [ERROR] light.exe failed to link the MSI package.
exit /b 1
