# Git 操作指南 · border_task

> 用途：把「代码提交」和「版本发布」这两件事绑在一起。看完这一份，你就能用 Git 管理
> alpha → beta → official 的全过程，并且随时能回答「alpha0.2.2 那版到底改了啥」。

---

## ★ 规则先行：中文优先

**凡是给人看的内容，一律带中文。** 这条是项目铁律，所以放在最前面。

| 类别 | 规则 | 实例 |
|---|---|---|
| 提交信息正文 | **全中文** | `chore: 建立仓库基线（alpha0.2.2 状态）` |
| 标签注解 | **全中文** | `训练场摆放 3 块岩石，玩家不能穿过` |
| 作者名 | 单语 | `BORDER TASK <elxiaochao0204@outlook.com>` |
| 文档 / 代码注释 | **全中文** | 本文件 |

**唯一的英文例外**，以及它们为什么必须例外：

| 例外 | 为什么 |
|---|---|
| 类型前缀 `chore: / feat: / fix:` | **机器约定**，工具靠它分类。中文对照表见 §6。它只占几个字母，后面全是中文 |
| 分支名 `main` / `core/0.2` | **机器标识符**。中文分支名会在远程仓库、CI、各类工具链上炸掉 |
| 标签名 `alpha0.2.2` | 版本号本身，是版本体系的**唯一键**，翻译了就不是版本号了 |
| 文件名 / 代码标识符 | 同上，都是机器标识符 |

一句话：**机器读的用 ASCII，人读的用中文。**
拿不准某个东西算哪边，就问一句「中文化会不会让它坏掉」——不会坏，就该用中文。

---

## 0. 本机现状（先对一遍，别重复劳动）

| 项 | 现状 |
|---|---|
| Git 版本 | `2.56.0.windows.1`（Git for Windows，装在 `C:\Program Files\Git`，已在系统 PATH） |
| 仓库位置 | `D:\border_task` |
| 主分支 | `main`，**已有提交历史**（基线提交 `24b040d`，2026-10-07） |
| 已设配置 | `core.quotepath=false`、`core.longpaths=true`、`init.defaultBranch=main`、`core.editor=code --wait` |
| 提交身份 | **仓库级**（`--local`）：`BORDER TASK <elxiaochao0204@outlook.com>`。全局身份仍为空，不污染其他项目 |
| 已有标签 | `alpha0.2.2`、`alpha0.2.3`、`alpha0.2.4`、`alpha0.2.5`、`core-alpha0.2` |

> ℹ️ 本机 VS Code **已于 2026-10 重装成功**：`Code.exe` 回归、`new_Code.exe` 消失、
> `code` 命令已上 PATH。所以 `core.editor` 现在可以放心设成 `code --wait`
> —— **`--wait` 必须带**，否则 Git 不等你关编辑器就继续跑了。
> 旧版本里「`code` 命令不可用 / VS Code 是坏的」的记录**已作废**。

`.gitignore` 已排除：编译产物（`build/*.exe`、以及 7 个运行期 DLL —— 那批约 13 MB）、
`release.py` 生成的副本（`releases/**/installer/payload/`、`releases/**/source/{src,docs,build,assets}/`）、
`releases/**/_backup/`、`docs/shots/`，以及 Python 字节码缓存（`__pycache__/`、`*.pyc`）。

实测首次提交纳入 **106 个文件 / 约 3.84 MB**，其中大头是 `assets/` 里的模型与贴图。
**素材要留在仓库里**：那些是从 Poly Haven 下的 CC0 资源，重新获取很麻烦，属于「不可再生」的东西。

> 2026-10-03 补了两个漏网的规则：`build/*.dll`（原本会把 13 MB 第三方二进制提交进去）
> 和 `releases/**/source/assets/`（发布包里的资源副本）。改之前首次提交是 103 个文件 / 约 17 MB。
> 2026-10-07 又抓到一个：`tools/release/__pycache__/*.pyc`（跑一次 `release.py` 就生成），
> 已挡掉。同时新增 `.gitattributes` 声明行尾与二进制类型。

---

## 1. 初始化（已完成 · 2026-10-07）

```bash
# 身份：只写本仓库，不动全局
git config --local user.name  "BORDER TASK"
git config --local user.email "elxiaochao0204@outlook.com"

# 编辑器（VS Code 重装后已可用）
git config --global core.editor "code --wait"

# 首次提交
git add -A
git commit -F <消息文件>          # 多行消息用文件，避免行尾/编码被 shell 改动

# 打标签
git tag -a alpha0.2.2    -m "训练场摆放 3 块岩石（可阻挡通行），模型导入打通"
git tag -a core-alpha0.2 -m "追溯标记：本仓库承载的核心版本为 alpha0.2（联机兼容基线）"
```

