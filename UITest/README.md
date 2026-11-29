# UITest — 现代风格 UI 原型（技术说明文档）

> **读者**：接手本目录的 AI / 开发者。
> **写作时间**：2026-11-22。**状态**：原型已实现并通过 `--uitest` 截图自测（1280×720，零编译警告）。
> **维护约定**：改了布局 / 配色 / 交互后必须同步更新本文档；不确定的事实标「未核实」，不要写猜的。

---

## 0. 三十秒速览

| 项 | 值 |
|---|---|
| 这是什么 | 对标 Claude 官网视觉语言的**现代极简 UI**，平替旧 Minecraft 风格主菜单 / 设置页 |
| 接入状态 | ✅ **已接入主工程**（alpha0.2.4，2026-11-22）。`shell_modern.*` 已迁入 `src/ui/`，`main.cpp` 改用 `ShellModern` |
| 保留了什么 | 原 UI 全部选项、文案、顺序、交互行为（约束清单见 §4） |
| 新增了什么 | 设置页「按键绑定」「语言」两个**纯占位**入口（只换提示文案，无任何逻辑） |
| 怎么跑测试壳 | `bash UITest/build_uitest.sh` → `build/uitest.exe`（零第三方 DLL 依赖，已改指向 `src/ui/shell_modern.*`） |
| 怎么自测 | `build/uitest.exe --uitest --shotdir shots`（脚本走一遍 UI 并导出 BMP） |
| 接入方式 | 已按 §7 执行：换 include + 类型名三行 |

---

## 1. 目录结构

```
UITest/
├── README.md            本文档 —— 接手前必读
├── uitest_main.cpp      独立测试壳入口（复用引擎模块，不含游戏逻辑）
└── build_uitest.sh      构建脚本 → build/uitest.exe

（已迁入主工程，见下）
src/ui/shell_modern.h    新 UI 对外接口（与 src/ui/shell.h 逐一对应）
src/ui/shell_modern.cpp  新 UI 实现：配色 / 布局 / 圆角 / 交互语义

（只读复用，不修改）
src/render/window.cpp     Win32 窗口 + GL 上下文
src/render/gl_api.cpp      GL 2.0+ 入口点加载
src/render/ui_renderer.cpp 2D 批次渲染器（rect / 文本 / 纹理矩形）
src/render/font.cpp        GDI 栅格化字形图集（抗锯齿 / 点阵双通道）
src/core/audio.cpp        界面点击音（内存合成，无资产文件）
src/core/config.cpp        设置持久化（%APPDATA%\border_task\config.ini）
```

构建产物 `build/uitest.exe` 落在主工程 `build/` 下（已被 `.gitignore` 排除）。
测试壳**不需要** assimp 与那 7 个运行期 DLL —— 它不加载任何模型。

---

## 2. 构建、运行与自测

```bash
# 构建（必须用 bash；build/build.bat 在 agent 环境跑不了，这是主工程已知事实）
bash UITest/build_uitest.sh

# 交互运行：真实窗口，可点、可拖、可听点击音
cd build && ./uitest.exe

# 脚本化自测：主界面 → 设置页，导出两帧 BMP（1280×720）后自动退出
cd build && ./uitest.exe --uitest --shotdir uitest_shots
```

`--uitest` 的行为与正式游戏的同名模式**同构**（阶段划分、截图时刻 0.3s / 1.0s、
退出码 0 全部一致），控件坐标统一通过 `ShellModern::menuButtonRect()` /
`settingsSliderRect()` 索要 —— 与 `src/core/main.cpp` 的自测驱动写法保持同一套约定。

**测试壳的三条流程**（用于验证动作链路真实可用）：
- 点「单人游戏」→ `ShellAction::StartSinglePlayer` → `hide()` + 占位画面（按 Esc 返回菜单）
- 点「退出游戏」→ `ShellAction::Quit` → 退出进程
- 拖设置滑块 → 音量实时生效；松开音量滑块有一声提示音；变更写入 config.ini

---

## 3. 设计语言（改样式前必读）

### 3.1 视觉基调

