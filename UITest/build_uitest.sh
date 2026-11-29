#!/bin/bash
# ============================================================================
#  build_uitest.sh — 构建现代风格 UI 测试壳（build/uitest.exe）
#
#  用法（在任意 bash 中）：
#      bash UITest/build_uitest.sh
#
#  说明：
#    - 复用主工程的引擎模块（window / gl_api / ui_renderer / font / audio /
#      config），全部只读引用，不改 src/ 任何文件；
#    - 不含游戏逻辑（game / enemy / renderer 3D 管线一概不编），
#      因此不需要 assimp，也不需要那 7 个运行期 DLL —— uitest.exe 零第三方依赖；
#    - 编译参数与主工程一致（-std=c++17 -O2 -static），保证环境行为可对照。
# ============================================================================
set -euo pipefail

export PATH="/c/msys64/mingw64/bin:$PATH"
cd "$(dirname "$0")/.."          # 回到工程根目录（D:\border_task）
mkdir -p build

g++ -std=c++17 -O2 -static -Wall -Wextra \
    UITest/uitest_main.cpp \
    src/ui/shell_modern.cpp \
    src/core/config.cpp \
    src/core/audio.cpp \
    src/render/window.cpp \
    src/render/gl_api.cpp \
    src/render/ui_renderer.cpp \
    src/render/font.cpp \
    -o build/uitest.exe \
    -lopengl32 -lgdi32 -luser32 -lwinmm

echo "build ok: build/uitest.exe"
