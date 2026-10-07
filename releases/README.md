# releases/ — 版本发布目录

结构遵循《技术架构设计文档》第 2 节，完整规范见 `../docs/版本发布规范.md`。

```
releases/
└── alpha/
    └── alpha0.1/          ← 核心版本号 X.Y 的组目录
        ├── alpha0.1.0/    ★ 核心：完整源码 + 可运行应用
        ├── alpha0.1.1/    增量：只放相对 0.1.0 变化的文件
        ├── alpha0.1.2/    增量
        └── alpha0.1.3/    增量
```

**要点**

- `X.Y.0` 是核心，必须带全量源码；`X.Y.1+` 是增量，全部收纳在 `alphaX.Y/` 目录下。
- `Y` 只在「协议新增功能 / 协议破坏性变更 / 重大机制改动」时递增。
- 增量目录描述的是「安装到核心应用上的补丁」，安装用 `tools/release/release.py install X Y Z`。

常用命令：

```bash
python ../tools/release/release.py list       # 查看所有版本
python ../tools/release/release.py verify     # 校验目录结构是否符合框架
```