对标 Claude 官网：**暖色浅主题、大量留白、极少装饰**。
明确禁止（回归 Minecraft 风格的行为）：
泥土底纹、石质斜面、硬阴影文字、点阵像素字、黄色斜标语、上下渐变压暗。

### 3.2 配色表（`shell_modern.cpp` 顶部集中定义，勿散落副本）

| 常量 | 色值 | 用途 |
|---|---|---|
| `kBg` | `#F4F2ED` | 页面底色（纯色，无纹理） |
| `kCard` | `#FFFFFF` | 卡片、次级按钮底 |
| `kTextPrimary` | `#1F1E1D` | 主文字 |
| `kTextSecondary` | `#6E6A5E` | 次级文字、脚注、数值 |
| `kAccent` | `#D97757` | 主行动色（陶土橙）：主按钮 / 滑块手柄 / 标题短线 |
| `kAccentHover` / `kAccentPress` | `#E28562` / `#C46547` | 主按钮悬停 / 按压 |
| `kAccentDeep` | `#B4522F` | 次级按钮悬停文字 |
| `kSecondaryHover` / `kSecondaryPress` | `#F5F0E8` / `#ECE7DE` | 次级按钮悬停 / 按压 |
| `kTrack` / `kTrackFill` | `#E7E3DA` / 混色 | 滑块轨道 / 已填充段 |
| `kDivider` | `#ECE9E1` | 设置行分隔线 |
| `kRowHover` / `kRowPress` | `#FAF8F3` / `#F4F1EA` | 设置行悬停 / 按压底 |
| `kTagFill` / `kTagText` | `#F1EDE4` / `#9A958A` | 「即将开放」占位标签 |
| `kShadow` | 黑 5% alpha | 卡片软阴影（仅一层，克制） |

### 3.3 字体

三档 `Font::init(size, false)` **抗锯齿**实例（微软雅黑，GL_LINEAR）：

| 成员 | 字号 | 用途 |
|---|---|---|
| `m_fontTitle` | 48px | 主界面标题、设置页标题 |
| `m_fontText` | 22px | 按钮文字、行标签、数值 |
| `m_fontSmall` | 16px | 脚注、占位标签、底部版本行 |

`textScale` 跟随窗口高度连续缩放（`uiScale = height/720`，钳制 0.8~2.2）。
注意：`Font::init` 内部字号上限 48px，更大字号靠 textScale 放大，非整数倍会有
轻微插值软化 —— 这是已知取舍（§8），换更大原生字号需改 `src/render/font.cpp`。

### 3.4 布局度量（720p 基准，全部乘以 `uiScale`）

- 主界面：标题基线 0.26h；橙色短线（56×3）在其下 26px；按钮自 0.40h 起，
  320×52、间距 16，圆角 10
- 设置页：标题基线 0.16h；卡片 560 宽、圆角 14、内边距 28；
  行高 54、行圆角 8、分隔线 1px；完成按钮 46 高（与末行距 22）
- 滑块：轨道高 6（胶囊圆角）、手柄 18×18 圆形；轨道左留标签区 130、右留数值区 74
- 占位标签「即将开放」：高 24 胶囊、左右内边距 10

### 3.5 圆角实现

批次渲染器只有矩形图元，`roundRect()`（shell_modern.cpp 匿名命名空间）用
「中带 1 矩形 + 上下各 R 条按圆弧收进的水平条」近似圆角，半径硬取整
（亚像素圆角会出现错位的半透明格）。实测整帧 ~270 quad，开销可忽略。

---

## 4. 原 UI 约束清单（⚠ 红线：违反即返工）

新 UI **必须完整保留**以下内容，不得改名、改序、改语义：

### 4.1 主菜单

| 项 | 约束 |
|---|---|
| 按钮文案与顺序 | ①单人游戏 ②设置 ③退出游戏（`BTN_PLAY=0, BTN_SETTINGS=1, BTN_QUIT=2`） |
| 动作映射 | 单人游戏→`ShellAction::StartSinglePlayer`；设置→进入设置页；退出游戏→`ShellAction::Quit` |
| 回车键 | 主菜单按 Enter = 直接开单人游戏（无论悬停在哪） |
| Esc | 主菜单按 Esc 不退出（`escape()` 返回 false 交给上层） |
| 点击音 | 按下瞬间播放（不是松开） |
| 按压语义 | 按下→高亮加深；**松开时仍悬停在原按钮才生效** |
| 底部左 | `alpha0.2.3   核心 alpha0.2`（格式 `%s   核心 %s`，版本号来自 `src/core/version.h`） |
| 底部右 | `版权所有 © 2026 · 保留所有权利` |
| 标题 | `BT_PROJECT_TITLE`（"BORDER TASK"，改游戏名只动 version.h） |

