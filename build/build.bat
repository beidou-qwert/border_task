@echo off
rem ===========================================================================
rem  build.bat - border_task 构建脚本
rem  工具链：MSYS2 UCRT64 g++（《技术架构设计文档》协作基线）
rem  主程序仍用 -static（libstdc++/libgcc 静态进 EXE，少带两个 DLL）；
rem  assimp 与 gdiplus 走导入库，运行期需要随包分发下列 DLL：
rem    libassimp-6.dll      模型导入（Assimp 6，动态库包，无静态版）
rem    libminizip-1.dll     assimp 的压缩依赖
rem    zlib1.dll            assimp / minizip 的压缩依赖
rem    libbz2-1.dll         minizip 的 bzip2 依赖
rem    libstdc++-6.dll \ libgcc_s_seh-1.dll \ libwinpthread-1.dll   MinGW 运行时
rem  产出：
rem    build\border_task.exe   游戏本体
rem    build\install.exe       安装程序（部署到每个版本目录的 installer\ 下）
rem ===========================================================================
setlocal

set "PATH=C:\msys64\ucrt64\bin;%PATH%"
set "UCRT64=C:\msys64\ucrt64\bin"
set "ROOT=%~dp0.."

rem ---------------------------------------------------------------- 游戏本体
set "OUT=%ROOT%\build\border_task.exe"

set SRC=%ROOT%\src\core\main.cpp
set SRC=%SRC% %ROOT%\src\core\config.cpp
set SRC=%SRC% %ROOT%\src\core\audio.cpp
set SRC=%SRC% %ROOT%\src\core\paths.cpp
set SRC=%SRC% %ROOT%\src\render\gl_api.cpp
set SRC=%SRC% %ROOT%\src\render\window.cpp
set SRC=%SRC% %ROOT%\src\render\renderer.cpp
set SRC=%SRC% %ROOT%\src\render\ui_renderer.cpp
set SRC=%SRC% %ROOT%\src\render\uigfx.cpp
set SRC=%SRC% %ROOT%\src\render\font.cpp
set SRC=%SRC% %ROOT%\src\render\texture.cpp
set SRC=%SRC% %ROOT%\src\render\mesh.cpp
set SRC=%SRC% %ROOT%\src\resource\model_loader.cpp
set SRC=%SRC% %ROOT%\src\resource\image_loader.cpp
set SRC=%SRC% %ROOT%\src\resource\asset_vault.cpp
set SRC=%SRC% %ROOT%\src\physics\physics.cpp
set SRC=%SRC% %ROOT%\src\game\world.cpp
set SRC=%SRC% %ROOT%\src\game\player.cpp
set SRC=%SRC% %ROOT%\src\game\enemy.cpp
set SRC=%SRC% %ROOT%\src\game\game.cpp
set SRC=%SRC% %ROOT%\src\ui\shell_modern.cpp

echo [build] compiling border_task ...
rem 注意：assimp 只有 libassimp.dll.a（无 libassimp.a），-static 下 -lassimp 找不到它，
rem       所以这里用完整路径显式链接导入库。
rem -mwindows + -Wl,-e,mainCRTStartup：改用 Windows 子系统（双击不弹黑窗），
rem 但仍以标准 main() 为入口，命令行自测参数（--autotest/--uitest）照常可用。
rem 日志在无控制台时可通过 --log-file 落盘。
g++ -std=c++17 -O2 -static -Wall -Wextra -mwindows -Wl,-e,mainCRTStartup %SRC% -o "%OUT%" ^
    -lopengl32 -lgdi32 -luser32 -lwinmm -lgdiplus -lbcrypt -lshlwapi ^
    "%UCRT64%\lib\libassimp.dll.a"
if errorlevel 1 (
    echo [build] FAILED ^(border_task^)
    exit /b 1
)
echo [build] OK -^> %OUT%

rem ---------------------------------------------------------------- 运行期 DLL
echo [build] deploying runtime DLLs ...
for %%D in (libassimp-6 libminizip-1 zlib1 libbz2-1 libstdc++-6 libgcc_s_seh-1 libwinpthread-1) do (
    copy /Y "%UCRT64%\%%D.dll" "%ROOT%\build\" >nul
)
echo [build] OK -^> runtime DLLs

rem ---------------------------------------------------------------- 安装程序
set "INST=%ROOT%\build\install.exe"

echo [build] compiling install.exe ...
g++ -std=c++17 -O2 -static -Wall -Wextra -mwindows -municode ^
    "%ROOT%\tools\installer\installer.cpp" -o "%INST%" ^
    -luser32 -lgdi32 -ladvapi32 -lshell32 -lole32
if errorlevel 1 (
    echo [build] FAILED ^(install.exe^)
    exit /b 1
)
echo [build] OK -^> %INST%

endlocal
