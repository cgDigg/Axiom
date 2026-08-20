@echo off
setlocal EnableExtensions
cd /d "%~dp0" || exit /b 1

set "CPP_ROOT=%CD%"
set "BUILD_DIR=%CPP_ROOT%\build"
set "DIST_DIR=%CPP_ROOT%\dist"

where cmake.exe >nul 2>&1 || goto :cmake_missing
where py.exe >nul 2>&1 || goto :python_missing
py -m cython --version >nul 2>&1 || goto :cython_missing

if /i "%~1"=="--check" (
    echo [SUCCESS] CMake + Cython environment is ready.
    exit /b 0
)

if exist "%BUILD_DIR%" rmdir /s /q "%BUILD_DIR%"
if exist "%DIST_DIR%" rmdir /s /q "%DIST_DIR%"

echo [INFO] Configuring C++20 project...
cmake -S "%CPP_ROOT%" -B "%BUILD_DIR%" -A x64
if errorlevel 1 goto :configure_failed

echo [INFO] Generating C++ with Cython and compiling with CMake...
cmake --build "%BUILD_DIR%" --config Release --parallel
if errorlevel 1 goto :build_failed

mkdir "%DIST_DIR%" || goto :copy_failed
robocopy "%BUILD_DIR%\bin" "%DIST_DIR%" /E /R:2 /W:1 /NFL /NDL /NJH /NJS /NP
if errorlevel 8 goto :copy_failed

for /f "usebackq delims=" %%I in (`py -c "import sys; print(sys.base_prefix)"`) do set "PYTHON_HOME=%%I"
echo [INFO] Copying Python standard runtime...
robocopy "%PYTHON_HOME%\Lib" "%DIST_DIR%\Lib" /E /XD site-packages __pycache__ /XF *.pyc /R:2 /W:1 /NFL /NDL /NJH /NJS /NP
if errorlevel 8 goto :copy_failed
robocopy "%PYTHON_HOME%\DLLs" "%DIST_DIR%\DLLs" /E /XD __pycache__ /XF *.pyc /R:2 /W:1 /NFL /NDL /NJH /NJS /NP
if errorlevel 8 goto :copy_failed

echo [INFO] Cleaning CMake build artifacts...
rmdir /s /q "%BUILD_DIR%"
if exist "%BUILD_DIR%" goto :cleanup_failed

echo.
echo [SUCCESS] Native C++ release generated in:
echo           "%DIST_DIR%"
exit /b 0

:cmake_missing
echo [ERROR] cmake.exe was not found in PATH.
exit /b 1
:python_missing
echo [ERROR] py.exe was not found in PATH.
exit /b 1
:cython_missing
echo [ERROR] Cython is missing. Run: py -m pip install cython
exit /b 1
:configure_failed
echo [ERROR] CMake configuration failed. Build files were kept for diagnosis.
exit /b 1
:build_failed
echo [ERROR] Native C++ build failed. Build files were kept for diagnosis.
exit /b 1
:copy_failed
echo [ERROR] Failed to create the native distribution directory.
exit /b 1
:cleanup_failed
echo [ERROR] Build succeeded, but CMake artifacts could not be cleaned.
exit /b 1
