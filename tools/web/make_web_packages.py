#!/usr/bin/env python3
# ============================================================================
#  make_web_packages.py — 生成网站下载包（web/downloads/）
#
#  产物：
#    BORDER_TASK-<版本>-portable.zip   新玩家：完整游戏（bin + assets），解压即玩
#    BORDER_TASK-<版本>-update.zip     老玩家：增量安装器（install.exe + payload）
#    SHA256SUMS.txt                    两个包的校验值
#
#  设计约束：
#    - 只从 releases/ 读取发布包，不碰 build/ 里的编译产物；
#    - portable 由「核心 0.2.0 + 0.2.1..目标版本」逐层叠加 payload 得到；
#    - 每个 ZIP 必须 < 10 MB（InfinityFree 免费主机的单文件上限）；
#    - web/downloads/ 是生成目录，不入 Git；源文件仍以 releases/ 为准。
#
#  用法：
#    python tools/web/make_web_packages.py                # 自动取最新版本
#    python tools/web/make_web_packages.py alpha0.2.5
# ============================================================================
from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RELEASES_ALPHA = os.path.join(ROOT, "releases", "alpha")
WEB_DOWNLOADS = os.path.join(ROOT, "web", "downloads")
BUILD_ROOT = os.path.join(ROOT, "web", ".build")

MAX_FILE_BYTES = 10 * 1024 * 1024  # InfinityFree: 非 HTML 文件 10 MB

README_PORTABLE = """BORDER TASK alpha{ver} 免安装版

1. 把整个文件夹解压到任意位置（不要只把 exe 拖出来）。
2. 双击 bin\\border_task.exe 启动。
3. 首次启动若 Windows 提示“未知发布者”，点“更多信息 → 仍要运行”。
4. 设置保存在 %APPDATA%\\border_task\\config.ini，删除该目录即可恢复默认。
5. 需要 Windows 10（1809 以上）/ Windows 11，显卡支持 OpenGL 3.3。

操作：WASD 移动，Shift 冲刺，Space 跳跃，R 回出生点，Esc 释放鼠标 / 返回主菜单。
"""

README_UPDATE = """BORDER TASK alpha{ver} 更新包

本包是“增量更新”，仅适用于已经安装过 alpha{core} 核心的玩家。
新玩家请不要用这个包，去下载“免安装版”。

使用方法：
1. 解压整个文件夹（不要只把 install.exe 拖出来）。
2. 双击 install.exe，它会自动检测本机已安装的核心并覆盖更新。
"""


def parse_version(text: str) -> tuple[int, int, int]:
    m = re.fullmatch(r"alpha(\d+)\.(\d+)\.(\d+)", text.strip())
    if not m:
        raise SystemExit("版本号格式必须是 alphaX.Y.Z，例如 alpha0.2.5")
    return int(m.group(1)), int(m.group(2)), int(m.group(3))


def version_name(x: int, y: int, z: int) -> str:
    return f"alpha{x}.{y}.{z}"


def version_dir(x: int, y: int, z: int) -> str:
    return os.path.join(RELEASES_ALPHA, f"alpha{x}.{y}", version_name(x, y, z))


def latest_version() -> str:
    best: tuple[int, int, int] | None = None
    if not os.path.isdir(RELEASES_ALPHA):
        raise SystemExit("找不到 releases/alpha 目录")
    for group in os.listdir(RELEASES_ALPHA):
        gp = os.path.join(RELEASES_ALPHA, group)
        if not os.path.isdir(gp):
            continue
        for name in os.listdir(gp):
            m = re.fullmatch(r"alpha(\d+)\.(\d+)\.(\d+)", name)
            if not m or not os.path.isdir(os.path.join(gp, name)):
                continue
            v = (int(m.group(1)), int(m.group(2)), int(m.group(3)))
            if best is None or v > best:
                best = v
    if best is None:
        raise SystemExit("releases/alpha 下没有任何版本")
    return version_name(*best)


def copy_over(src: str, dst: str, skip=()) -> None:
    if not os.path.isdir(src):
        return
    os.makedirs(dst, exist_ok=True)
    for base, dirs, files in os.walk(src):
        dirs.sort()
        rel = os.path.relpath(base, src)
        target_dir = dst if rel == "." else os.path.join(dst, rel)
        os.makedirs(target_dir, exist_ok=True)
        for name in sorted(files):
            if name in skip:
                continue
            shutil.copy2(os.path.join(base, name), os.path.join(target_dir, name))


def zip_dir(src: str, out: str, top: str) -> None:
    if os.path.exists(out):
        os.remove(out)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for base, dirs, files in os.walk(src):
            dirs.sort()
            files.sort()
            for name in files:
                if name in ("install.log", "Thumbs.db", ".DS_Store"):
                    continue
                full = os.path.join(base, name)
                rel = os.path.relpath(full, src).replace("\\", "/")
                z.write(full, f"{top}/{rel}")