### 4.2 设置页

| 项 | 约束 |
|---|---|
| 页面标题 | `设置` |
| 亮度滑块 | 范围 0.60~1.60（与 config.cpp 钳制一致），数值格式 `%.0f%%` |
| 音量滑块 | 范围 0.00~1.00，数值格式 `%.0f%%`；**拖动实时生效**（`audio->setVolume`），松开时播放一声提示音 |
| 完成按钮 | 文案 `完成`；点击或按 Enter → 返回主菜单 |
| Esc | 返回主菜单（`escape()` 内处理，返回 true） |
| 底部提示（默认态） | `更多设置项后续版本开放` |
| 底部左 | 同主菜单版本行 |
| 底部右 | `Esc 返回` |
| 持久化 | 滑块变更置 `m_settingsChanged`，上层 `consumeSettingsChanged()` 后 `config::save()` |

### 4.3 有意的差异（已记录的取舍，不算违规）

| 原 Shell | 新 ShellModern | 原因 |
|---|---|---|
| 黄色斜标语彩蛋 | **移除** | 它是 Minecraft 主菜单的标志性元素，与「避免 MC 风格」直接冲突 |
| 文字硬阴影 | 移除 | 现代扁平排版不用 |
| 滑块标签压在滑轨上（`亮度：80%`） | 行式布局：左标签、中滑块、右数值 | 现代设置页惯例；文案与数值格式本身未变 |
| 滑块命中区 `pad = max(6, h×0.35)`（40px 高控件时代） | `pad = max(6, h×2.5)`（视觉轨道仅 6px 高） | 保证放宽后的命中区手感与原版相当 |
| 点阵字体整数倍放大 | 抗锯齿字体连续缩放 | 视觉语言切换的必然结果 |

---

## 5. UI 模块职责

```
ShellModern（UITest/shell_modern.*）
  职责：界面 + 交互状态机。不碰游戏逻辑、不碰持久化（变更只打标记）。
  对外：init/shutdown、update→ShellAction、render、settings()/consumeSettingsChanged()、
        openMainMenu/openSettings/hide/escape、控件定位 statics、三档字体访问器。
  对内：Screen 状态、悬停/按压/激活索引、m_noteOverride 占位反馈。

uitest_main（UITest/uitest_main.cpp）
  职责：测试壳。驱动 ShellModern，模拟 main.cpp 的菜单流程；无 Game/Renderer。
  含：--uitest 脚本驱动、BMP 帧导出（与 main.cpp 的 saveFramebufferBMP 保持一致）、
      占位「游戏中」画面（验证 StartSinglePlayer 链路）。

引擎复用模块（只读）
  Window / UIRenderer / Font / Audio / config —— 职责见各自头文件注释。
```

**按压 id 空间**（`m_pressButton`，避免混用）：主菜单按钮 0~2；完成按钮 100
（`kDoneButton`）；占位行 200+（`kRowButton + 行索引`）。

---

## 6. 新增选项：按键绑定 / 语言（纯占位）

### 6.1 现状

设置页行序：`亮度(0) → 音量(1) → 按键绑定(2) → 语言(3) → [完成]`。
两个新增行是**完整的界面入口 + 占位布局**：
- 左侧标签文案：`按键绑定` / `语言`
- 右侧胶囊标签：`即将开放`
- 交互：悬停有行高亮，点击有点击音 + 按压底色
- 反馈：点击后**仅**把底部提示行临时替换为 `「按键绑定」功能开发中，敬请期待`
  （或语言版），返回主菜单 / 重新进入设置时复位为默认文案
- 状态载体：`m_noteOverride`（0=默认 1=按键绑定 2=语言）+ `kNoteOverrides[]`

