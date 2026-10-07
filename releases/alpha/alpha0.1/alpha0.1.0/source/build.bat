@echo off
rem ===========================================================================
rem  build.bat - border_task 构建脚本
rem  工具链：MSYS2 MinGW-w64 g++（《技术架构设计文档》协作基线）
rem  铁律：必须 -static，否则运行期缺 libstdc++-6.dll / libgcc_s_seh-1.dll
rem ===========================================================================
setlocal

set "PATH=C:\msys64\mingw64\bin;%PATH%"
set "ROOT=%~dp0.."
set "OUT=%ROOT%\build\border_task.exe"

set SRC=%ROOT%\src\core\main.cpp
set SRC=%SRC% %ROOT%\src\render\gl_api.cpp
set SRC=%SRC% %ROOT%\src\render\window.cpp
set SRC=%SRC% %ROOT%\src\render\renderer.cpp
set SRC=%SRC% %ROOT%\src\physics\physics.cpp
set SRC=%SRC% %ROOT%\src\game\world.cpp
set SRC=%SRC% %ROOT%\src\game\player.cpp
set SRC=%SRC% %ROOT%\src\game\enemy.cpp
set SRC=%SRC% %ROOT%\src\game\game.cpp

echo [build] compiling border_task ...
g++ -std=c++17 -O2 -static -Wall -Wextra %SRC% -o "%OUT%" -lopengl32 -lgdi32 -luser32
if errorlevel 1 (
    echo [build] FAILED
    exit /b 1
)

echo [build] OK -> %OUT%
endlocal
