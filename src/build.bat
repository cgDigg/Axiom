@echo off
setlocal EnableExtensions
cd /d "%~dp0" || exit /b 1
set "BUILD_DIR=%CD%\build"
set "DIST_DIR=%CD%\dist"
set "BUILD_JOBS=%CMAKE_BUILD_PARALLEL_LEVEL%"
if not defined BUILD_JOBS set "BUILD_JOBS=%NUMBER_OF_PROCESSORS%"
if not defined BUILD_JOBS set "BUILD_JOBS=1"
where cmake.exe >nul 2>&1 || goto :cmake_missing
if /i "%~1"=="--check" (
    echo [SUCCESS] Native C++20 build environment is ready.
    exit /b 0
)
if exist "%BUILD_DIR%" rmdir /s /q "%BUILD_DIR%"
if exist "%DIST_DIR%" (
    del /f /q "%DIST_DIR%\*" >nul 2>&1
    for /d %%D in ("%DIST_DIR%\*") do rmdir /s /q "%%D"
)
if exist "%BUILD_DIR%" goto :stale_build
for /f %%I in ('dir /b "%DIST_DIR%" 2^>nul') do goto :stale_dist
cmake -S "%CD%" -B "%BUILD_DIR%" -A x64 || goto :failed
cmake --build "%BUILD_DIR%" --config Release --parallel "%BUILD_JOBS%" || goto :failed
ctest --test-dir "%BUILD_DIR%" -C Release --output-on-failure || goto :failed
cmake --install "%BUILD_DIR%" --config Release --prefix "%DIST_DIR%" || goto :failed
rmdir /s /q "%BUILD_DIR%"
if exist "%BUILD_DIR%" goto :cleanup_failed
xcopy std\* dist\bin\std\ /E /I /Y
cd dist\bin
axiomc std/io.ax --library
axiomc std/string.ax --library
axiomc std/system.ax --library
axiomec std/math.ax --library
echo [SUCCESS] Pure C++ release generated in "%DIST_DIR%".
exit /b 0
:cmake_missing
echo [ERROR] cmake.exe was not found in PATH.
exit /b 1
:failed
echo [ERROR] Native build failed. Build files were kept for diagnosis.
exit /b 1
:stale_build
echo [ERROR] Previous CMake build directory is still in use: "%BUILD_DIR%"
exit /b 1
:stale_dist
echo [ERROR] Previous distribution files are still in use: "%DIST_DIR%"
exit /b 1
:cleanup_failed
echo [ERROR] Build succeeded, but build artifacts could not be cleaned.
exit /b 1


