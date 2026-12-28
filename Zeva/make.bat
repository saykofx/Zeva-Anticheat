@echo off
setlocal EnableExtensions
rem Always use this script's folder as the project root (never %CD%).
cd /d "%~dp0"
set "__dir=%~dp0"
if "%__dir:~-1%"=="\" set "__dir=%__dir:~0,-1%"

if exist build rd /s /q build
mkdir build

clang -Xclang -emit-pch -fpass-plugin="%__dir%\Tools\AegisObfuscate.dll" "%__dir%\pch.cpp" -std=c++26 -I "%__dir%" -c -o "%__dir%\build\Zeva.pch" -O2 -g -gcodeview -fpch-instantiate-templates -masm=intel -Wno-c++11-narrowing -ffunction-sections -fdata-sections -fexceptions -fasync-exceptions
if errorlevel 1 exit /b 1

rem Root: only top-level .cpp (never recurse into EngineSDK / foreign trees)
call :compileTop "%__dir%"
rem Project trees: recurse Source\ and nested folders
call :compileTree "%__dir%\AegisBoot"
call :compileTree "%__dir%\AegisGuard"
call :compileTree "%__dir%\AegisNet"
call :compileTree "%__dir%\Vendor"

clang -E -xc -DRC_INVOKED "%__dir%\Aegis.rc" -o "%__dir%\build\Aegis.rc"
if errorlevel 1 exit /b 1
llvm-rc "%__dir%\build\Aegis.rc" /Fo"%__dir%\build\Aegis.res"
if errorlevel 1 exit /b 1
clang -flto -fuse-ld=lld "%__dir%\build\*.obj" "%__dir%\build\Aegis.res" -o "%__dir%\build\Zeva.exe" -luser32 -g -Wl,/pdb:"%__dir%\build\Zeva.pdb" -Wl,/MANIFEST:EMBED -Wl,/MANIFESTINPUT:"%__dir%\app.manifest" -Wl,/opt:ref -Wl,/opt:icf -lshell32 -ladvapi32 -lgdi32 -Wl,/map -Wno-c++11-narrowing -fexceptions -fasync-exceptions -lgdiplus -lwinhttp -lcomctl32 -Wl,/SUBSYSTEM:WINDOWS
exit /b %errorlevel%

:compileTop
if not exist "%~1" goto :eof
pushd "%~1"
for %%f in (*.cpp) do (
  if /I not "%%f"=="pch.cpp" (
    echo [cc] %%f
    clang -include-pch "%__dir%\build\Zeva.pch" -fpass-plugin="%__dir%\Tools\AegisObfuscate.dll" "%~1\%%f" -std=c++26 -I "%__dir%" -c -o "%__dir%\build\%%~nf.obj" -g -gcodeview -O2 -fpch-instantiate-templates -masm=intel -Wno-c++11-narrowing -ffunction-sections -fdata-sections -fexceptions -fasync-exceptions
    if errorlevel 1 (
      popd
      exit /b 1
    )
  )
)
popd
goto :eof

:compileTree
if not exist "%~1" goto :eof
pushd "%~1"
for /r %%f in (*.cpp) do (
  echo [cc] %%f
  clang -include-pch "%__dir%\build\Zeva.pch" -fpass-plugin="%__dir%\Tools\AegisObfuscate.dll" "%%f" -std=c++26 -I "%__dir%" -c -o "%__dir%\build\%%~nf.obj" -g -gcodeview -O2 -fpch-instantiate-templates -masm=intel -Wno-c++11-narrowing -ffunction-sections -fdata-sections -fexceptions -fasync-exceptions
  if errorlevel 1 (
    popd
    exit /b 1
  )
)
popd
goto :eof
