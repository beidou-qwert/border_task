#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
release.py — border_task 版本发布工具

版本框架（《技术架构设计文档》第 2 节 · 版本号体系）：
    releases/<阶段>/<阶段X.Y>/<阶段X.Y.Z>/

    X.Y.0   = 核心：携带「完整源码 + 可运行应用」，是该核心版本的唯一事实基准
    X.Y.1+  = 增量：只放相对 X.Y.0 变化的文件，安装到核心应用上生效

    Y 递增只有两类触发：① 协议新增功能  ② 协议破坏性变更（含重大机制改动）
    Z 递增 = 修订/热修，不影响联机兼容

每个版本目录内部固定拆成两个子目录（2026-09-22 用户拍板）：

    installer/                 ← 玩家只需要下载这一份
        install.exe            安装程序：自动检测本机核心，把 payload 装上去
        RELEASE_NOTES.txt      玩家向发布说明（第 1 行版本号、第 2 行日期，其后是小圆点条目）
        payload/               要写入「核心」的文件树，目录结构 = 核心内的结构
                                约定：bin/ 可执行文件、assets/ 加密资源

    source/                    ← 技术向：源码 + 技术文档
        src/                   完整游戏源码
        docs/                  工程文档
        build.bat              构建脚本
        VERSION.txt            机器可读版本键值对（version / core / kind / built ...）
        TECHNICAL_NOTES.txt    技术向说明：版本信息、文件变更、校验值、运行 / 安装命令
        MANIFEST.txt           整个版本目录的文件清单（path / size / crc32）
        PATCHES.txt            仅核心：记录已经应用到该核心的增量版本号

玩家向与技术向的边界是硬性的：RELEASE_NOTES.txt 里禁止出现构建 / 校验 /
命令行 / 文件大小之类的技术细节；那些内容一律写进 TECHNICAL_NOTES.txt。

子命令：
    list                            列出所有已发布版本
    new-core  X Y [--note 说明]      生成核心版本 alphaX.Y.0（全量源码 + 应用 + 安装程序）
    new-incr  X Y Z 文件... [--note] 生成增量版本 alphaX.Y.Z（只收录指定文件）
    install   X Y Z                 把增量安装到核心版本目录（安装前自动备份被覆盖的文件）
    notes     X Y [Z] [--force]     为已存在的版本目录生成 / 刷新发布说明
    verify                          校验发布目录结构是否符合版本框架

示例：
    python tools/release/release.py new-core 0 2
    python tools/release/release.py new-incr 0 2 1 src/game/player.cpp src/core/version.h
    python tools/release/release.py install 0 2 1
    python tools/release/release.py notes 0 2 1 --note "新增手枪|修复跳跃手感"