### 为什么只有两个标签

仓库是**从 alpha0.2.2 的状态**开始记录历史的，`alpha0.1.0 ~ alpha0.2.1`
**没有独立提交**。给它们打标签只会让 `git diff alpha0.2.1 alpha0.2.2` **返回空白**——
那看起来像「这两版什么都没改」，是个比没有标签更坏的陷阱。所以不给它们假标签。

真想留个可点击的书签，就明确写上「无独立历史」再补：

```bash
git tag -a alpha0.1.0 -m "历史书签：无独立提交历史，仅作索引" 24b040d
```

### 身份定了还能改吗

| 情况 | 做法 | 代价 |
|---|---|---|
| **还没推远程**（当前） | 改配置 + `git commit --amend --reset-author` | 零 |
| 已推远程，只改以后的提交 | 改配置即可 | 零 |
| 已推远程，要改历史提交 | `git filter-repo` 重写历史 | 大 —— 所有人得重克隆 |

**所以身份必须在首次提交之前定死。** 这正是「先用游戏名当 `user.name`」的原因。

---

## 2. 心智模型：Git 里只有四样东西

| Git 概念 | 对应你的版本体系 | 说明 |
|---|---|---|
| **commit** | 一次「改动」 | 你写的每一小步。频率高、粒度细，随便提 |
| **tag** | 一次**发布**（alphaX.Y.Z） | 不可变的名字，指向某个 commit。**发布 = 打标签** |
| **branch** | 一条**并行开发线** | `main` 永远可编译可发布；核心版本换代时可开维护分支 |
| **remote** | 备份 / 协作 | 现在没有，以后要备份到 Gitee 或 GitHub 再说 |

一句话记住：**commit 是过程，tag 是结果。** 版本规划靠标签，不靠提交信息。

---

## 3. 标签命名：和版本号一一对应

标签名直接用版本号，不要加 `v` 前缀也不要用日期，这样 `git tag` 的列表就是你的发版历史：

```
alpha0.1.0
alpha0.1.1
alpha0.2.0
alpha0.2.1
alpha0.2.2
```

用 **annotated tag**（带说明的那种，`-a`），说明里写玩家向的一句话，跟 `RELEASE_NOTES.txt` 对齐：

```bash
git tag -a alpha0.2.2 -m "训练场新增 3 块可阻挡通行的岩石"
```

查发版历史：

```bash
git tag                  # 列出所有标签
git show alpha0.2.2      # 看某个标签指向哪个提交、改了什么
git log --oneline --decorate --graph   # 提交图，标签会标在旁边
```

**比较两个版本改了什么**（这才是版本规划真正好用的地方）：

```bash
git diff alpha0.2.1 alpha0.2.2 --stat        # 改了哪些文件、各加减多少行
git diff alpha0.2.1 alpha0.2.2               # 逐行看差异
git log  alpha0.2.1..alpha0.2.2 --oneline    # 两版之间有哪些提交
```

---

## 4. 分支策略（按你的三阶段走）

现在只有 `main` 就够用。阶段推进时这样分：

```
main ──●──●──●──●──●──●──●──●──▶   永远可编译、可发布
        \         \
         \         └─ core/0.3    （核心换代后，旧核心的维护线）
          └─ feat/xxx             （大改动临时开，做完合回 main）
```

规则：
- **`main` 永远保证能编译、能发版。** 半成品不要留在上面。
- **核心版本 X.Y 变了的那个点**（联机不兼容的大改动），可以在 `main` 上给它打个标签
  `core-alpha0.2`，以后要同时维护两个核心就开 `core/0.2`、`core/0.3` 两条线。
- 小改动（一个功能、一个 bug）直接提在 `main` 上，不值得开分支。

常用分支命令：

```bash
git branch                     # 列出本地分支
git switch -c feat/rock-collision   # 新建并切到新分支
git switch main                # 切回 main
git merge feat/rock-collision  # 把分支合进当前分支
git branch -d feat/rock-collision   # 合并完删掉
```

---

## 5. 发一个版本的完整流程（照着做）

以发 `alpha0.2.3` 为例：

