#!/usr/bin/env python3
# ============================================================================
#  package_launcher.py — 把启动器 EXE + 7 个运行期 DLL 打成玩家下载 ZIP
#
#  产物：web/downloads/BORDER_TASK-Launcher.zip
#  用法：python tools/launcher/package_launcher.py
# ============================================================================
import hashlib
import os
import shutil
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.join(ROOT, "build")
OUT = os.path.join(ROOT, "web", "downloads", "BORDER_TASK-Launcher.zip")
WORK = os.path.join(ROOT, "web", ".build", "BORDER_TASK-Launcher")

DLLS = [
    "libassimp-6.dll", "libminizip-1.dll", "zlib1.dll", "libbz2-1.dll",
    "libstdc++-6.dll", "libgcc_s_seh-1.dll", "libwinpthread-1.dll",
]

README = """BORDER TASK 启动器

1. 解压整个文件夹到任意位置（不要只把 exe 拖出来）。
2. 双击 BORDER_TASK-Launcher.exe。
3. 在列表里选择版本，点“下载并安装”。
4. 同目录的 7 个 DLL 是游戏运行组件，不要删除。

启动器会从 https://bordertask.infinityfree.io/ 拉取版本清单与安装包。
"""


def main() -> int:
    exe = os.path.join(BUILD, "BORDER_TASK-Launcher.exe")
    if not os.path.isfile(exe):
        raise SystemExit("缺少 build/BORDER_TASK-Launcher.exe，请先编译启动器")
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK, exist_ok=True)
    shutil.copy2(exe, WORK)
    for dll in DLLS:
        src = os.path.join(BUILD, dll)
        if not os.path.isfile(src):
            raise SystemExit("缺少运行组件: build/" + dll)
        shutil.copy2(src, WORK)
    readme = os.path.join(WORK, "README.txt")
    with open(readme, "w", encoding="utf-8-sig") as f:
        f.write(README)
    stamp = os.path.getmtime(exe)
    os.utime(readme, (stamp, stamp))

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    if os.path.exists(OUT):
        os.remove(OUT)
    with zipfile.ZipFile(OUT, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for base, dirs, files in os.walk(WORK):
            dirs.sort()
            files.sort()
            for name in files:
                path = os.path.join(base, name)
                rel = os.path.relpath(path, WORK).replace("\\", "/")
                z.write(path, "BORDER_TASK-Launcher/" + rel)
    shutil.rmtree(WORK, ignore_errors=True)

    size = os.path.getsize(OUT)
    print(f"{OUT}\n{size} bytes / {size/1024/1024:.2f} MB")
    print("sha256", hashlib.sha256(open(OUT, "rb").read()).hexdigest())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
