#!/usr/bin/env python3
# ============================================================================
#  make_btpkg.py — 生成启动器使用的加密完整包（.btpkg）与版本清单
#
#  包格式（小端）：
#    char[8]  "BTPKG01\0"
#    u32      fileCount
#    每个文件：
#      u16    pathLen
#      bytes  path (UTF-8，'/' 分隔)
#      u64    rawSize
#      u64    compSize
#      u8[32] raw SHA-256
#      u8[12] AES-GCM nonce
#      bytes  AES-256-GCM(zlib(raw))，末尾 16 字节 GCM tag
#
#  说明：
#    - 每个文件先 zlib 压缩再 AES-256-GCM 加密；AAD = 路径；
#    - 启动器解密后先校验 SHA-256，再解压写盘；
#    - 包内不含 7 个运行期 DLL：DLL 随启动器 ZIP 分发，安装时由启动器复制。
#
#  用法：
#    python tools/packager/make_btpkg.py                 # 自动取所有版本
#    python tools/packager/make_btpkg.py alpha0.2.6
# ============================================================================
from __future__ import annotations

import hashlib
import os
import re
import shutil
import struct
import sys
import zlib

from cryptography.hazmat.primitives.ciphers.aead import AESGCM

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RELEASES = os.path.join(ROOT, "releases", "alpha")
WEB = os.path.join(ROOT, "web")
DOWNLOADS = os.path.join(WEB, "downloads")
TMP = os.path.join(ROOT, "build", "packager_tmp")

MASTER = b"BORDER TASK|btpkg|2026|launcher|v1"
KEY = hashlib.sha256(MASTER).digest()

README = """BORDER TASK {ver} 启动器安装版

本目录由启动器安装生成，直接双击 bin\\border_task.exe 启动。
设置保存在 %APPDATA%\\border_task\\config.ini。
"""


def parse(v: str) -> tuple[int, int, int]:
    m = re.fullmatch(r"alpha(\d+)\.(\d+)\.(\d+)", v)
    if not m:
        raise SystemExit("bad version: " + v)
    return int(m.group(1)), int(m.group(2)), int(m.group(3))


def all_versions() -> list[str]:
    out = []
    for group in os.listdir(RELEASES):
        gp = os.path.join(RELEASES, group)
        if not os.path.isdir(gp):
            continue
        for name in os.listdir(gp):
            if re.fullmatch(r"alpha\d+\.\d+\.\d+", name):
                out.append(name)
    out.sort(key=parse)
    return out


def version_dir(v: str) -> str:
    x, y, z = parse(v)
    return os.path.join(RELEASES, f"alpha{x}.{y}", v)


