#!/usr/bin/env python3
# ============================================================================
#  encrypt_assets.py — 把游戏资源加密成 .bta（落盘密文，运行时内存解密）
#
#  格式：
#    char[4]  "BTA1"
#    u32      version = 1
#    u64      plainSize
#    u8[12]   nonce
#    bytes    AES-256-GCM(zlib? 不压缩，直接加密明文)，末尾 16 字节 tag
#
#  AAD = 逻辑路径（例如 normalized/models/grassland/tree_leaves.glb）
#  密钥 = SHA-256("BORDER TASK|asset|2026|v1")，与 src/resource/asset_vault.cpp 一致。
#
#  用法：
#    python tools/packager/encrypt_assets.py
#    # 产物：build/encrypted_assets/normalized/models/grassland/**.bta
# ============================================================================
from __future__ import annotations

import hashlib
import os
import struct

from cryptography.hazmat.primitives.ciphers.aead import AESGCM

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ASSETS = os.path.join(ROOT, "assets")
OUT = os.path.join(ROOT, "build", "encrypted_assets")

KEY = hashlib.sha256(b"BORDER TASK|asset|2026|v1").digest()
MAGIC = b"BTA1"
VERSION = 1


def encrypt_file(src: str, logical: str, dst: str) -> int:
    plain = open(src, "rb").read()
    nonce = os.urandom(12)
    ct = AESGCM(KEY).encrypt(nonce, plain, logical.encode("utf-8"))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, "wb") as f:
        f.write(MAGIC)
        f.write(struct.pack("<I", VERSION))
        f.write(struct.pack("<Q", len(plain)))
        f.write(nonce)
        f.write(ct)
    return len(plain)


def main() -> int:
    targets = []
    for base, dirs, files in os.walk(os.path.join(ASSETS, "normalized", "models", "grassland")):
        dirs.sort()
        for name in sorted(files):
            if name.lower().endswith((".glb", ".png")):
                targets.append(os.path.join(base, name))

    if not targets:
        raise SystemExit("没有找到可加密资源")

    total = 0
    for src in targets:
        logical = os.path.relpath(src, ASSETS).replace("\\", "/")
        dst = os.path.join(OUT, logical + ".bta")
        size = encrypt_file(src, logical, dst)
        total += size
        print(f"{logical:60s} {size:>8d} B -> {os.path.relpath(dst, ROOT)}")

    print(f"\n{len(targets)} 个资源，明文共 {total/1024/1024:.2f} MB")
    print(f"输出：{OUT}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
