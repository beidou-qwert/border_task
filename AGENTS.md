# AGENTS.md —— 项目状态速查（给接手的 AI agent 用）

> **这份文件的用途**：你读完这一页，就不用再花半小时考古。
> **生成时间**：2026-10-18。**所有数据来自磁盘实测**（git / 源码 / 构建产物 / 自测运行），不是记忆或传闻。
> **维护约定**：每次发版或结构变更后更新本文件；不确定的事实宁可标「未核实」，不要写猜的。

---

## 0. 三十秒速览

| 项 | 值 |
|---|---|
| 项目名 | **FURROW（犁沟）** —— 旧名 TarsisProtocol / BORDER TASK，**旧版本不改名** |
| 类型 | **开放世界沙盒**（创造 / 生存双模式、游侠 / 平民 / 领袖三身份、无主线），非方块、低多边形 |
| 工程根目录 | **`D:\border_task`** |
| ⚠️ 别认错目录 | 项目只在 `D:\border_task`。`D:\game\WorkBuddy\2026-09-06-15-57-23` 里的 `game/` 是 2026-09-13 的化石，别碰 |
| 技术路线 | **C++17 从零裸写**，Win32 + OpenGL 3.3 core，**禁用任何商业引擎** |
| 工具链 | MSYS2 MinGW-w64 `g++ 16.x`，`-std=c++17 -O2 -static` |
| 当前版本 | **alpha0.2.3**（核心版本 **alpha0.2**） |
| 源码规模 | 44 个 `.cpp/.h`，约 4950 行（2026-10-18 实测） |
| Git | 分支 `main`，5 个提交，标签 `alpha0.2.2` / `core-alpha0.2` |
| 最近构建 | `build/border_task.exe`（2026-10-18），自测 `exit=0`，174~221 fps |
| 工作区状态 | 🟢 **已清理**：忽略规则已恢复，编译/发布产物全部排除（见 §7） |

---

## 1. 这是什么项目

一个**完全自研引擎**的 Windows 桌面游戏。架构宪法是 `docs/words/技术架构设计文档.docx`（原在根目录，2026-10-07 前后被移进 `docs/words/`）。

核心特征：
- 渲染：Win32 窗口 + OpenGL 3.3 core，**自声明 `PFNGL*` 函数指针**（`GL/gl.h` 只到 1.1）
- 模型：Assimp 6 动态库，**只走 C 接口**（`aiImportFile`），封装在 `src/resource/model_loader.*`
- 贴图解码：GDI+（系统自带 `gdiplus.dll`），**不支持 EXR**
- 物理：自写静态 AABB，**过渡实现**，不是最终方案
- 联机：规划中（房主权威 Listen-Server，客户端零信任），**尚未实现**
- 脚本 / 加密包（TPK）：规划中，**尚未实现**
- 场景：alpha0.2.3 起由 Kenney 工厂套件搭出 12m × 8m 厂房（门洞 + 高窗）与场地外墙；
  旧的纯色盒子房子已移除，`rock_face_02` 石头已弃用

**玩法定位（2026-10-18 用户口径，已替代旧的「FPS 搜打撤」）**：
开放世界草原废土 + 创造/生存双模式 + 游侠/平民/领袖三身份 + 25m 区块与后台事件结算 +
模块化建筑（完好/发展中/废弃三态）+ NPC 本地 LLM 对话与「阿尔茨海默式」记忆归档（规划 llama.cpp + Qwen2.5-1.5B）。
⚠️ 这套新设计稿**尚未写入 `docs/`**，`docs/游戏设计文档.md` 仍是旧的「背景 + 待决项」版本。
实现层当前只做到「第一人称移动 + 4 个追击敌人 + 3 块石头 + 菜单」，上面这些**全部未落地**。

---

## 2. 构建与运行

### 2.1 编译（本环境唯一可行方式）

`build/build.bat` 在 agent 环境里**跑不了**（`cmd.exe` 被安全策略挡）。必须在 Bash 里直接调 `g++`：

