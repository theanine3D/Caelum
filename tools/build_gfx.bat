@echo off
rem build_gfx.bat - build caelum\build_aurora\extra\pso_gfx.dll (the render window, PSO_GFX).
rem Aurora (aurora-source, with our 6 patched files - see make_pso_backup.py AURORA_PATCHED) is built
rem with MSVC; caelum\gfx is added to it through the AURORA_EXTRA_DIR CMake hook.
rem   tools\build_gfx.bat            configure (first time) + build pso_gfx
rem   tools\build_gfx.bat <target>   another target
rem   tools\build_gfx.bat pso_gfx ON  also set PSO_ENABLE_DEBUG (ON = developer features, OFF = public release); it stays set
rem Close every game window first: a loaded pso_gfx.dll cannot be overwritten.
setlocal
set ROOT=%~dp0..
rem Visual Studio: %CAELUM_VS% if set, else the newest install vswhere finds
set VS=%CAELUM_VS%
if "%VS%"=="" for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set VS=%%i
if "%VS%"=="" (echo build_gfx: Visual Studio not found - set CAELUM_VS & exit /b 1)
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
set CM="%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set NJ=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe
set TGT=%1
if "%TGT%"=="" set TGT=pso_gfx
if not exist "%ROOT%\caelum\build_aurora\CMakeCache.txt" (
  %CM% -S "%ROOT%\aurora-source" -B "%ROOT%\caelum\build_aurora" -G Ninja -DCMAKE_MAKE_PROGRAM="%NJ%" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DAURORA_ENABLE_RMLUI=ON
  if errorlevel 1 exit /b 1
)
set DBG=
if not "%2"=="" set DBG=-DPSO_ENABLE_DEBUG=%2
%CM% -S "%ROOT%\aurora-source" -B "%ROOT%\caelum\build_aurora" -DAURORA_EXTRA_DIR="%ROOT%\caelum\gfx" -DCMAKE_PROJECT_aurora_INCLUDE="%ROOT%\tools\prefix_map.cmake" %DBG% >nul
if errorlevel 1 exit /b 1
%CM% --build "%ROOT%\caelum\build_aurora" --target %TGT%
