@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0" || exit /b 1

rem Hybrid backend: Cython modules inside Nuitka standalone distributions.
set "EXE_ROOT=%CD%"
set "BUILD_ROOT=%EXE_ROOT%\build\hybrid"
set "DIST_ROOT=%EXE_ROOT%\dist"
set "NUITKA_CACHE_DIR=%EXE_ROOT%\.nuitka-cache"

call :find_python || goto :python_missing
%PYTHON_CMD% -m cython --version >nul 2>&1 || goto :cython_missing
%PYTHON_CMD% -m nuitka --help >nul 2>&1 || goto :nuitka_missing
call :find_msvc || goto :msvc_missing
for /f "usebackq delims=" %%I in (`%PYTHON_CMD% -c "import sysconfig; print(sysconfig.get_path('include'))"`) do set "PY_INCLUDE=%%I"
for /f "usebackq delims=" %%I in (`%PYTHON_CMD% -c "import sysconfig; print(sysconfig.get_config_var('installed_base') + r'\libs')"`) do set "PY_LIB_DIR=%%I"
for /f "usebackq delims=" %%I in (`%PYTHON_CMD% -c "import sys; print(f'python{sys.version_info.major}{sys.version_info.minor}.lib')"`) do set "PY_LIB_NAME=%%I"
if not exist "%PY_INCLUDE%\Python.h" goto :python_devel_missing
if not exist "%PY_LIB_DIR%\%PY_LIB_NAME%" goto :python_devel_missing

if /i "%~1"=="--check" (
    echo [SUCCESS] Nuitka + Cython build environment is ready.
    exit /b 0
)

if exist "%BUILD_ROOT%" rmdir /s /q "%BUILD_ROOT%"
if exist "%DIST_ROOT%" rmdir /s /q "%DIST_ROOT%"
mkdir "%BUILD_ROOT%" || goto :prepare_failed
mkdir "%DIST_ROOT%" || goto :prepare_failed
if not exist "%NUITKA_CACHE_DIR%" mkdir "%NUITKA_CACHE_DIR%"

call :build_component "compiler" "compiler.py" "langcl.exe" "lang.py" || goto :failed
call :build_component "runner" "runner.py" "lang.exe" "lang.py" || goto :failed
call :build_component "cpplang" "mclang.py" "langc.exe" "lang.py" "compiler.py" || goto :failed
copy /y "%EXE_ROOT%\cpplang\header.zip" "%DIST_ROOT%\header.zip" >nul || goto :failed

echo [INFO] Cleaning hybrid build artifacts...
rmdir /s /q "%BUILD_ROOT%"
if exist "%BUILD_ROOT%" goto :cleanup_failed
rmdir "%EXE_ROOT%\build" >nul 2>&1
for %%E in (obj lib exp) do del /q "%EXE_ROOT%\*.%%E" >nul 2>&1
if exist "%EXE_ROOT%\dist-cython" rmdir /s /q "%EXE_ROOT%\dist-cython"

echo.
echo [SUCCESS] Nuitka + Cython standalone release generated in:
echo           "%DIST_ROOT%"
exit /b 0

:build_component
setlocal
set "PART=%~1"
set "ENTRY=%~2"
set "EXE_NAME=%~3"
set "MODULE1=%~4"
set "MODULE2=%~5"
set "STAGE=%BUILD_ROOT%\%~1\stage"
set "OUTPUT=%BUILD_ROOT%\%~1\nuitka"
mkdir "!STAGE!"
if errorlevel 1 (endlocal & exit /b 1)
mkdir "!OUTPUT!"
if errorlevel 1 (endlocal & exit /b 1)
echo.
echo [INFO] Cythonizing modules for !PART!...
call :cython_module "!PART!" "!MODULE1!" "!STAGE!"
if errorlevel 1 (endlocal & exit /b 1)
if defined MODULE2 call :cython_module "!PART!" "!MODULE2!" "!STAGE!"
if errorlevel 1 (endlocal & exit /b 1)
copy /y "%EXE_ROOT%\!PART!\!ENTRY!" "!STAGE!\!ENTRY!" >nul
if errorlevel 1 (endlocal & exit /b 1)

echo [INFO] Packaging !EXE_NAME! with Nuitka standalone...
pushd "!STAGE!"
if errorlevel 1 (endlocal & exit /b 1)
%PYTHON_CMD% -m nuitka "!ENTRY!" --standalone --assume-yes-for-downloads --output-dir="!OUTPUT!" --output-filename="!EXE_NAME!"
if errorlevel 1 (popd & endlocal & exit /b 1)
popd
set "BUILT_DIST=!OUTPUT!\!ENTRY:.py=.dist!"
if not exist "!BUILT_DIST!\!EXE_NAME!" (endlocal & exit /b 1)
robocopy "!BUILT_DIST!" "%DIST_ROOT%" /E /XC /XN /XO /R:2 /W:1 /NFL /NDL /NJH /NJS /NP
if errorlevel 8 (endlocal & exit /b 1)
echo [OK] !EXE_NAME!
endlocal & exit /b 0

:cython_module
setlocal
set "C_FILE=%BUILD_ROOT%\%~1\%~n2.c"
set "PYD_FILE=%~3\%~n2.pyd"
%PYTHON_CMD% -m cython -3 -o "%C_FILE%" "%EXE_ROOT%\%~1\%~2"
if errorlevel 1 (endlocal & exit /b 1)
cl /nologo /O2 /MD /LD /I"%PY_INCLUDE%" /Fo"%BUILD_ROOT%\%~1\%~n2.obj" "%C_FILE%" /link /LIBPATH:"%PY_LIB_DIR%" "%PY_LIB_NAME%" /IMPLIB:"%BUILD_ROOT%\%~1\%~n2.lib" /OUT:"%PYD_FILE%"
if errorlevel 1 (endlocal & exit /b 1)
endlocal & exit /b 0

:find_python
where py >nul 2>&1 && set "PYTHON_CMD=py" && exit /b 0
where python >nul 2>&1 && set "PYTHON_CMD=python" && exit /b 0
exit /b 1

:find_msvc
where cl.exe >nul 2>&1 && exit /b 0
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" exit /b 1
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_ROOT=%%I"
if not defined VS_ROOT exit /b 1
call "%VS_ROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
where cl.exe >nul 2>&1
exit /b %ERRORLEVEL%

:python_missing
echo [ERROR] Python was not found in PATH.
exit /b 1
:cython_missing
echo [ERROR] Cython is missing. Run: py -m pip install cython
exit /b 1
:nuitka_missing
echo [ERROR] Nuitka is missing. Run: py -m pip install nuitka
exit /b 1
:msvc_missing
echo [ERROR] MSVC C/C++ build tools were not found.
exit /b 1
:python_devel_missing
echo [ERROR] Python headers or import library are missing.
exit /b 1
:prepare_failed
echo [ERROR] Failed to prepare hybrid build directories.
exit /b 1
:cleanup_failed
echo [ERROR] Build succeeded, but hybrid artifacts could not be cleaned:
echo         "%BUILD_ROOT%"
exit /b 1
:failed
echo [ERROR] Nuitka + Cython build failed.
exit /b 1