```bash
export PATH="/c/msys64/mingw64/bin:$PATH"
cd /d/border_task
R="D:/border_task"
SRC="$R/src/core/main.cpp $R/src/core/config.cpp $R/src/core/audio.cpp $R/src/core/paths.cpp \
$R/src/render/gl_api.cpp $R/src/render/window.cpp $R/src/render/renderer.cpp \
$R/src/render/ui_renderer.cpp $R/src/render/uigfx.cpp $R/src/render/font.cpp \
$R/src/render/texture.cpp $R/src/render/mesh.cpp \
$R/src/resource/model_loader.cpp $R/src/resource/image_loader.cpp \
$R/src/physics/physics.cpp $R/src/game/world.cpp $R/src/game/player.cpp \
$R/src/game/enemy.cpp $R/src/game/game.cpp $R/src/ui/shell.cpp"

g++ -std=c++17 -O2 -static -Wall -Wextra $SRC -o "build/border_task.exe" \
    -lopengl32 -lgdi32 -luser32 -lwinmm -lgdiplus \
    "C:/msys64/mingw64/lib/libassimp.dll.a"
```

**为什么 assimp 要写完整路径**：MSYS2 只提供 `libassimp.dll.a`（没有 `libassimp.a`），
`-static` 下 `-lassimp` 找不到它。写完整路径是唯一解。

**安装程序**（改了 `tools/installer/installer.cpp` 才需要重编）：

```bash
g++ -std=c++17 -O2 -static -Wall -Wextra -mwindows -municode \
    "tools/installer/installer.cpp" -o "build/install.exe" \
    -luser32 -lgdi32 -ladvapi32 -lshell32 -lole32
```

### 2.2 运行期 7 个 DLL（漏一个直接 `0xC0000135`，零提示）

```
libassimp-6.dll   libminizip-1.dll   zlib1.dll   libbz2-1.dll
libstdc++-6.dll   libgcc_s_seh-1.dll   libwinpthread-1.dll
```

- Assimp 是**两层依赖**：`libassimp-6 → libminizip-1 → libbz2-1`。
  `ldd` 只查一层，**必须递归查**。
- 主 EXE 仍是 `-static`（libstdc++/libgcc 进 EXE），这两者不矛盾。

### 2.3 自测（改完必跑）

```bash
cd /d/border_task/build
./border_task.exe --autotest 3          # 无头跑 3 秒
./border_task.exe --uitest              # 走一遍 UI
./border_task.exe --autotest 2 --shots 1,2 --shotdir /some/dir   # 出截图
```

**健康基线**（2026-10-18 构建，alpha0.2.3）：
```
version    : alpha0.2.3   (core version: alpha0.2)
GL version : 3.3.0
props ready: 16 model(s), 191 instance(s), 15256 tris total, 24 collision box(es)
world 'alpha-0.2 factory yard' ready: 24 collision box(es), 4 enemies, 191 props (15256 tris)
bye.        exit=0
```
**当前启动无 WARN / ERR**（岩石贴图告警随石头模型弃用一并消失）。
FPS 实测 174~221（1280×720，24 个碰撞盒 + 191 个模型实例）。

---

## 3. 代码地图

| 目录 | 文件数 | 职责 |
|---|---|---|
| `src/core/` | 8 | `main.cpp`(484) 生命周期与主循环、`config` 配置、`audio` 音频、**`paths` 资源根解析（锚定 EXE 位置，不跟 cwd 走）**、`version.h` 版本号、`log` 日志、`input` 输入、`math3d` 向量/矩阵 |
| `src/render/` | 12 | `window` Win32+GL 上下文、`gl_api` 函数指针加载、`renderer` 顶点色图元批次、`ui_renderer` 2D UI 批次、`uigfx` UI 图形、`font` **GDI 点阵字体**、`texture` 纹理、`mesh` 带光照的模型网格、`camera` |
| `src/resource/` | 4 | `model_loader` **Assimp C 接口封装**、`image_loader` GDI+ 解码 |
| `src/physics/` | 2 | 静态 AABB + 玩家碰撞（**过渡实现，别在这上面堆功能**） |
| `src/game/` | 8 | `world` 场景与静态盒注册、`player` 玩家、`enemy` 敌人、`game` 装配与道具摆放 |
| `src/ui/` | 2 | `shell.cpp`(465) 主菜单 / 设置 / 全屏 UI 状态机 |
| `src/network/` `src/script/` | 0 | **只有 `.gitkeep` 的空占位**，未实现 |