```bash
# ---- ① 开工前：确认在 main 且工作区干净 ----
git switch main
git status                 # 应该显示 "nothing to commit, working tree clean"

# ---- ② 开发：少量多次提交，提交信息用「动作: 说明」 ----
git add src/game/game.cpp
git commit -m "feat: 岩石加入 AABB 碰撞，玩家不能穿过"
git add src/render/mesh.cpp
git commit -m "fix: 修正导入模型的 UV 上下颠倒"

# ---- ③ 发版：改版本号 -> 编译 -> 出增量包 ----
#    （手动改 src/core/version.h 的 BT_VER_PATCH 为 3）
python tools/release/release.py new-incr 0 2 3 <改动文件...> --summary "…" --note "…"
python tools/release/release.py install 0 2 3
python tools/release/release.py verify

# ---- ④ 提交版本号变更 + 打包脚本变更，然后打标签 ----
git add -A
git commit -m "release: alpha0.2.3"
git tag -a alpha0.2.3 -m "一句话说明这一版给玩家带来了什么"

# ---- ⑤ 看结果 ----
git log --oneline --decorate -5
```

> 顺序上有个关键点：**先跑通 release.py、确认 verify 全绿，再打标签。**
> 标签一旦打了就别删——删标签等于抹掉发版记录。

---

## 6. 命令速查（日常 90% 用这些）

| 我想…… | 命令 |
|---|---|
| 看当前状态 | `git status` |
| 看改了哪些内容 | `git diff`（已改未暂存） / `git diff --staged`（已暂存） |
| 暂存全部改动 | `git add -A` |
| 暂存单个文件 | `git add src/game/game.cpp` |
| 提交 | `git commit -m "feat: 说明"` |
| 看历史 | `git log --oneline --decorate --graph -20` |
| 看某个文件的历史 | `git log -p -- src/game/game.cpp` |
| 看某一行是谁改的 | `git blame src/game/game.cpp` |
| 列出标签 / 看标签 | `git tag` / `git show alpha0.2.2` |
| 临时把改动收起来 | `git stash` → `git stash pop` |
| 看远程 | `git remote -v` |

### 提交信息写法（按开头的「中文优先」规则）

```
feat:     新功能            （对应 Y 或 Z 递增）
fix:      修 bug            （对应 Z 递增）
refactor: 重构，行为不变
perf:     性能优化
docs:     只改文档
chore:    杂项（构建脚本、配置）
release:  发版（版本号 + 打包）
revert:   回滚某次提交
```

**前缀是英文（机器读），前缀之后必须全中文（人读）。**

```
✗ fix: fix crash on load            ← 违反中文优先
✓ fix: 修正载入时崩溃
```

多条改动写正文，逐条列出，同样全中文：

```
fix: 修正载入时崩溃

- 贴图缺失时不再崩溃，回退到程序化石纹
- 模型加载失败时补上文件路径，方便排查
```

---

## 7. 后悔药（按危险程度从低到高）

```bash
# ① 改坏了某个文件，还没提交 —— 丢弃改动，恢复成上次提交的样子
git restore src/game/game.cpp
git restore .                        # 全部丢弃（危险，会丢未提交的工作）

# ② 提交时文件加多了 —— 从暂存区拿出来（文件本身不动）
git restore --staged src/game/game.cpp

# ③ 提交信息写错了 —— 改上一条提交的信息
git commit --amend -m "fix: 正确的说明"

# ④ 已经提交了，想撤销这次改动 —— 生成一条「反向提交」，历史保留（推荐）
git revert <提交号>

# ⑤ 彻底回退到某个提交，丢掉之后所有提交 —— 危险，但可找回
git reset --hard alpha0.2.1

# ⑥ 手滑 reset 掉了东西？找回来（救命命令）
git reflog                       # 列出所有 HEAD 移动记录
git reset --hard HEAD@{2}        # 回到两步之前
```

> **原则**：已经打了标签的提交，用 `revert`（④），不要用 `reset`（⑤）。
> `reset --hard` 只在「这些提交本来就不该存在」时用。

---

## 8. 大文件：什么该进 Git，什么不该

**进 Git（源码 + 文本 + 素材）**
- `src/`、`tools/`、`docs/`、`build/build.bat`、`src/core/version.h`、`.gitignore`
- `assets/source/`（原始素材）和 `assets/normalized/`（归一化后的模型）——
  **素材不可再生，必须入库**（Poly Haven 的 CC0 资源重下很麻烦）
- `releases/**` 里人工撰写的文本元数据：`VERSION.txt`、`RELEASE_NOTES.txt`、
  `TECHNICAL_NOTES.txt`、`MANIFEST.txt`、`PATCHES.txt`