### 6.2 留给后续 agent 的待实现内容（⚠ 本次明确不做）

| 功能 | 建议做法（未实现，仅供参考） |
|---|---|
| 按键绑定界面 | 新增 `Screen::KeyBindings`；复用设置页卡片布局渲染一张绑定表
  （动作名 + 当前键）；进入/退出沿用 Settings 的模式（Enter 确认、Esc 返回） |
| 绑定数据 | `GameSettings`（src/core/config.h）加 `char keys[N]` 之类的映射表并落盘 config.ini；
  游戏层读取处目前硬编码在 `src/game/` 对 `Key::*` 的引用，替换时需一并排查 |
| 语言切换 | 文案表（建议 `struct LangStringTable` 或简单的 `const char*` 索引表）；
  ShellModern 所有 UI 字符串改走表查询；config 落盘语言码 |
| 语言下拉选择 | 可先做成与占位行同款式的行内循环切换（点击循环 简中→English→…） |

### 6.3 已预留的接入点

- `ShellModern::PlaceholderRow` 枚举（`ROW_KEYBIND=0 / ROW_LANGUAGE=1`）
- `ShellModern::settingsRowRect(index, w, h)` —— 测试定位占位行（0=按键绑定 1=语言）
- `m_noteOverride` / `kNoteOverrides` —— 占位反馈机制，做真功能时直接删掉即可
- `openSettings()` 里对 `m_activeSlider / m_noteOverride` 的复位 —— 新增屏幕时照抄这个模式
- 按压 id 从 200 起步（`kRowButton`），新增控件请续用独立 id 段，勿复用 0~2 / 100

---

## 7. 接入主工程（✅ 已于 alpha0.2.4 完成）

`ShellModern` 的公开接口与 `bt::Shell` 逐一对应，平替只需三处：

```cpp
// src/core/main.cpp
- #include "../ui/shell.h"
+ #include "../ui/shell_modern.h"
-     Shell shell;
+     ShellModern shell;
  // 其余调用点（init/update/render/escape/menuButtonRect…）零改动
```

已按上述方式接入（2026-11-22）：
1. `shell_modern.*` 已从 `UITest/` 迁入 `src/ui/`（include 路径已随迁修正）。
2. `main.cpp` 已换 include + 类型名；`build.bat` 编译 `shell_modern.cpp`（旧 `shell.cpp` 不再编译）。
3. 旧 `src/ui/shell.*` 保留待删（一个版本周期后清理，其 `uigfx` 仅旧壳使用）。
4. 已跑 `--uitest` 截图回归，`ui_quads=270`，`exit=0`。

---

## 8. 已知取舍与坑（后续改动前先看）

1. **textScale 连续缩放的软化**：1080p 及以上时 48px 标题放大 1.5 倍会有轻微插值模糊。
   根治 = 放宽 `Font::init` 的 48px 上限（改 `src/render/font.cpp`，注意图集格子数会变）。
2. **圆角是近似**：`roundRect` 按整像素行收进，半径 ≤16 时观感良好；更大的半径
   会显露阶梯，别滥用。
3. **占位画面颜色是复制品**：`uitest_main.cpp` 的 `kShellBg/kShellInk/kShellMuted`
   与 shell_modern.cpp 配色数值相同但物理上是两份 —— 改配色时两处都要动（有注释标记）。
4. **截图函数是复制品**：`saveFramebufferBMP` 与 `src/core/main.cpp` 各有一份，
   注释已标注「改动时两处必须同步」。
5. **图集容量**：48px 字体图集只有 256 格（1024²/64²）。当前 UI 用了约 110 格；
   若在标题字体里塞大量新文案，会先耗尽这一档 —— 追加大文案前先数格子。
6. **日志必须 ASCII**：控制台是 GBK 代码页，`BT_INFO` 里写中文会乱码（log.h 已注明）。
   中文只允许出现在「经字体渲染的 UI 字符串」与注释里。
7. **中文优先铁律**：本目录所有给人看的内容（注释、文档、文案）一律中文；
   机器标识符（文件名、枚举名、类型前缀）保持 ASCII。