**已知别扭之处（有意保留，别顺手重构）**：
- `window.*` 放在 `render/` 下，而非独立平台层。
- `renderer`（图元批次）与 `mesh`（模型）是两套独立着色器，不是统一管线。

---

## 4. 版本与发布体系

### 4.1 版本号（三段式 `X.Y.Z`）

- **`X.Y` = 核心版本 = 联机兼容的唯一判定**；Z 忽略。
- `Y+1`：重大机制 / 协议变更 / 新系统。
- `Z+1`：功能迭代 / 热修 / 文档。
- 阶段：`alpha → beta → Official(1.0.0 起)`。
- **每次发增量必须把 `src/core/version.h` 一起放进增量**，否则装完仍报旧版本号。

### 4.2 发布目录（红线）

```
releases/<阶段>/<阶段X.Y>/<阶段X.Y.Z>/
├── installer/          install.exe + RELEASE_NOTES.txt + payload/
└── source/             源码 + docs/ + build.bat + TECHNICAL_NOTES/VERSION/MANIFEST/PATCHES.txt
```
- **版本目录顶层只允许 `installer/` 和 `source/` 两个子目录**（增量版本可多一个 `_backup/`）。
  多出任何东西 `release.py verify` 直接报错。
- `X.Y.0` = 核心（完整源码 + 应用）；`X.Y.1+` = 增量。

### 4.3 发布工具

```bash
python tools/release/release.py list
python tools/release/release.py new-core <X> <Y> <Z>
python tools/release/release.py new-incr <X> <Y> <Z> [--files a b c] [--force]
python tools/release/release.py install  <X> <Y> <Z>
python tools/release/release.py notes    <X> <Y> <Z> --summary ... --note ... --issues ...
python tools/release/release.py verify
```

- 文案多条目用 `|` 分隔。
- **`--next` 已停用**：更新日志从 alpha0.2.3 起不再有「下一步」段（alpha0.2.2 及以前保留原样）。
- `RELEASE_NOTES.txt` 格式：**第 1 行版本号、第 2 行日期**，条目 `•` 顶格，**玩家向禁技术名词**。
- `new-incr` 会自动把 `build/*.dll` 补进 `payload/bin/`（核心 `bin/` 缺哪些补哪些），DLL **只进载荷、不进 `source/`**。

### 4.4 安装程序行为

- 自动检测本机核心：注册表 `HKCU\Software\border_task` → 默认 `%LOCALAPPDATA%\Programs\border_task\bin\`
- 核心包无核心也能装；**增量包无核心拒绝**（退出码 2）
- 覆盖前备份到 `_backup\<版本>\`
- **图形界面选目录会自动下钻一层**：选 `D:\Games` → 实际装到 `D:\Games\border_task`（幂等）
- **`--target` 保持原样，绝不追加**（自动化自测依赖精确落点）
- 诊断：`install.exe --resolve <dir>`，结果写 `install.log`

---

## 5. 资产管线

```
assets/source/        原始素材（人工查看 + 版本管理，原样存档）
      │  assimp export -f gltf2
      ▼