"""

import argparse
import glob
import hashlib
import os
import shutil
import sys
import zlib
from datetime import datetime

STAGE = "alpha"
PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
RELEASES_DIR = os.path.join(PROJECT_ROOT, "releases")

EXE_NAME = "border_task.exe"
INSTALLER_EXE = "install.exe"

# ---- 版本目录内的两个子目录 ----
INSTALLER_SUB = "installer"
SOURCE_SUB = "source"
PAYLOAD_SUB = "payload"

# 工程目录 -> 核心目录 的路径映射。
# 增量收录的是「工程内路径」，但写进 payload 的是「核心目录里的位置」：
#   build/border_task.exe 在核心中是 bin/border_task.exe
#   build/*.dll           在核心中是 bin/*.dll（assimp 链 + MinGW 运行时）
PAYLOAD_MAP = {
    "build/" + EXE_NAME: "bin/" + EXE_NAME,
    "build/" + INSTALLER_EXE: None,          # 安装程序本身不进 payload
}

# 会一并打进 payload 的资源目录（工程内路径 -> 核心内路径）
# 注意：核心内的相对层级必须与工程一致 —— 运行期 assetRoot() 取到 <安装根>/assets，
#       再用 resolveAsset("normalized/...") 拼路径，所以 normalized/ 这一层要保留。
PAYLOAD_ASSET_DIRS = {
    "assets/normalized": "assets/normalized",
}

# 核心内「源码 + 文档」子树：既进 payload，也进 source/
TREE_DIRS = ("src", "docs")


def is_runtime_dll(rel):
    """build/ 下的运行期 DLL（assimp 链 + MinGW 运行时）—— 属构建产物，只进 payload 不进 source"""
    rel = rel.replace("\\", "/")
    return rel.startswith("build/") and rel.lower().endswith(".dll")


def to_payload_path(rel):
    """把工程内相对路径转换为 payload（核心内）相对路径；返回 None 表示不进 payload"""
    rel = rel.replace("\\", "/")
    if rel in PAYLOAD_MAP:
        return PAYLOAD_MAP[rel]
    if rel.startswith("build/"):
        # build/ 下的运行期 DLL 要落到核心的 bin/ 旁边，否则装完启动即 0xC0000135
        if is_runtime_dll(rel):
            return "bin/" + os.path.basename(rel)
        return None
    return rel


# ---------------------------------------------------------------------------
#  路径
# ---------------------------------------------------------------------------
def stage_dir():
    return os.path.join(RELEASES_DIR, STAGE)


def core_group_dir(x, y):
    """核心版本组目录：releases/alpha/alphaX.Y/"""
    return os.path.join(stage_dir(), "%s%d.%d" % (STAGE, x, y))


def version_dir(x, y, z):
    """具体版本目录：releases/alpha/alphaX.Y/alphaX.Y.Z/"""
    return os.path.join(core_group_dir(x, y), "%s%d.%d.%d" % (STAGE, x, y, z))


def core_app_dir(x, y):
    """核心版本目录（X.Y.0）"""
    return version_dir(x, y, 0)


def installer_dir(x, y, z):
    return os.path.join(version_dir(x, y, z), INSTALLER_SUB)


def source_dir(x, y, z):
    return os.path.join(version_dir(x, y, z), SOURCE_SUB)


def payload_dir(x, y, z):
    return os.path.join(installer_dir(x, y, z), PAYLOAD_SUB)


# ---------------------------------------------------------------------------
#  小工具
# ---------------------------------------------------------------------------
def crc32_of(path):
    crc = 0
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            crc = zlib.crc32(chunk, crc)
    return crc & 0xFFFFFFFF


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def write_version_file(dst_dir, x, y, z, kind, note=""):
    path = os.path.join(dst_dir, "VERSION.txt")
    lines = [
        "version=%s%d.%d.%d" % (STAGE, x, y, z),
        "stage=%s" % STAGE,
        "core=%s%d.%d" % (STAGE, x, y),
        "kind=%s" % kind,                       # core | incr
        "patch=%d" % z,
        "built=%s" % datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
        "compiler=g++ (MSYS2 MinGW-w64)",
    ]
    if note:
        lines.append("note=%s" % note)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    return path


def write_manifest(version_dir_path, out_path, label):
    """记录整个版本目录的文件清单（路径 / 大小 / CRC32）"""
    entries = []
    for root, dirs, files in os.walk(version_dir_path):
        dirs[:] = [d for d in dirs if d != "_backup"]
        for name in files:
            if name == "MANIFEST.txt":
                continue
            full = os.path.join(root, name)
            rel = os.path.relpath(full, version_dir_path).replace("\\", "/")
            entries.append((rel, os.path.getsize(full), crc32_of(full)))
    entries.sort()

    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# %s file manifest\n" % label)
        f.write("# path<TAB>size<TAB>crc32\n")
        for rel, size, crc in entries:
            f.write("%s\t%d\t%08X\n" % (rel, size, crc))
    return out_path, len(entries)


def list_files(root, skip_names=()):
    """root 下的全部文件（相对路径，正斜杠），排除 _backup"""
    out = []
    if not os.path.isdir(root):
        return out
    for r, dirs, files in os.walk(root):
        dirs[:] = [d for d in dirs if d != "_backup"]
        for name in files:
            if name in skip_names:
                continue
            full = os.path.join(r, name)
            out.append(os.path.relpath(full, root).replace("\\", "/"))
    out.sort()
    return out


# ---------------------------------------------------------------------------
#  发布说明 RELEASE_NOTES.txt / TECHNICAL_NOTES.txt
# ---------------------------------------------------------------------------
NOTES_NAME = "RELEASE_NOTES.txt"      # 玩家向：放在 installer/ 下
TECH_NAME = "TECHNICAL_NOTES.txt"      # 技术向：放在 source/ 下
VERSION_NAME = "VERSION.txt"
MANIFEST_NAME = "MANIFEST.txt"
PATCHES_NAME = "PATCHES.txt"

# 安装到核心时绝对不能被当成载荷覆盖下去的元数据
SKIP_META = (VERSION_NAME, MANIFEST_NAME, NOTES_NAME, TECH_NAME, PATCHES_NAME, INSTALLER_EXE)

BULLET = "•"

# ---- 玩家向发布说明的章节（=输出顺序） ----
SEC_SUMMARY = "一句话"
SEC_HL = "新内容"
SEC_HOWTO = "怎么玩"
SEC_REQ = "配置要求"
SEC_ISSUES = "已知问题"
SEC_NEXT = "下一步"

# ---- 技术向说明的章节 ----
SEC_TINFO = "版本信息"
SEC_TFILES = "文件变更"
SEC_TSUM = "校验信息"
SEC_TRUN = "运行 / 安装方式"

# 解析已有说明时用来「中断收集」的章节标题（含旧版遗留标题）
SKIP_HEADS = (SEC_HOWTO, SEC_REQ, SEC_TFILES, SEC_TSUM, SEC_TRUN, SEC_TINFO,
              "运行方式", "运行环境")

# 玩家向：操作说明（固定内容）
HOWTO_ITEMS = [
    "移动：W A S D",
    "冲刺：按住 Shift",
    "跳跃：Space",
    "回到出生点：R",
    "释放鼠标 / 返回主菜单：Esc",
]

# 玩家向：配置要求（固定内容）
REQ_ITEMS = [
    "系统：Windows 10（1809 以上）/ Windows 11",
    "显卡：支持 OpenGL 3.3（2013 年之后的独显、核显基本都满足）",
    "无需安装任何运行库，开箱即玩",
]


def _bullets(items):
    """把条目列表渲染成带小圆点的行（网站更新日志那种）"""
    return ["%s %s" % (BULLET, it) for it in items]


def _split_items(text):
    """把 '条目A|条目B' 或换行分隔的文本拆成条目列表"""
    if not text:
        return []
    raw = text.replace("\r", "\n").replace("\n", "|").split("|")
    return [s.strip() for s in raw if s.strip()]


def _read_kv(path):
    kv = {}
    if os.path.isfile(path):
        with open(path, encoding="utf-8") as f:
            for line in f:
                line = line.rstrip("\n")
                if "=" in line:
                    k, v = line.split("=", 1)
                    kv[k.strip()] = v.strip()
    return kv


def payload_files(version_dir_path):
    """payload 内的有效载荷文件（相对 payload 目录，正斜杠）"""
    return list_files(os.path.join(version_dir_path, INSTALLER_SUB, PAYLOAD_SUB))


def applied_patches(src_dir_path):
    """核心 source/ 中 PATCHES.txt 记录的已应用增量版本号（去重，保留首次应用顺序）"""
    pf = os.path.join(src_dir_path, PATCHES_NAME)
    out, seen = [], set()
    if os.path.isfile(pf):
        with open(pf, encoding="utf-8") as f:
            for line in f:
                if not line.strip() or line.startswith("#"):
                    continue
                v = line.split("\t")[0].strip()
                if v and v not in seen:
                    seen.add(v)
                    out.append(v)
    return out


def manifest_label(vdir, x, y, z):
    if z == 0 and applied_patches(os.path.join(vdir, SOURCE_SUB)):
        return "%s%d.%d.0 + patches" % (STAGE, x, y)
    return "%s%d.%d.%d" % (STAGE, x, y, z)


def _write_lines(path, lines):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines).rstrip("\n") + "\n")
    return path


def write_release_notes(vdir, x, y, z, kind, summary="", note="", issues="", nxt="", date=""):
    """玩家向发布说明（写到 installer/RELEASE_NOTES.txt）：
       第 1 行 = 版本号，第 2 行 = 日期，之后是带小圆点（•）的更新内容。
       内容一律用玩家看得懂的话写，不出现构建 / 校验 / 命令行之类的技术细节。
    """
    ver = "%s%d.%d.%d" % (STAGE, x, y, z)
    kv = _read_kv(os.path.join(vdir, SOURCE_SUB, VERSION_NAME))
    built = kv.get("built", datetime.now().strftime("%Y-%m-%d %H:%M:%S"))
    day = date or built.split(" ")[0]

    # ---- 第 1 行 = 版本号，第 2 行 = 日期 ----
    L = [ver, day, ""]

    # ---- 一句话 ----
    sm = _split_items(summary)
    if sm:
        L.append(SEC_SUMMARY)
        L += _bullets(sm)
        L.append("")

    # ---- 新内容 ----
    L.append(SEC_HL)
    items = _split_items(note) or _split_items(kv.get("note", ""))
    if items:
        L += _bullets(items)
    else:
        L.append("%s （待补充）" % BULLET)
    L.append("")

    # ---- 怎么玩 ----
    L.append(SEC_HOWTO)
    L += _bullets(HOWTO_ITEMS)
    L.append("")

    # ---- 配置要求 ----
    L.append(SEC_REQ)
    L += _bullets(REQ_ITEMS)
    L.append("")

    # ---- 已知问题 ----
    iss = _split_items(issues)
    if iss:
        L.append(SEC_ISSUES)
        L += _bullets(iss)
        L.append("")

    # ---- 下一步：自 2026-10-03 起不再写入玩家向更新日志 ----
    # 计划会变，写进更新日志等于给自己立 flag；需要路线图请用 docs/ 里的规划文档。
    # （--next 参数仍被接受，仅为兼容既有命令行，不再产生任何输出。）

    return _write_lines(os.path.join(vdir, INSTALLER_SUB, NOTES_NAME), L)


def write_technical_notes(vdir, x, y, z, kind):
    """技术向说明（写到 source/TECHNICAL_NOTES.txt）。给开发者自己看。"""
    ver = "%s%d.%d.%d" % (STAGE, x, y, z)
    core = "%s%d.%d" % (STAGE, x, y)
    kv = _read_kv(os.path.join(vdir, SOURCE_SUB, VERSION_NAME))
    built = kv.get("built", datetime.now().strftime("%Y-%m-%d %H:%M:%S"))
    day = built.split(" ")[0]

    payload = payload_files(vdir)
    exe_rel = "bin/" + EXE_NAME
    exe_full = os.path.join(vdir, INSTALLER_SUB, PAYLOAD_SUB, "bin", EXE_NAME)

    L = [ver, day, ""]

    # ---- 版本信息 ----
    L.append(SEC_TINFO)
    L.append("%s 核心版本：%s（联机兼容判定唯一依据：同核心可联机，跨核心拒绝）" % (BULLET, core))
    L.append("%s 版本类型：%s" % (BULLET, "核心（完整源码 + 可运行应用）"
                                 if kind == "core" else "增量（仅含相对核心变化的文件）"))
    L.append("%s 构建时间：%s" % (BULLET, built))
    L.append("%s 编译器：%s" % (BULLET, kv.get("compiler", "g++ (MSYS2 MinGW-w64)")))
    L.append("%s 目标平台：Windows x64" % BULLET)
    dlls = sorted(os.path.basename(f) for f in payload
                  if f.lower().startswith("bin/") and f.lower().endswith(".dll"))
    if dlls:
        L.append("%s 运行期依赖：随包分发 %d 个 DLL 到 bin/（%s）；玩家无需自行安装运行库"
                 % (BULLET, len(dlls), "、".join(dlls)))
    else:
        L.append("%s 运行期依赖：无（纯静态链接，不依赖第三方 DLL）" % BULLET)
    if z == 0:
        ap = applied_patches(os.path.join(vdir, SOURCE_SUB))
        if ap:
            L.append("%s 已应用增量：%s" % (BULLET, "、".join(ap)))
    L.append("")

    # ---- 发布目录结构 ----
    L.append("目录结构")
    L.append("%s installer/  玩家向：install.exe + RELEASE_NOTES.txt + payload/" % BULLET)
    L.append("%s source/     技术向：src/ + docs/ + build.bat + VERSION/TECHNICAL_NOTES/MANIFEST" % BULLET)
    L.append("%s payload/    安装程序写入核心的文件树（目录结构 = 核心内的结构）" % BULLET)
    L.append("")

    # ---- 文件变更 ----
    L.append(SEC_TFILES)
    if kind == "core":
        L.append("%s 完整工程，是核心 %s 的唯一事实基准" % (BULLET, core))
        for sub in ("src", "docs"):
            d = os.path.join(vdir, SOURCE_SUB, sub)
            if os.path.isdir(d):
                cnt = sum(len(fs) for _r, _dd, fs in os.walk(d))
                L.append("%s source/%-8s %3d 个文件" % (BULLET, sub + "/", cnt))
        if os.path.isfile(os.path.join(vdir, SOURCE_SUB, "build.bat")):
            L.append("%s source/build.bat" % BULLET)
        if os.path.isfile(os.path.join(vdir, SOURCE_SUB, PATCHES_NAME)):
            L.append("%s source/%s（已应用增量登记）" % (BULLET, PATCHES_NAME))
    else:
        L.append("%s 相对核心 %s 发生变化的文件，安装后覆盖到核心：" % (BULLET, core))
        for rel in list_files(os.path.join(vdir, SOURCE_SUB), skip_names=SKIP_META):
            full = os.path.join(vdir, SOURCE_SUB, rel)
            L.append("%s   source/%-32s %8d B   crc32=%08X"
                     % (BULLET, rel, os.path.getsize(full), crc32_of(full)))
    L.append("%s 安装载荷（payload）合计 %d 个文件" % (BULLET, len(payload)))
    if os.path.isfile(os.path.join(vdir, INSTALLER_SUB, INSTALLER_EXE)):
        L.append("%s installer/%s  %d B   crc32=%08X"
                 % (BULLET, INSTALLER_EXE,
                    os.path.getsize(os.path.join(vdir, INSTALLER_SUB, INSTALLER_EXE)),
                    crc32_of(os.path.join(vdir, INSTALLER_SUB, INSTALLER_EXE))))
    L.append("")

    # ---- 校验信息 ----
    L.append(SEC_TSUM)
    if os.path.isfile(exe_full):
        L.append("%s installer/payload/%s" % (BULLET, exe_rel))
        L.append("    size   = %d bytes" % os.path.getsize(exe_full))
        L.append("    crc32  = %08X" % crc32_of(exe_full))
        L.append("    sha256 = %s" % sha256_of(exe_full))
    else:
        L.append("%s 本版本不含可执行文件，安装后核心应用仍为原 EXE" % BULLET)
    L.append("%s 全部文件的大小与 CRC32 见 source/%s" % (BULLET, MANIFEST_NAME))
    L.append("")

    # ---- 运行 / 安装方式 ----
    L.append(SEC_TRUN)
    if kind == "core":
        L += _bullets([
            "installer\\install.exe  —— 双击安装（本机没有核心时会新建一份）",
            "核心里 bin\\%s  —— 正常启动" % EXE_NAME,
            "核心里 bin\\%s --autotest 8  —— 自测（脚本化输入，逐秒打印状态）" % EXE_NAME,
            "核心里 bin\\%s --uitest  —— 走一遍主菜单 / 设置页并导出验证帧" % EXE_NAME,
        ])
    else:
        L += _bullets([
            "本版本是增量，先安装到核心再运行",
            "玩家：双击 installer\\install.exe（自动检测本机核心）",
            "开发者：python tools/release/release.py install %d %d %d" % (x, y, z),
            "安装前自动把被覆盖的原文件备份到版本目录 _backup/，可原样回滚",
        ])
    L.append("")

    return _write_lines(os.path.join(vdir, SOURCE_SUB, TECH_NAME), L)


def _strip_bullet(s):
    for p in ("• ", "· ", "-> ", "! ", "+ "):
        if s.startswith(p):
            return s[len(p):].strip()
    if s[:1] in ("•", "·"):
        return s[1:].strip()
    return s


def _is_bullet(s):
    """只认真正的条目前缀，避免把「生成时间: …」这类页脚行当成条目"""
    return s.startswith(("•", "·", "-> ", "! "))


def _parse_existing_notes(path):
    """回读已有发布说明里的条目，刷新时不丢人工内容。
       兼容三种标题：本版（一句话 / 新内容 / 已知问题 / 下一步）、
       过渡版（新功能 / 新内容 …）、最旧版（一、… 七、）。
       返回 (summary, highlights, issues, next)，各自以 | 连接。
    """
    if not os.path.isfile(path):
        return "", "", "", ""
    sm, hl, issues, nxt = [], [], [], []
    mode = None
    with open(path, encoding="utf-8") as f:
        for line in f:
            s = line.rstrip("\n").strip()
            if not s:
                continue
            # 旧版分隔线
            if len(s) >= 8 and (set(s) <= {"-"} or set(s) <= {"="}):
                continue
            # 章节标题
            if s == SEC_SUMMARY:
                mode = "summary"
                continue
            if s in (SEC_HL, "新功能 / 新内容"):
                mode = "hl"
                continue
            if s in (SEC_ISSUES, "已知问题 / 注意事项"):
                mode = "issues"
                continue
            if s in (SEC_NEXT, "下一版本计划"):
                mode = "next"
                continue
            if s in SKIP_HEADS:
                mode = None
                continue
            # 最旧版标题（一、本版本新功能 / 新内容 … 七、下一版本计划）
            if s.startswith(("一、", "二、", "三、", "四、", "五、")):
                mode = "hl" if s.startswith("一、") else None
                continue
            if s.startswith("六、"):
                mode = "issues"
                continue
            if s.startswith("七、"):
                mode = "next"
                continue
            if not mode or not _is_bullet(s):
                continue
            text = _strip_bullet(s)
            if text.startswith("（"):
                continue
            if mode == "summary":
                sm.append(text)
            elif mode == "hl":
                hl.append(text)
            elif mode == "issues":
                issues.append(text)
            elif mode == "next":
                nxt.append(text)
    return "|".join(sm), "|".join(hl), "|".join(issues), "|".join(nxt)


# ---------------------------------------------------------------------------
#  组装一个版本目录
# ---------------------------------------------------------------------------
def build_source_half(vdir):
    """source/ 技术向：完整源码 + 文档 + 构建脚本（核心）"""
    sdst = os.path.join(vdir, SOURCE_SUB)
    for sub in TREE_DIRS:
        s = os.path.join(PROJECT_ROOT, sub)
        d = os.path.join(sdst, sub)
        if not os.path.isdir(s):
            continue
        if os.path.isdir(d):
            shutil.rmtree(d)
        ignore = ("*.o", "*.obj", "*.exe") if sub == "src" else ("shots",)
        shutil.copytree(s, d, ignore=shutil.ignore_patterns(*ignore))
    bsrc = os.path.join(PROJECT_ROOT, "build", "build.bat")
    if os.path.isfile(bsrc):
        shutil.copy2(bsrc, os.path.join(sdst, "build.bat"))


def build_installer_half(vdir, x, y, z, kind):
    """installer/ 玩家向：install.exe + payload/"""
    idir = os.path.join(vdir, INSTALLER_SUB)
    pdir = os.path.join(idir, PAYLOAD_SUB)
    if os.path.isdir(pdir):
        shutil.rmtree(pdir)
    os.makedirs(pdir, exist_ok=True)

    # 1) 可执行文件
    exe = os.path.join(PROJECT_ROOT, "build", EXE_NAME)
    if os.path.isfile(exe):
        dst = os.path.join(pdir, to_payload_path("build/" + EXE_NAME))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(exe, dst)
        log("      payload/bin/%s  (%d bytes)" % (EXE_NAME, os.path.getsize(exe)))
    else:
        log("      [warn] 未找到 build/%s，请先执行 build/build.bat" % EXE_NAME)

    # 1b) 运行期 DLL（assimp 链 + MinGW 运行时）—— 缺任意一个，装完启动即 0xC0000135
    for dll in sorted(glob.glob(os.path.join(PROJECT_ROOT, "build", "*.dll"))):
        name = os.path.basename(dll)
        dst = os.path.join(pdir, "bin", name)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(dll, dst)
        log("      payload/bin/%s  (%d bytes)" % (name, os.path.getsize(dll)))

    # 2) 加密资源（资源管线落地前为空目录，先占位）
    for src_rel, dst_rel in PAYLOAD_ASSET_DIRS.items():
        s = os.path.join(PROJECT_ROOT, src_rel)
        d = os.path.join(pdir, dst_rel)
        if not os.path.isdir(s):
            os.makedirs(d, exist_ok=True)
            continue
        shutil.copytree(s, d, dirs_exist_ok=True)

    # 3) 源码子树也一起装到核心（核心 = 完整源码 + 可运行应用）
    if kind == "core":
        for sub in TREE_DIRS:
            s = os.path.join(PROJECT_ROOT, sub)
            if os.path.isdir(s):
                shutil.copytree(s, os.path.join(pdir, sub), dirs_exist_ok=True,
                                ignore=shutil.ignore_patterns("*.o", "*.obj", "shots"))

    # 4) 安装程序本体
    inst = os.path.join(PROJECT_ROOT, "build", INSTALLER_EXE)
    if os.path.isfile(inst):
        shutil.copy2(inst, os.path.join(idir, INSTALLER_EXE))
        log("      installer/%s  (%d bytes)" % (INSTALLER_EXE, os.path.getsize(inst)))
    else:
        log("      [warn] 未找到 build/%s，请先执行 build/build.bat" % INSTALLER_EXE)
    return pdir


def finalize(vdir, x, y, z, kind, summary, note, issues, nxt):
    """写全部元数据 + 清单"""
    write_version_file(os.path.join(vdir, SOURCE_SUB), x, y, z, kind, summary or note)
    write_release_notes(vdir, x, y, z, kind, summary=summary, note=note,
                        issues=issues, nxt=nxt)
    write_technical_notes(vdir, x, y, z, kind)
    _mf, n = write_manifest(vdir, os.path.join(vdir, SOURCE_SUB, MANIFEST_NAME),
                            manifest_label(vdir, x, y, z))
    return n


def log(msg):
    sys.stdout.write(msg + "\n")
    sys.stdout.flush()


def fail(msg):
    log("[ERROR] " + msg)
    sys.exit(1)


# ---------------------------------------------------------------------------
#  子命令
# ---------------------------------------------------------------------------
def cmd_list(_args):
    if not os.path.isdir(RELEASES_DIR):
        log("(尚未创建任何发布版本)")
        return 0

    log("版本框架根目录: %s" % RELEASES_DIR)
    log("")
    groups = []
    sdir = stage_dir()
    if os.path.isdir(sdir):
        for g in sorted(os.listdir(sdir)):
            gp = os.path.join(sdir, g)
            if not os.path.isdir(gp):
                continue
            versions = [v for v in sorted(os.listdir(gp)) if os.path.isdir(os.path.join(gp, v))]
            groups.append((g, versions))

    for g, versions in groups:
        log("%s/" % g)
        for i, v in enumerate(versions):
            vdir = os.path.join(sdir, g, v)
            kind = "core" if v.endswith(".0") else "incr"
            mark = "└──" if i == len(versions) - 1 else "├──"
            vf = os.path.join(vdir, SOURCE_SUB, VERSION_NAME)
            note = ""
            if os.path.isfile(vf):
                for line in open(vf, encoding="utf-8"):
                    if line.startswith("note="):
                        note = "   # " + line.strip()[5:]
            n = len(payload_files(vdir))
            has_notes = os.path.isfile(os.path.join(vdir, INSTALLER_SUB, NOTES_NAME))
            log("    %s %-14s [%-4s] payload %3d files  %s%s"
                % (mark, v, kind, n, "notes ok" if has_notes else "notes --", note))
        if not versions:
            log("    (空)")

    if not groups:
        log("(尚未创建任何发布版本)")
    return 0


def cmd_new_core(args):
    x, y = args.x, args.y
    vdir = core_app_dir(x, y)

    if os.path.isdir(vdir) and not args.force:
        fail("核心版本已存在: %s  （加 --force 覆盖）" % vdir)
    if not os.path.isdir(os.path.join(PROJECT_ROOT, "src")):
        fail("找不到源码目录: src")

    log("核心版本: %s" % vdir)
    log("")
    log("[1/3] 组装 source/ （完整源码 + 文档 + 构建脚本）")
    build_source_half(vdir)
    log("      source/src, source/docs, source/build.bat")
    log("[2/3] 组装 installer/ （install.exe + payload/）")
    build_installer_half(vdir, x, y, 0, "core")
    log("[3/3] 写元数据")
    n = finalize(vdir, x, y, 0, "core", args.summary, args.note, args.issues, args.next)

    log("")
    log("核心版本已生成: %s  (清单 %d 项)" % (vdir, n))
    log("  installer/  玩家向 —— 双击 install.exe 即可安装")
    log("  source/     技术向 —— 源码 + TECHNICAL_NOTES.txt")
    log("该目录是核心版本 %s%d.%d 的唯一事实基准，增量必须存放在 %s 下。"
        % (STAGE, x, y, core_group_dir(x, y)))
    return 0


def cmd_new_incr(args):
    x, y, z = args.x, args.y, args.z
    if z == 0:
        fail("Z=0 是核心版本，请用 new-core 生成")

    core = core_app_dir(x, y)
    if not os.path.isdir(core):
        fail("核心版本不存在: %s\n"
             "增量必须挂在一个已存在的核心之下，请先执行 new-core %d %d" % (core, x, y))

    if not args.files:
        fail("请至少指定一个文件，例如: new-incr 0 2 1 src/game/player.cpp")

    vdir = version_dir(x, y, z)
    if os.path.isdir(vdir) and not args.force:
        fail("增量版本已存在: %s  （加 --force 覆盖）" % vdir)

    log("增量版本: %s" % vdir)
    log("挂在核心: %s" % core)
    log("")

    sdir = os.path.join(vdir, SOURCE_SUB)
    pdir = os.path.join(vdir, INSTALLER_SUB, PAYLOAD_SUB)

    # 核心的 bin/ 若还没有运行期 DLL，本次增量必须把它们带上，
    # 否则玩家装完增量、EXE 旁边没有 libassimp-6.dll 等 → 启动直接 0xC0000135。
    core_bin = os.path.join(core, INSTALLER_SUB, PAYLOAD_SUB, "bin")
    have = set()
    if os.path.isdir(core_bin):
        have = {n.lower() for n in os.listdir(core_bin)}
    incr_files = list(args.files)
    for dll in sorted(glob.glob(os.path.join(PROJECT_ROOT, "build", "*.dll"))):
        name = os.path.basename(dll)
        if name.lower() not in have:
            incr_files.append("build/" + name)
            log("  [auto] 核心缺运行期 DLL，自动补入: build/%s" % name)

    copied, payload_cnt = 0, 0
    for rel in incr_files:
        rel_norm = rel.replace("\\", "/").lstrip("./")
        src = os.path.join(PROJECT_ROOT, rel_norm)
        if not os.path.isfile(src):
            fail("源文件不存在: %s" % src)

        # 1) 技术向副本：source/<原路径>
        #    DLL 是构建产物（十几 MB 的第三方二进制），只进 payload 的 bin/，不进 source/
        if is_runtime_dll(rel_norm):
            log("  - source/ (skip, dll)   %s" % rel_norm)
        else:
            sout = os.path.join(sdir, rel_norm)
            os.makedirs(os.path.dirname(sout), exist_ok=True)
            shutil.copy2(src, sout)
            log("  + source/%-38s %8d B  crc32=%08X"
                % (rel_norm, os.path.getsize(src), crc32_of(src)))
            copied += 1

        # 2) 玩家向载荷：installer/payload/<核心内路径>
        prel = to_payload_path(rel_norm)
        if prel:
            pout = os.path.join(pdir, prel)
            os.makedirs(os.path.dirname(pout), exist_ok=True)
            shutil.copy2(src, pout)
            if prel != rel_norm:
                log("    -> payload/%s" % prel)
            payload_cnt += 1

    # 增量同样要带安装程序，玩家双击就能装
    inst = os.path.join(PROJECT_ROOT, "build", INSTALLER_EXE)
    if os.path.isfile(inst):
        shutil.copy2(inst, os.path.join(vdir, INSTALLER_SUB, INSTALLER_EXE))
        log("  + installer/%s" % INSTALLER_EXE)
    else:
        log("  [warn] 未找到 build/%s" % INSTALLER_EXE)

    n = finalize(vdir, x, y, z, "incr", args.summary, args.note, args.issues, args.next)

    log("")
    log("增量版本已生成: %s  (%d 个源文件, payload %d 个文件, 清单 %d 项)"
        % (vdir, copied, payload_cnt, n))
    log("安装到核心: python tools/release/release.py install %d %d %d" % (x, y, z))
    return 0


def _apply_half(src_root, dst_root, backup_root, rel_prefix, counters):
    """把 src_root 下的文件覆盖到 dst_root（相对路径一一对应），覆盖前备份"""
    for rel in list_files(src_root, skip_names=SKIP_META):
        full = os.path.join(src_root, rel)
        target = os.path.join(dst_root, rel)
        shown = rel_prefix + rel
        if os.path.isfile(target):
            bpath = os.path.join(backup_root, rel_prefix + rel)
            os.makedirs(os.path.dirname(bpath), exist_ok=True)
            shutil.copy2(target, bpath)
            log("  ~ %-44s (已备份原文件)" % shown)
        else:
            log("  + %-44s (新增)" % shown)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copy2(full, target)
        counters[0] += 1


def cmd_install(args):
    x, y, z = args.x, args.y, args.z
    if z == 0:
        fail("核心版本无需安装")

    core = core_app_dir(x, y)
    incr = version_dir(x, y, z)
    if not os.path.isdir(core):
        fail("核心版本不存在: %s" % core)
    if not os.path.isdir(incr):
        fail("增量版本不存在: %s" % incr)

    backup_root = os.path.join(incr, "_backup")
    if os.path.isdir(backup_root):
        shutil.rmtree(backup_root)

    log("把 %s 安装到核心 %s" % (os.path.basename(incr), os.path.basename(core)))
    log("  核心目录: %s" % core)
    log("  备份目录: %s" % backup_root)
    log("")

    counters = [0]
    log("[payload] 覆盖到核心的 installer/payload/")
    _apply_half(os.path.join(incr, INSTALLER_SUB, PAYLOAD_SUB),
                os.path.join(core, INSTALLER_SUB, PAYLOAD_SUB),
                backup_root, "", counters)

    log("[source]  覆盖到核心的 source/")
    _apply_half(os.path.join(incr, SOURCE_SUB),
                os.path.join(core, SOURCE_SUB),
                backup_root, "source/", counters)

    # 记录已应用的补丁（同一版本只登记一次，重复安装不刷屏）
    applied = os.path.join(core, SOURCE_SUB, PATCHES_NAME)
    ver = "%s%d.%d.%d" % (STAGE, x, y, z)
    os.makedirs(os.path.dirname(applied), exist_ok=True)
    if not os.path.isfile(applied):
        with open(applied, "w", encoding="utf-8", newline="\n") as f:
            f.write("# 已应用到本核心的增量版本\n")
    if ver in applied_patches(os.path.join(core, SOURCE_SUB)):
        log("  (%s 已在 PATCHES.txt 登记过，不重复记录)" % ver)
    else:
        with open(applied, "a", encoding="utf-8", newline="\n") as f:
            f.write("%s\t%s\n" % (ver, datetime.now().strftime("%Y-%m-%d %H:%M:%S")))

    # 核心内容已变化 -> 刷新核心的发布说明与清单（保留人工写的条目）
    sm, hl, iss, nx = _parse_existing_notes(os.path.join(core, INSTALLER_SUB, NOTES_NAME))
    write_release_notes(core, x, y, 0, "core", summary=sm, note=hl, issues=iss, nxt=nx)
    write_technical_notes(core, x, y, 0, "core")
    write_manifest(core, os.path.join(core, SOURCE_SUB, MANIFEST_NAME),
                   manifest_label(core, x, y, 0))

    log("")
    log("安装完成: %d 个文件写入核心。回滚请从 %s 取回原文件。" % (counters[0], backup_root))
    return 0


def cmd_notes(args):
    x, y = args.x, args.y
    group = core_group_dir(x, y)
    if not os.path.isdir(group):
        fail("核心版本组不存在: %s" % group)

    if args.z is None:
        targets = [z for z in range(0, 100) if os.path.isdir(version_dir(x, y, z))]
        if not targets:
            fail("该核心组下没有任何版本目录: %s" % group)
    else:
        targets = [args.z]
        if not os.path.isdir(version_dir(x, y, args.z)):
            fail("版本目录不存在: %s" % version_dir(x, y, args.z))

    log("生成发布说明: %s" % group)
    log("")
    for z in targets:
        vdir = version_dir(x, y, z)
        notes_path = os.path.join(vdir, INSTALLER_SUB, NOTES_NAME)
        if os.path.isfile(notes_path) and not args.force:
            log("  [skip] %-12s 已存在 %s（用 --force 覆盖）"
                % (os.path.basename(vdir), NOTES_NAME))
            continue
        kind = "core" if z == 0 else "incr"
        summary, note, iss, nx = args.summary, args.note, args.issues, args.next
        if args.keep_manual:
            old_sm, old_hl, old_iss, old_nx = _parse_existing_notes(notes_path)
            summary = summary or old_sm
            note = note or old_hl
            iss = iss or old_iss
            nx = nx or old_nx
        write_release_notes(vdir, x, y, z, kind, summary=summary, note=note,
                            issues=iss, nxt=nx, date=args.date)
        write_technical_notes(vdir, x, y, z, kind)
        _mf, n = write_manifest(vdir, os.path.join(vdir, SOURCE_SUB, MANIFEST_NAME),
                                manifest_label(vdir, x, y, z))
        log("  [ok]   %-12s 写出 installer/%s + source/%s  (清单 %d 项)"
            % (os.path.basename(vdir), NOTES_NAME, TECH_NAME, n))
    log("")
    log("完成。分发前建议执行 verify 复核。")
    return 0


def cmd_verify(_args):
    log("校验版本框架: %s" % RELEASES_DIR)
    log("")
    problems = 0
    sdir = stage_dir()
    if not os.path.isdir(sdir):
        log("(尚未创建任何发布版本)")
        return 0

    for group in sorted(os.listdir(sdir)):
        gp = os.path.join(sdir, group)
        if not os.path.isdir(gp):
            continue

        prefix = STAGE
        versions = sorted(v for v in os.listdir(gp) if os.path.isdir(os.path.join(gp, v)))

        core_name, core_dir = None, None
        for v in versions:
            if v.endswith(".0"):
                core_name = v
                core_dir = os.path.join(gp, v)

        if core_name is None:
            log("  [!] %s 缺少核心版本（%sX.Y.0）" % (group, prefix))
            problems += 1

        for v in versions:
            vdir = os.path.join(gp, v)
            is_core = v.endswith(".0")

            # 顶层只允许 installer / source（增量还有 _backup）
            allowed = {INSTALLER_SUB, SOURCE_SUB, "_backup"}
            stray = [n for n in os.listdir(vdir) if n not in allowed]
            if stray:
                log("  [!] %-12s 顶层出现不该有的条目: %s" % (v, ", ".join(sorted(stray))))
                problems += 1

            has_src = os.path.isdir(os.path.join(vdir, SOURCE_SUB, "src"))
            has_exe = os.path.isfile(os.path.join(vdir, INSTALLER_SUB, PAYLOAD_SUB, "bin", EXE_NAME))
            has_inst = os.path.isfile(os.path.join(vdir, INSTALLER_SUB, INSTALLER_EXE))
            has_notes = os.path.isfile(os.path.join(vdir, INSTALLER_SUB, NOTES_NAME))
            has_tech = os.path.isfile(os.path.join(vdir, SOURCE_SUB, TECH_NAME))
            has_man = os.path.isfile(os.path.join(vdir, SOURCE_SUB, MANIFEST_NAME))
            n_pay = len(payload_files(vdir))

            if is_core:
                ok = has_src and has_exe and has_inst and has_notes and has_tech and has_man
                log("  [%s] %-12s 核心: 源码=%s 应用=%s 安装程序=%s 说明=%s/%s 清单=%s 载荷 %d"
                    % ("OK" if ok else "!!", v, has_src, has_exe, has_inst,
                       has_notes, has_tech, has_man, n_pay))
                if not ok:
                    problems += 1
            else:
                ok = has_inst and has_notes and has_tech and has_man and core_name
                log("  [%s] %-12s 增量: 挂靠核心=%s 安装程序=%s 说明=%s/%s 载荷 %d"
                    % ("OK" if ok else "!!", v, core_name or "缺失",
                       has_inst, has_notes, has_tech, n_pay))
                if not ok:
                    problems += 1

            # payload 里不该出现元数据
            bad = [p for p in payload_files(vdir)
                   if os.path.basename(p) in (VERSION_NAME, NOTES_NAME, TECH_NAME, MANIFEST_NAME)]
            if bad:
                log("  [!] %-12s payload 混入元数据: %s" % (v, ", ".join(bad)))
                problems += 1

        # 核心里登记的增量必须都存在
        if core_dir:
            for pv in applied_patches(os.path.join(core_dir, SOURCE_SUB)):
                if not os.path.isdir(os.path.join(gp, pv)):
                    log("  [!] 核心 %s 登记了增量 %s，但该版本目录不存在" % (core_name, pv))
                    problems += 1

    log("")
    log("校验完成: %s" % ("全部符合版本框架" if problems == 0 else "发现 %d 处问题" % problems))
    return 0 if problems == 0 else 1


# ---------------------------------------------------------------------------
def main():
    p = argparse.ArgumentParser(
        prog="release.py",
        description="border_task 版本发布工具（核心 X.Y.0 全量源码 / 增量 X.Y.Z 挂核心）",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__)
    sub = p.add_subparsers(dest="cmd")

    sp = sub.add_parser("list", help="列出所有已发布版本")
    sp.set_defaults(func=cmd_list)

    sp = sub.add_parser("new-core", help="生成核心版本 alphaX.Y.0（完整源码 + 应用 + 安装程序）")
    sp.add_argument("x", type=int)
    sp.add_argument("y", type=int)
    sp.add_argument("--summary", default="", help="一句话说明（玩家向），多条用 | 分隔")
    sp.add_argument("--note", default="", help="本版本新内容（玩家向），多条用 | 分隔")
    sp.add_argument("--issues", default="", help="已知问题，多条用 | 分隔")
    sp.add_argument("--next", default="", help="[已停用] 下一步计划不再写进更新日志，此项被忽略")
    sp.add_argument("--force", action="store_true")
    sp.set_defaults(func=cmd_new_core)

    sp = sub.add_parser("new-incr", help="生成增量版本 alphaX.Y.Z")
    sp.add_argument("x", type=int)
    sp.add_argument("y", type=int)
    sp.add_argument("z", type=int)
    sp.add_argument("files", nargs="*", help="相对工程根目录的文件路径")
    sp.add_argument("--summary", default="", help="一句话说明（玩家向），多条用 | 分隔")
    sp.add_argument("--note", default="", help="本版本新内容（玩家向），多条用 | 分隔")
    sp.add_argument("--issues", default="", help="已知问题，多条用 | 分隔")
    sp.add_argument("--next", default="", help="[已停用] 下一步计划不再写进更新日志，此项被忽略")
    sp.add_argument("--force", action="store_true")
    sp.set_defaults(func=cmd_new_incr)

    sp = sub.add_parser("install", help="把增量安装到核心版本目录（覆盖前自动备份）")
    sp.add_argument("x", type=int)
    sp.add_argument("y", type=int)
    sp.add_argument("z", type=int)
    sp.set_defaults(func=cmd_install)

    sp = sub.add_parser("notes", help="生成 / 刷新发布说明（installer/ + source/）")
    sp.add_argument("x", type=int)
    sp.add_argument("y", type=int)
    sp.add_argument("z", type=int, nargs="?", default=None,
                    help="省略则处理该核心组下的全部版本")
    sp.add_argument("--summary", default="", help="一句话说明（玩家向），多条用 | 分隔")
    sp.add_argument("--note", default="", help="本版本新内容（玩家向），多条用 | 分隔")
    sp.add_argument("--issues", default="", help="已知问题，多条用 | 分隔")
    sp.add_argument("--next", default="", help="[已停用] 下一步计划不再写进更新日志，此项被忽略")
    sp.add_argument("--date", default="", help="覆盖发布日期（YYYY-MM-DD）")
    sp.add_argument("--keep-manual", action="store_true",
                    help="保留原发布说明里的一句话 / 新内容 / 已知问题 / 下一步")
    sp.add_argument("--force", action="store_true", help="覆盖已存在的 RELEASE_NOTES.txt")
    sp.set_defaults(func=cmd_notes)

    sp = sub.add_parser("verify", help="校验发布目录是否符合版本框架")
    sp.set_defaults(func=cmd_verify)

    args = p.parse_args()
    if not getattr(args, "func", None):
        p.print_help()
        return 1
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