def sha256(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def build_portable(x: int, y: int, z: int, work: str) -> str:
    root = os.path.join(work, f"BORDER_TASK-{version_name(x, y, z)}")
    os.makedirs(root, exist_ok=True)
    core_payload = os.path.join(version_dir(x, y, 0), "installer", "payload")
    if not os.path.isdir(core_payload):
        raise SystemExit(f"核心包不存在：{core_payload}")

    # 核心提供 bin/assets 的底子，后续增量逐层覆盖
    copy_over(os.path.join(core_payload, "bin"), os.path.join(root, "bin"))
    copy_over(os.path.join(core_payload, "assets"), os.path.join(root, "assets"))
    for iz in range(1, z + 1):
        payload = os.path.join(version_dir(x, y, iz), "installer", "payload")
        if not os.path.isdir(payload):
            raise SystemExit(f"缺少增量包：{version_name(x, y, iz)}")
        copy_over(os.path.join(payload, "bin"), os.path.join(root, "bin"))
        copy_over(os.path.join(payload, "assets"), os.path.join(root, "assets"))

    notes = os.path.join(version_dir(x, y, z), "installer", "RELEASE_NOTES.txt")
    if os.path.isfile(notes):
        shutil.copy2(notes, os.path.join(root, "RELEASE_NOTES.txt"))
    readme = os.path.join(root, "README.txt")
    with open(readme, "w", encoding="utf-8-sig") as f:
        f.write(README_PORTABLE.format(ver=version_name(x, y, z)))
    # 固定 README 的 mtime，保证同一版本重复打包的 SHA256 不变
    stamp = os.path.getmtime(notes) if os.path.isfile(notes) else 1764345600.0
    os.utime(readme, (stamp, stamp))

    out = os.path.join(WEB_DOWNLOADS, f"BORDER_TASK-{version_name(x, y, z)}-portable.zip")
    zip_dir(root, out, f"BORDER_TASK-{version_name(x, y, z)}")
    return out


def build_update(x: int, y: int, z: int, work: str) -> str:
    src = os.path.join(version_dir(x, y, z), "installer")
    if not os.path.isdir(src):
        raise SystemExit(f"版本安装目录不存在：{src}")
    root = os.path.join(work, f"BORDER_TASK-{version_name(x, y, z)}-update")
    copy_over(src, root, skip=("install.log",))
    readme = os.path.join(root, "README.txt")
    with open(readme, "w", encoding="utf-8-sig") as f:
        f.write(README_UPDATE.format(ver=version_name(x, y, z), core=f"alpha{x}.{y}"))
    notes = os.path.join(src, "RELEASE_NOTES.txt")
    stamp = os.path.getmtime(notes) if os.path.isfile(notes) else 1764345600.0
    os.utime(readme, (stamp, stamp))

    out = os.path.join(WEB_DOWNLOADS, f"BORDER_TASK-{version_name(x, y, z)}-update.zip")
    zip_dir(root, out, f"BORDER_TASK-{version_name(x, y, z)}-update")
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description="生成网站下载包到 web/downloads/")
    ap.add_argument("version", nargs="?", help="alphaX.Y.Z；省略则自动取最新版本")
    args = ap.parse_args()

    version = args.version or latest_version()
    x, y, z = parse_version(version)
    if z == 0:
        raise SystemExit("核心版本没有增量更新包；请对 X.Y.Z（Z>=1）运行")

    os.makedirs(WEB_DOWNLOADS, exist_ok=True)
    work = os.path.join(BUILD_ROOT, version_name(x, y, z))
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(work, exist_ok=True)

    print(f"版本：{version_name(x, y, z)}")
    portable = build_portable(x, y, z, work)
    update = build_update(x, y, z, work)
    shutil.rmtree(work, ignore_errors=True)

    # 页面上的“完整更新说明”链接也跟随版本刷新
    notes = os.path.join(version_dir(x, y, z), "installer", "RELEASE_NOTES.txt")
    if os.path.isfile(notes):
        shutil.copy2(notes, os.path.join(WEB_DOWNLOADS, "RELEASE_NOTES.txt"))

    files = [portable, update]
    for path in files:
        size = os.path.getsize(path)
        print(f"  {os.path.basename(path):52s} {size/1024/1024:6.2f} MB  sha256={sha256(path)}")
        if size > MAX_FILE_BYTES:
            print(f"  [WARN] 超过 InfinityFree 10 MB 单文件上限：{path}", file=sys.stderr)

    sums = os.path.join(WEB_DOWNLOADS, "SHA256SUMS.txt")
    with open(sums, "w", encoding="utf-8") as f:
        for path in files:
            f.write(f"{sha256(path)}  {os.path.basename(path)}\n")
    print(f"校验清单：{os.path.relpath(sums, ROOT)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