assets/normalized/    打包与运行期输入（贴图引用保留相对路径）
```

- **打包映射必须保持层级**：`assets/normalized` → 装成 `assets/normalized`。
  剥掉 `normalized` 这一层会导致运行期拼不出路径，**模型静默不加载**。
- 验证法：拷到**干净空目录**里跑自测（在原工程跑会被 cwd 探测到的 `assets/` 掩盖）。
- 顶点格式：`ModelVertex{ pos, normal, uv }`；着色器 = 平行光 + 半球环境光。
- **Kenney 套件目前是 OBJ 直读**（`assets/normalized/models/kenney_factory/*.obj` + 共享
  `Textures/colormap.png`）。这是临时方案：工程内没有 `assimp` 命令行，
  `tools/mesh_normalize/` 仍为空占位，无法批量转 glTF。**不要把它当成管线的最终形态。**
- `rock_face_02` 自 alpha0.2.3 起**已弃用**（不载入、不摆放），资产仍留在磁盘待清理。

---

## 6. 铁律（违反即返工）

1. **中文优先**：凡「给人看」的内容一律中文 —— 提交正文、标签注解、文档、注释、作者名。
   **机器标识符保留 ASCII**：类型前缀 `chore:/feat:`、分支 `main`、标签 `alpha0.2.2`、文件名。
   判据：**「中文化会不会让它坏掉」**。
2. **技术设计以宪法为准**：`docs/words/技术架构设计文档.docx`。
   `docs/游戏设计文档.md` 只贡献**世界观 / 内容设定**，里面提到的 Web3D / Bevy 等技术选型**已作废**。
3. **允许动态库**（2026-10-03 用户明确）：主 EXE 保持 `-static`，第三方库走 DLL 没问题。
   **不要再引用「零第三方 DLL」这条旧约束**。
4. **禁止引入商业引擎**（Unity / Unreal / Godot），禁止建议「换引擎重写」。
5. **发布目录结构红线**：版本目录顶层只有 `installer/` + `source/`。
6. **玩家向文案禁技术名词**（不写 DLL / OpenGL / 缓冲区之类）。
7. **物理层禁止堆功能**：AABB 是过渡实现，未来换 Bullet 时全部作废。

---

## 7. 🟢 工作区卫生（2026-10-18 已修复）

> 历史问题：曾有 4 个已跟踪文件被删除，其中 `.gitignore` 一没，`build/*.exe`、7 个 DLL（约 13 MB）、
> `releases/**/payload` 全部变成未跟踪，下一次 `git add -A` 会把它们全提交进去；
> `.gitattributes` 一没，本机 `core.autocrlf=true` 下 `.bin` / 贴图 / DLL 可能被行尾转换**永久损坏**。
> **现已全部恢复，不要再删这两个文件。**

### 7.1 已完成的处理

| 项 | 处理 |
|---|---|
| `.gitignore` | ✅ 从 HEAD 恢复原文，并补 `bin/`、`shots/` 两条规则（`shots/` 是 `--uitest` 默认截图落点） |
| `.gitattributes` | ✅ 从 HEAD 恢复原文；已验证 `.bin`/`.docx` 为 binary、`.gltf` 为 text/lf |
| `third_party/.gitkeep` | ✅ 恢复 |
| `技术架构设计文档.docx` | ✅ 移动已入索引（`docs/words/`），提交时会识别为重命名，宪法不会丢 |
| `build/shots/` | ✅ 自测临时截图已清理 |
| `bin/`（build 的完整副本） | ✅ 已不存在；仍保留忽略规则防复发 |

### 7.2 当前剩余未提交项（均属正常待入库内容）

| 项 | 处理建议 |
|---|---|
| `AGENTS.md`（本文件） | 纯文本，入库 |
| `assets/.gitkeep` | 入库 |
| `assets/source/models/kenney_factory-kit_3.0/`（434 文件） | **必须入库**（CC0 素材，不可再生）；其中 17 个模块已接入（见 §5、§8-4） |
| `docs/网站与分发规划.md`（已修改） | 入库 |

### 7.3 自检方法

```bash
git status --short                                      # 不应再出现 build/*.exe、*.dll、payload/、__pycache__/
git check-ignore -v build/border_task.exe               # 应命中 build/*.exe
git check-attr -a assets/normalized/models/rock_face_02/rock_face_02.bin   # 应 binary: set
```

> `assets/**` **必须保留在仓库里** —— 那是 CC0 素材，重新获取很麻烦，属于不可再生资源。

---

## 8. 未决事项（截至 2026-10-18）

| # | 事项 | 状态 |
|---|---|---|
| 1 | `rock_face_02` 石头模型 | **已弃用**（alpha0.2.3）。不再载入，缺贴图告警随之消失；资产仍留在磁盘，是否删除待用户确认 |
| 2 | 域名 `furrow.eu.org` | EU.org 账号注册中。**DNS 供应商未定**：ClouDNS 反复建区失败已弃用；HE (`dns.he.net`) 按 IP 拦截（国内需加速器 → 出口变机房 IP → 触发反滥用）已弃用。候选：**DNSPod / 腾讯云**（国内直连 200，需实名） |
| 3 | 网站 `web/` | **尚未创建**。规划见 `docs/网站与分发规划.md`（四层：域名 → DNS → Cloudflare Pages → 安装程序联网拉包） |
| 4 | Kenney 工厂套件 434 文件 | **部分接入**：17 个模块进了 `assets/normalized/models/kenney_factory/`（alpha0.2.3） |
| 5 | TPK 加密资源包 | **未实现**。`tools/packer/` 只有 `.gitkeep`。当前发布是明文 payload |
| 6 | 联机 / Lua 脚本 | **未实现**。`src/network/`、`src/script/` 为空目录 |
| 7 | `.gitignore` / `.gitattributes` 恢复 | ✅ **已完成**（2026-10-18，见 §7） |
| 8 | 新玩法定位设计稿（开放世界沙盒 + 区块模拟 + NPC LLM 对话） | 仅存在于 2026-10-18 会话中，**尚未写入 `docs/`**；`docs/游戏设计文档.md` 仍是旧版 |
| 9 | NPC 对话系统（llama.cpp + Qwen2.5-1.5B GGUF） | **未实现**。无进程管理、无 `npcs/<id>/identity.md`、无记忆压缩与区块同步逻辑 |
| 10 | Kenney 套件归一化 | **临时直读 OBJ**。`tools/mesh_normalize/` 仍为空，批量转 glTF 待做 |

---

## 9. 文档索引

| 文件 | 内容 |
|---|---|
| `docs/words/技术架构设计文档.docx` | **宪法**。技术选型、模块边界、发布体系。与任何文档冲突时以它为准 |
| `docs/游戏设计文档.md` | 世界观 / 内容设定（草原废土、三身份、区块系统）。**技术选型部分已作废** |
| `docs/版本发布规范.md` | 版本号规则、发布目录结构 |
| `docs/Git操作指南.md` | 分区、提交信息前缀、标签、发版全流程、后悔药 |
| `docs/网站与分发规划.md` | 域名 / DNS / 托管四层规划，含 EU.org 填表卡与踩坑记录 |
| `docs/开发变更记录.md` | **每次改动必须追加**：目标、文件级明细、验证结果、遗留项 |
| `engine/`（14 篇） | **引擎内部资料**：架构总览、7 个子系统、编码规范、12 条 ADR、构建工具链、术语表。**不放代码源文件，也不进发布包** |

---

## 10. 给 agent 的操作禁忌

- ❌ 不要在 `D:\game\WorkBuddy\...` 那个工作区里找项目 —— 项目在 `D:\border_task`。
- ❌ 不要在恢复 `.gitignore` 之前跑 `git add -A`。
- ❌ 不要「顺手重构」`src/render/window.*` 的位置或统一两套着色器 —— 那是有意为之。
- ❌ 不要在没有 `install.exe --resolve` 验证的情况下改安装器的路径逻辑。
- ❌ 不要把 `engine/` 塞进发布包（`release.py` 的 `TREE_DIRS` 只有 `src` + `docs`）。
- ❌ 不要提交二进制（EXE / DLL / `.bin` / 4K 贴图），也不要删除 `assets/source/`。
- ✅ 改完代码**必须跑 `--autotest`**，并对比 §2.3 的健康基线（24 碰撞盒 / 4 敌人 / 191 道具 / 15256 三角）。
- ✅ 任何改动都要在同一次提交里追加 `docs/开发变更记录.md`（用户 2026-10-18 明确要求）。
- ✅ 动版本号就同时更新 `version.h` 并把它放进增量。
