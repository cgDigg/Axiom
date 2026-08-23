@echo off
setlocal EnableExtensions
cd /d "%~dp0" || exit /b 1

set "BUILD_DIR=%CD%\build"
set "DIST_DIR=%CD%\dist"

where cmake.exe >nul 2>&1 || goto :cmake_missing

if /i "%~1"=="--check" (
    echo [SUCCESS] CMake build environment is ready.
    exit /b 0
)

call :remove_directory "%BUILD_DIR%" || goto :cleanup_failed
if exist "%DIST_DIR%\bin\mclang-symbol.exe" del /f /q "%DIST_DIR%\bin\mclang-symbol.exe" >nul 2>&1
if exist "%DIST_DIR%\bin\mclang-symbol.exe" goto :cleanup_failed
if exist "%DIST_DIR%\bin\mclbc-info.exe" del /f /q "%DIST_DIR%\bin\mclbc-info.exe" >nul 2>&1
if exist "%DIST_DIR%\bin\mclbc-info.exe" goto :cleanup_failed
if exist "%DIST_DIR%\bin\mclbc-disasm.exe" del /f /q "%DIST_DIR%\bin\mclbc-disasm.exe" >nul 2>&1
if exist "%DIST_DIR%\bin\mclbc-disasm.exe" goto :cleanup_failed

cmake -S "%CD%" -B "%BUILD_DIR%" -A x64 || goto :failed
cmake --build "%BUILD_DIR%" --config Release --parallel || goto :failed
ctest --test-dir "%BUILD_DIR%" -C Release --output-on-failure || goto :failed
cmake --install "%BUILD_DIR%" --config Release --prefix "%DIST_DIR%" || goto :failed

call :remove_directory "%BUILD_DIR%" || goto :cleanup_failed

echo [SUCCESS] Tools generated in "%DIST_DIR%\bin".
exit /b 0

:cmake_missing
echo [ERROR] cmake.exe was not found in PATH.
exit /b 1

:failed
echo [ERROR] Build failed. Build files were kept for diagnosis.
exit /b 1

:cleanup_failed
echo [ERROR] A previous build or distribution directory could not be cleaned.
exit /b 1

:remove_directory
set "REMOVE_TRIES=0"
:remove_retry
if not exist "%~1" exit /b 0
rmdir /s /q "%~1" >nul 2>&1
if not exist "%~1" exit /b 0
set /a REMOVE_TRIES+=1
if %REMOVE_TRIES% GEQ 3 exit /b 1
ping.exe 127.0.0.1 -n 2 >nul
goto :remove_retry