def collect(v: str, out_dir: str) -> tuple[list[tuple[str, bytes]], str]:
    x, y, z = parse(v)
    core = version_dir(f"alpha{x}.{y}.0")
    if not os.path.isdir(core):
        raise SystemExit("core missing: " + core)
    shutil.rmtree(out_dir, ignore_errors=True)
    os.makedirs(out_dir, exist_ok=True)

    def copy_payload(payload: str, encrypted_assets_only: bool) -> None:
        # 只要 bin/border_task.exe 与 assets，DLL 由启动器提供
        for sub in ("bin", "assets"):
            src = os.path.join(payload, sub)
            if not os.path.isdir(src):
                continue
            for base, dirs, files in os.walk(src):
                dirs.sort()
                rel = os.path.relpath(base, src)
                dst_dir = os.path.join(out_dir, sub) if rel == "." else os.path.join(out_dir, sub, rel)
                os.makedirs(dst_dir, exist_ok=True)
                for name in files:
                    if name.lower().endswith(".dll"):
                        continue
                    if name.lower() in ("install.log", "thumbs.db", ".ds_store"):
                        continue
                    rel_asset = "assets/" + ("" if rel == "." else rel.replace("\\", "/") + "/") + name
                    if encrypted_assets_only and sub == "assets":
                        # 0.2.7+：发布包只带 .bta 密文，不带任何明文模型/贴图
                        if not (rel_asset.startswith("assets/normalized/models/grassland/")
                                and name.endswith(".bta")):
                            continue
                    shutil.copy2(os.path.join(base, name), os.path.join(dst_dir, name))

    encrypted_only = parse(v) >= (0, 2, 7)
    copy_payload(os.path.join(core, "installer", "payload"), encrypted_only)
    for iz in range(1, z + 1):
        payload = os.path.join(version_dir(f"alpha{x}.{y}.{iz}"), "installer", "payload")
        if not os.path.isdir(payload):
            raise SystemExit(f"increment missing: alpha{x}.{y}.{iz}")
        copy_payload(payload, encrypted_only)

    notes = os.path.join(version_dir(v), "installer", "RELEASE_NOTES.txt")
    if os.path.isfile(notes):
        shutil.copy2(notes, os.path.join(out_dir, "RELEASE_NOTES.txt"))
    with open(os.path.join(out_dir, "README.txt"), "w", encoding="utf-8-sig") as f:
        f.write(README.format(ver=v))
    with open(os.path.join(out_dir, "VERSION.txt"), "w", encoding="utf-8") as f:
        f.write(f"version={v}\ncore=alpha{x}.{y}\n")

    files = []
    for base, dirs, names in os.walk(out_dir):
        dirs.sort()
        names.sort()
        for name in names:
            full = os.path.join(base, name)
            rel = os.path.relpath(full, out_dir).replace("\\", "/")
            files.append((rel, open(full, "rb").read()))
    summary = ""
    if os.path.isfile(notes):
        lines = [l.strip()[2:].strip() for l in open(notes, encoding="utf-8-sig") if l.strip().startswith("•")]
        summary = lines[0] if lines else ""
    return files, summary


def pack(files: list[tuple[str, bytes]], out: str) -> tuple[int, str]:
    with open(out, "wb") as f:
        f.write(b"BTPKG01\0")
        f.write(struct.pack("<I", len(files)))
        for rel, raw in files:
            path = rel.encode("utf-8")
            comp = zlib.compress(raw, 9)
            sha = hashlib.sha256(raw).digest()
            nonce = os.urandom(12)
            ct = AESGCM(KEY).encrypt(nonce, comp, path)
            f.write(struct.pack("<H", len(path)))
            f.write(path)
            f.write(struct.pack("<QQ", len(raw), len(comp)))
            f.write(sha)
            f.write(nonce)
            f.write(ct)
    data = open(out, "rb").read()
    return len(data), hashlib.sha256(data).hexdigest()


def main() -> int:
    versions = sys.argv[1:] or all_versions()
    if not versions:
        raise SystemExit("no versions")
    os.makedirs(DOWNLOADS, exist_ok=True)
    rows = []
    latest = versions[-1]
    for v in versions:
        files, summary = collect(v, os.path.join(TMP, v))
        name = f"BORDER_TASK-{v}.btpkg"
        out = os.path.join(DOWNLOADS, name)
        size, sha = pack(files, out)
        date = "2026-11-29"
        notes = os.path.join(version_dir(v), "installer", "RELEASE_NOTES.txt")
        if os.path.isfile(notes):
            for line in open(notes, encoding="utf-8-sig"):
                if re.fullmatch(r"\d{4}-\d{2}-\d{2}", line.strip()):
                    date = line.strip()
                    break
        rows.append((v, size, sha, "downloads/" + name, date, summary))
        print(f"{v:12s} {size/1024/1024:6.2f} MB  {sha}")

    with open(os.path.join(WEB, "versions.txt"), "w", encoding="utf-8") as f:
        f.write("BTPKG-MANIFEST 1\n")
        f.write(f"latest {latest}\n")
        for v, size, sha, path, date, summary in rows:
            f.write(f"{v}|{size}|{sha}|{path}|{date}|{summary}\n")
    shutil.rmtree(TMP, ignore_errors=True)
    print("manifest: web/versions.txt")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
