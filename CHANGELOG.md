## v0.3.0 · Preview / 预览版

Group by campaign and format, refreshing snapshots when deltas save less than 25%.
Opt in with `history = true` to keep compressed manual and automatic save versions.
Optional event labels mark nearby saves. Delete history manually to reclaim space.
Front labels skip backward dates. The exit scan skips full reads of known history versions.
Opt in with `checkpoints = true` to save every `checkpoint_days` in-game days, independent of the game's autosave.
List events in `save_triggers` to save around wars, war goal justifications and large reorganizations.
`reorganize_divisions` sets the size threshold.
Both need history and the exact 1.20.2.1 game build, need no mod, and write only `shelf_auto.hoi4`.
`save_name` and `label_names` customize how history saves appear in the load menu.
Experimental stream capture is off by default and verifies all bytes against the published save.
When migrating from INI, copying the supplied TOML resets automatic compression to off.

**Back up your saves first.** Tested on HOI4 1.20.2.1 with Proton Experimental. Native Windows gameplay remains unverified.

按战役和格式分组，差量收益不足 25% 时更新快照。
设置 `history = true` 可另存手动档和自动档的压缩历史，可选事件标签标记附近存档。
历史版本需手动删除才能回收空间。
游戏日期倒退时跳过调兵比较，退出扫描不再整档读回已记录的历史版本。
设置 `checkpoints = true` 可每隔 `checkpoint_days` 个游戏内天数存档，不依赖游戏自带的自动保存。
在 `save_triggers` 中列出事件，可在开战、正当化战争目标和大规模调整部队时存档。
规模门槛由 `reorganize_divisions` 设置。
两者都需开启历史，仅支持 1.20.2.1，不需要模组，只写入 `shelf_auto.hoi4`。
`save_name` 和 `label_names` 可自定义历史版本在读档列表里的名字和标签文字。
实验性写入流捕获默认关闭，开启后仍会逐字节核对最终文件。
从 INI 升级时，复制随包 TOML 会关闭自动归档，如需开启请重新设置 `archive = true`。

**请先备份存档。** 已在 HOI4 1.20.2.1 和 Proton Experimental 下验证，原生 Windows 游戏仍待实测。

## v0.2.1 · Preview / 预览版

Configure automatic compression and manual retention in plugins/hoi4_shelf.toml.
Autosaves are protected separately. Existing INI files work when TOML is absent.

Fast restarts now interrupt compression between saves.
If the helper cannot start, the plugin retries briefly and logs a deferral.
The next successful clean exit rechecks unfinished saves automatically.
Recovery reports filename conflicts, including case-only collisions.
The plugin retries individual mounts and recognizes abandoned temporary saves.
The worker locks across Wine prefixes and clears its own unfinished files inside Save Shelf.
Wait for the worker to exit before restoring.
Back up before enabling automatic compression.

新增 plugins/hoi4_shelf.toml，可配置自动归档和手动档保留数。
自动档独立保护，没有 TOML 时仍读取旧版 INI。

快速重启会在文件之间停止压缩，恢复时会报告同名和大小写冲突。
后台程序启动失败时，插件会短暂重试并记录延期，下次后台程序正常运行且游戏正常退出时自动补做。
插件支持单档挂载重试，并识别启动时残留的临时存档。
后台程序增加跨 Wine 前缀锁，清理 Save Shelf 目录内自己的临时文件。
恢复前请等待后台进程退出，开启自动压缩前请备份。

## v0.2.0 · Public preview / 公开预览

Keep the latest 30 saves unchanged and load older campaigns directly in the game.
Includes snapshot compression, in-game deletion and overwrite handling, offline recovery and an optional loader.
Tested on HOI4 1.20.2.1 with Proton Experimental.
Native Windows gameplay remains unverified.

**Back up first.** Download the win64 ZIP, read INSTALL.md and verify startup before enabling archive=1.
[English guide](https://github.com/salty-flower/hoi4-save-shelf/blob/v0.2.0/docs/installation.md)

保留最新 30 个原件，旧档直接在游戏中读取。
支持快照压缩、游戏内删除与覆盖、离线恢复，附带可选加载器。
已在 HOI4 1.20.2.1 和 Proton Experimental 下验证，原生 Windows 游戏仍待实测。

**请先备份。** 下载 win64 ZIP，阅读 INSTALL.zh-CN.md，确认加载成功后再开启 archive=1。
[中文指南](https://github.com/salty-flower/hoi4-save-shelf/blob/v0.2.0/docs/installation.zh-CN.md)