**不进 Git（二进制 / 可再生成的东西）**
- `build/*.exe`、`build/*.dll`（编译产物；那 7 个 DLL 来自 MSYS2，`build.bat` 会自动拷回来）
- `releases/**/installer/payload/`、`releases/**/source/{src,docs,build,assets}/`
  （`release.py` 从工作区拷出来的副本，git 历史本身就能还原）
- `releases/**/_backup/`、`docs/shots/`

已经误加了怎么办：

```bash
git rm --cached build/libassimp-6.dll      # 从 Git 移除，但保留磁盘上的文件
git rm -r --cached releases/alpha/alpha0.2/alpha0.2.0/installer/payload
```

> 如果 4K 贴图将来确实需要纳入版本管理，再考虑 **Git LFS**（`git lfs track "*.jpg"`）；
> 现在源素材还在频繁换，先本地存着更省事。

---

## 9. 备份到远程（可选，以后再说）

本机没有远程仓库。国内可用的托管：

```bash
git remote add origin https://gitee.com/<你的用户名>/<仓库名>.git
git push -u origin main          # 首次推送 main
git push origin --tags           # 把标签一起推上去（别漏，否则远程没有发版记录）
```

GitHub 需配合加速器；推送前先确认能连通。**远程只是备份，不影响本地任何操作。**
`git push` 前务必先 `git status` 确认没有把大文件带上去。

---

## 10. 常见坑（都是本机踩过的）

| 现象 | 原因 | 解决 |
|---|---|---|
| 中文文件名显示成 `\344\270\255` | `core.quotepath` 默认开 | 已设 `false`，无需再动 |
| 提示路径太长 | Windows 260 字符限制 | 已设 `core.longpaths=true` |
| `git commit` 卡住不返回 | `core.editor` 指向了不可用的编辑器 | 现在是 `notepad`；别设成 `code` |
| `git log` 报 "does not have any commits yet" | 还没做首次提交 | 见第 1 节 |
| 推送被拒（remote 有本地没有的提交） | 远程领先 | 先 `git pull --rebase`，再 `git push` |
| 不小心把 `build/` 提交进去了 | 首次提交前 `.gitignore` 没生效 | `git rm -r --cached build/` 后重新提交 |

---

## 11. 和你现有发布体系的对接（重点）

Git 和 `release.py` 是**两条独立的记录线**，各自管一件事：

| | Git | release.py / releases/ |
|---|---|---|
| 管什么 | **源码的每一笔改动** | **玩家拿到的包** |
| 粒度 | 每次改动都可以提交 | 每个版本一份 |
| 能否回看 | `git diff alpha0.2.1 alpha0.2.2` | `releases/.../RELEASE_NOTES.txt` |
| 谁看 | 你自己 | 玩家 |

**建议把标签信息对齐**，这样两边对得上：

```
tag:  alpha0.2.2
说明: 训练场新增 3 块可阻挡通行的岩石        ← 和 RELEASE_NOTES 的「一句话」一致
```

已发布版本 ↔ 标签状态：

| 版本 | 内容 | 标签 |
|---|---|---|
| alpha0.1.0 | 训练场 + 4 敌人（首个可玩） | ⬜ 无（仓库建立之前） |
| alpha0.1.1 | R 键回出生点、启动操作说明 | ⬜ 无（同上） |
| alpha0.2.0 | 主界面 + 设置（核心换代） | ⬜ 无（同上）；核心标记由 `core-alpha0.2` 承担 |
| alpha0.2.1 | Minecraft 风格全屏 UI | ⬜ 无（同上） |
| **alpha0.2.2** | 模型导入 + 岩石碰撞 | ✅ `alpha0.2.2`（打在基线提交 `24b040d` 上） |
| alpha0.2.3 | 工厂套件替换灰色盒子场景 | ✅ `alpha0.2.3` |
| alpha0.2.4 | 现代风格 UI + UCRT64 工具链 | ✅ `alpha0.2.4`（补标） |
| alpha0.2.5 | 渲染合批 / 稳定 60 帧 / 去控制台 | ✅ `alpha0.2.5` |
| — | 核心版本基线（联机兼容分水岭） | ✅ `core-alpha0.2` |

> **核心版本（X.Y）变了必须打核心标签**：那是联机兼容的分水岭，
> 以后排查「哪个版本之间不能联机」时全靠它。
> `core-alpha0.2` 是**追溯标记**——它标注「本仓库承载的核心是 0.2」，
> 而不是「核心 0.2 诞生于此」。下次核心换代（0.3）时，标签会打在真实的时间点上。
