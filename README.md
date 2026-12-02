# BORDER TASK（border_task）

> 第一人称开放世界生存沙盒 · Windows · C++17 自研引擎  
> 当前版本：**alpha0.2.7** · 核心版本：**alpha0.2** · 开发中
> 该项目由Agent操刀，但作者仍对项目主内容进行过审核

BORDER TASK 是一个从零手写的 Windows 第一人称开放世界生存沙盒。
没有使用 Unity / Unreal / Godot，窗口、渲染、资源加载、UI 和运行时全部由项目自己实现。

当前还是 **alpha 训练场**，不是完成品：

- 一片开阔草地
- 一棵蓝花楹
- 4 个会追击玩家的敌人
- 第一人称移动、跳跃、冲刺、碰撞
- 主菜单、设置页、60 帧帧率调度
- 启动器下载与资源落盘加密

---

## 当前能玩到什么

| 已实现         | 说明                             |
| -------------- | -------------------------------- |
| 第一人称移动   | WASD + 鼠标视角                  |
| 跳跃 / 冲刺    | Space / Shift                    |
| 静态 AABB 碰撞 | 地面、树干、场景边界             |
| 敌人 AI        | 4 个敌人，发现玩家后追击         |
| 草地场景       | 200m × 200m 地面 + 蓝花楹        |
| 静态合批       | 场景模型合批，稳定 60 fps        |
| 资源加密       | 模型/贴图 `.bta`，运行时内存解密 |
| 启动器         | 选择版本、下载、校验、安装       |
| 主菜单 / 设置  | 亮度、音量、退出                 |

**还没有：**

- 建造系统
- 生存循环
- 联机
- Bullet 物理
- Vulkan 渲染
- 存档
- Lua / 脚本层

---

## 操作

| 按键      | 功能        |
| --------- | ----------- |
| `W A S D` | 移动        |
| 鼠标      | 视角        |
| `Shift`   | 冲刺        |
| `Space`   | 跳跃        |
| `R`       | 回到出生点  |
| `Esc`     | 菜单 / 退出 |

---

## 技术栈

| 模块   | 实现                       |
| ------ | -------------------------- |
| 语言   | C++17                      |
| 平台   | Win32                      |
| 渲染   | OpenGL 3.3 core，自研      |
| 物理   | 自写静态 AABB（过渡）      |
| 模型   | Assimp 6（只走 C 接口）    |
| 贴图   | GDI+                       |
| 音频   | WinMM 合成音               |
| 加密   | AES-256-GCM（v1）          |
| 完整性 | 每文件 SHA-256 + GCM tag   |
| 构建   | MSYS2 UCRT64 g++           |
| 脚本   | 无 Lua，C++ + 数据驱动配置 |

---

## 构建

环境：

- Windows 10 / 11
- MSYS2 **UCRT64**
- `g++` 16.x
- Assimp 6（UCRT64 包）

直接运行：

```bat
build\build.bat
```

产物：

```text
build\border_task.exe
```

手动编译：

```bash
g++ -std=c++17 -O2 -static -Wall -Wextra -mwindows \
    -Wl,-e,mainCRTStartup \
    src/core/*.cpp src/render/*.cpp src/resource/*.cpp \
    src/physics/*.cpp src/game/*.cpp src/ui/*.cpp \
    -o build/border_task.exe \
    -lopengl32 -lgdi32 -luser32 -lwinmm -lgdiplus \
    -lbcrypt -lshlwapi \
    "C:/msys64/ucrt64/lib/libassimp.dll.a"
```

运行期需要 7 个 DLL：

```text
libassimp-6.dll
libminizip-1.dll
zlib1.dll
libbz2-1.dll
libstdc++-6.dll
libgcc_s_seh-1.dll
libwinpthread-1.dll
```

---

## 运行 / 自测

```powershell
build\border_task.exe
```

无控制台自测：

```powershell
build\border_task.exe --autotest 3 --log-file autotest.log
build\border_task.exe --uitest --shotdir shots --log-file uitest.log
```

日志出现 `bye.` 表示正常退出。

健康基线：

```text
4 个模型 / 4 个实例 / 126956 三角 / 5 个碰撞盒
draws=5
约 60 fps
```

---

## 资源加密

资源以 `.bta` 落盘：

```text
assets/normalized/models/grassland/*.glb.bta
assets/normalized/models/grassland/textures/*.png.bta
```

运行时：

```text
读取 .bta
→ AES-256-GCM 解密
→ 内存交给 Assimp / GDI+
→ 不写临时明文文件
```

密钥内置在客户端中。  
它能阻止普通玩家直接打开模型/贴图，**不是强 DRM**。

---

## 下载与启动器

下载页：

```text
https://bordertask.pages.dev/
```

启动器：

```text
BORDER_TASK-Launcher.zip
BORDER_TASK-Launcher.exe
```

安装路径：

```text
%LOCALAPPDATA%\Programs\border_task
```

配置路径：

```text
%APPDATA%\border_task\config.ini
```

启动器会：

1. 读取版本清单
2. 下载对应版本包
3. 校验完整性
4. 解密/解压
5. 安装到安装目录
6. 启动 `border_task.exe`

---

## 仓库结构

```text
src/
  core/       主循环、配置、音频、路径、版本号、帧率调度
  render/     OpenGL 窗口、渲染器、UI、字体、纹理、网格
  resource/   Assimp 封装、GDI+ 图片、.bta 解密
  physics/    静态 AABB（过渡）
  game/       世界、玩家、敌人、场景装配
  ui/         主菜单 / 设置页

assets/
  normalized/ 运行期资源（模型、贴图、加密 .bta）
  source/     原始素材

tools/
  release/    发布打包
  installer/  安装程序
  launcher/   启动器
  packager/   .btpkg / .bta 打包

releases/     版本目录（核心 + 增量）
docs/         设计、发布、Git、网站规范
```

---

## 版本与标签

| 标签            | 内容                          |
| --------------- | ----------------------------- |
| `alpha0.2.2`    | 训练场 3 块岩石，模型导入打通 |
| `alpha0.2.3`    | Kenney 工厂场景               |
| `alpha0.2.4`    | 现代风格 UI                   |
| `alpha0.2.5`    | 稳定 60 帧 / 去掉控制台窗口   |
| `alpha0.2.6`    | 草地 + 蓝花楹，工厂弃用       |
| `alpha0.2.7`    | 资源落盘加密                  |
| `core-alpha0.2` | 核心版本基线                  |

发布目录：

```text
releases/alpha/alpha0.2/alpha0.2.7/
```

---

## 已知限制

- 场景只有一棵树，草簇未启用
- 物理仍是 AABB，不是 Bullet
- 没有联机、建造、存档
- 极老显卡可能达不到 60 fps
- 资源加密不是 DRM
- EXE / DLL 仍是明文 PE
