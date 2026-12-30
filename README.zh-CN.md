# HOI4 Save Shelf · 钢铁雄心 IV 存档压缩助手

[English](README.md) · [下载预览版](https://github.com/salty-flower/hoi4-save-shelf/releases) · [安装与恢复指南](docs/installation.zh-CN.md)

在游戏原来的读档列表里继续使用旧存档，节省磁盘空间。
保护自动存档，默认另保留最新 30 个手动档原件，正常退出游戏后自动压缩符合条件的旧档。
读档时只解压游戏请求的数据块。

开启[存档历史](docs/installation.zh-CN.md#可选的存档历史)，可以找回被覆盖的手动档和轮换掉的自动档。
事件标签直接显示在原版读档列表中。
[独立检查点](docs/installation.zh-CN.md#独立检查点)可以按固定间隔存档，不依赖游戏自带的自动保存。
[事件存档](docs/installation.zh-CN.md#事件存档)会在开战、正当化战争目标和大规模调整部队时存档。
间隔天数和触发存档的事件列表都在 `plugins/hoi4_shelf.toml` 中设置。
历史版本会额外占用空间，直到你主动删除。

**预览版，使用前请单独备份。**
首次安装需手动解压 win64 ZIP。
确认插件已加载后，在 `plugins/hoi4_shelf.toml` 设置 `archive = true` 才会自动压缩并移除校验成功的原件。
关闭归档后，在游戏中删除归档存档仍然有效。

| 平台 | 状态 |
| --- | --- |
| Proton Experimental 运行 Windows x64 版 | 已在 HOI4 1.20.2.1 验证 |
| Windows x64 | 待原生 Windows 游戏实测 |
| Linux 原生版 | 切换前需先恢复原件 |

仅建议用于单机本地存档。
云存档、多人游戏和铁人模式未经验证。
若更新游戏后插件无法加载，可以用随附的后台程序[离线恢复](docs/installation.zh-CN.md#恢复升级与卸载)。

## 工作原理

按战役和存档格式分组，每组最多 10 个存档。
每个差量只依赖一个完整快照。若比独立压缩节省不足 25%，就改用这个存档作为新快照。
参阅[快照策略实验](docs/snapshot-experiment.md)。
删除仍有依赖的快照会先隐藏，等没有依赖后再回收。
[归档格式与故障处理](docs/archive-format.md)

调整 `keep_manual` 可以指定在自动存档之外保留多少份手动档原件。
参阅[完整配置说明](docs/installation.zh-CN.md#配置)。

## 构建与测试

首次开发运行 `prek install`，启用提交前配置检查。
CI 同样运行 `nix-instantiate --eval --strict config/check.nix`，比对 C++ 配置项清单、随包 TOML 和中英文指南。

在启用 Nix flakes 的 x86-64 Linux 上运行 `nix build`。
安装 ZIP 和 SHA-256 校验文件位于 `result/release`。
运行 `wine result/tests/shelf-tests.exe` 测试合成存档。
CI 还会在 Windows 上通过模拟程序测试安装包。
[发布指南](docs/publishing.md) · [安全反馈](SECURITY.md) · [Apache-2.0](LICENSE) · [第三方许可](THIRD_PARTY_NOTICES.md)
