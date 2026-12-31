# 钢铁雄心 IV 存档压缩助手 · 安装与恢复

[下载预览版](https://github.com/salty-flower/hoi4-save-shelf/releases) · [English](https://github.com/salty-flower/hoi4-save-shelf/blob/main/docs/installation.md)

**开启归档前，先把整个本地存档目录另存一份。**
压缩并校验成功后，插件会移除原件。
一个快照损坏可能影响多个存档。
预览版适用于单机本地存档，已在 Proton Experimental 下用 Windows x64 版 HOI4 1.20.2.1 验证。
尚未验证原生 Windows 实机游戏、铁人模式、云存档和多人游戏。
不支持自定义用户目录。

## 找到游戏与存档

- **游戏目录** — Steam 库 → 钢铁雄心 IV → 管理 → 浏览本地文件，确认能看到 `hoi4.exe`。
- **存档目录** — 在 Windows「文档」中打开 `Paradox Interactive\Hearts of Iron IV\save games`。
  备份时请保留整个目录，包括 `Save Shelf` 及其中的标记文件。
- **Linux** — 在 Steam 属性 → 兼容性中强制使用 Proton，等 Windows 版下载完，再确认存在 `hoi4.exe`。
  启动选项填写 `WINEDLLOVERRIDES="version=n,b" %command%`。
  「文档」一般在 Steam 库的 `steamapps/compatdata/394360/pfx/drive_c/users/steamuser/Documents`。
  有软链接时请确认实际指向。
  即使共享目录，Linux 原生版也无法读取归档。

## 首次安装

1. 关闭游戏，等待上一次归档进程退出。
   下载发行页的 win64 ZIP，先解压到临时目录。
   仅订阅创意工坊或在启动器中勾选无法安装插件。
2. 把解压出的 `plugins` 文件夹合并到游戏目录。
   确认 `hoi4.exe` 旁边有 `plugins` 目录，里面有 `hoi4_shelf.dll`、`hoi4_shelf_worker.exe` 和 `hoi4_shelf.toml`。
   避免多套一层 `plugins/plugins`。
3. 已有兼容的 `version.dll` 就保留它。
   否则只把 `optional-loader/version.dll` 复制到 `hoi4.exe` 旁边。
   不要覆盖其他加载器或修改 Windows 系统文件。
   无需安装加速器本体。
4. 首次启动保持 `archive = false`，进入主菜单后，检查 `save games/Save Shelf/shelf.log` 末尾是否出现新的 `Ready` 或 `Mounted` 记录，然后正常退出。
5. 确认备份无误，在 TOML 文件的 `[shelf]` 下改成 `archive = true`。
   此后正常退出游戏会触发归档。等 `hoi4_shelf_worker.exe` 结束再重启可以避免中断压缩。
   若手动存档数量超过保留数，检查日志中的 `Full` 或 `Delta`，再从原来的本地读档列表试读旧档。

## 配置

关闭游戏并等待后台程序退出后，编辑 `plugins/hoi4_shelf.toml`。
所有配置都放在 `[shelf]` 下。

<!-- shelf-options -->
| 配置项 | 默认值 | 含义 |
| --- | --- | --- |
| `archive` | `false` | 设为 `true` 后，正常退出游戏会压缩符合条件的旧档，校验成功才移除原件。设为 `false` 则停止自动压缩，仍可读写已有归档。 |
| `keep_manual` | `30` | 正整数，最小为 1。在所有自动存档之外，跨战役按修改时间保留这么多份最新手动存档原件。 |
| `history` | `false` | 在游戏过程中为本地自动存档和手动存档额外保留压缩历史版本。与 `archive` 独立，重启游戏生效。 |
| `stream_capture` | `false` | 实验性功能。捕获游戏跨线程写入临时存档的数据流，每个存档最多 256 MiB，用于生成历史。需要 `history = true`，重启游戏生效。 |
| `checkpoints` | `false` | 按固定间隔自动存档，不依赖游戏自带的自动保存。需要 `history = true`，且游戏版本为 1.20.2.1，重启游戏生效。 |
| `checkpoint_days` | `30` | 正整数。两次检查点之间间隔多少个游戏内的天数。 |
| `save_triggers` | `[]` | 触发存档的事件列表，可选 `"declare"`、`"attacked"`、`"war_started"`、`"justify"`、`"reorganize"`、`"theater"`，含义见[事件存档](#事件存档)。留空即关闭。需要 `history = true`，且游戏版本为 1.20.2.1，重启游戏生效。 |
| `reorganize_divisions` | `10` | 正整数。一次命令涉及多少个师算 `"reorganize"`。 |
| `mark_war` | `true` | 标注玩家参与的宣战前后存档。需要开启历史并启用 Event Markers 模组。 |
| `mark_peace` | `true` | 标注玩家参与的和谈开始和结束。需要开启历史并启用 Event Markers 模组。 |
| `mark_justification` | `true` | 标注首次检测到玩家正在制造战争目标的每日事件。需要开启历史并启用 Event Markers 模组。 |
| `mark_fronts` | `true` | 比较相邻的两个文本历史档，识别玩家部队指派变化。需要开启历史。 |
| `front_threshold` | `12` | 大规模调整的最低单位数。只计算前后都存在且指派改变的玩家部队，正整数。 |
| `save_name` | `"{label} {name}"` | 历史版本在读档列表里的名字，写法见[自定义名字](#自定义名字)。重启游戏生效。 |
| `label_names` | `[shelf.label_names]` | 标签文字表，可设 `"war"`、`"talks"`、`"peace"`、`"justify"`、`"fronts"`、`"before"`、`"after"`。须放在文件末尾。 |
<!-- shelf-options -->

例如已有 7 个自动存档，设置 `keep_manual = 1` 后，会保留这 7 个自动档和最新的 1 个手动档。
插件单独保护 `autosave.hoi4`、`autosave_6.hoi4` 等数字编号档、`oldautosave.hoi4` 和 `olderautosave.hoi4`。
手动使用这些保留文件名的存档也受保护。
自动档的轮换由游戏管理。
调高保留数不会自动解压已有归档。
旧版已压缩的自动档请先恢复，再依赖游戏轮换。

TOML 优先于旧版 `hoi4_shelf.ini`。
没有 TOML 时仍可使用旧版 `[shelf]` 下的 `archive=1`，手动档保留数取默认值。
TOML 语法有误、出现未知配置项或取值无效时，自动归档会关闭，错误写入 `plugins/shelf.log`。

## 可选的存档历史

设置 `history = true` 并重启游戏，即可为自动档和手动档保留压缩历史。
若希望保留游戏原件，保持 `archive = false`。
连续两次保存到同一个槽位，再打开本地读档列表，查找带有 `SS-` 的版本。
列表中的游戏日期是实际保存时间，文件名后缀为文件的 UTC 时间和短标识。
历史版本没有自动过期机制，也不受 `keep_manual` 限制，请在游戏里删除不需要的版本。

默认情况下，插件把已写完的本地存档读入内存，压缩并校验后才显示历史版本。
原版保存失败时无法产生新版本。
连续快速覆盖、异常退出、文件不完整、内存或磁盘不足都可能造成历史缺口。
可在归档日志中查看 `History` 和 `History skipped`。

### 实验性的流捕获

同时设置 `stream_capture = true` 和 `history = true` 并重启游戏。
插件可以拼接不同线程写入的正文和追加数据，每个存档最多捕获 256 MiB。
游戏仍会把正常存档写到磁盘。
捕获可能增加写入耗时和峰值内存。
日志中的 `Stream hit` 表示捕获的内容与最终文件逐字节一致。
为防止原地改写导致归档错版，插件仍会按最多 1 MiB 一块读取整个文件做校验。
确认新增版本请看对应的 `History` 记录。
遇到重叠写入、文件内跳转或无法确认临时档身份时，插件会读回完整文件。
加速器的异步写盘可能推迟创建文件，导致无法捕获。
日常使用建议保持加速器原有设置，关闭流捕获。

### 独立检查点

设置 `history = true` 和 `checkpoints = true`，重启游戏即可，不需要模组。
每过 `checkpoint_days` 个游戏内的天数，插件就让游戏保存一次当前战役，把原版自动保存设为「从不」也照常生成。
开始或读取单机战役，确认归档日志中出现 `Campaign saves on`，之后每次存档会记录 `Checkpoint saved`。

- 天数从开局或读档时算起。读回更早的存档会重新计数。
- 如果保存失败，插件会记录日志，并在游戏内一天后重试。
- 生成检查点时，游戏会像普通自动保存一样短暂停顿。磁盘写满时检查点同样无法保存。

### 事件存档

列出想要的事件，重启游戏即可，不需要模组。

```toml
history = true
save_triggers = ["declare", "attacked", "war_started", "justify", "reorganize", "theater"]
```

| 事件 | 名称 | 存档时机 | 读档列表中的标签 |
| --- | --- | --- | --- |
| 你宣战，或加入盟友的战争 | `"declare"` | 命令生效之前 | `Before-War` |
| 别国向你宣战 | `"attacked"` | 命令生效之前 | `Before-War` |
| 国策、事件或盟友把你拖入战争 | `"war_started"` | 战争开始之后立即存 | `After-War` |
| 你开始正当化战争目标 | `"justify"` | 命令生效之前 | `Before-Goal` |
| 你一次调动、指派或画线的部队达到 `reorganize_divisions` 个师 | `"reorganize"` | 命令生效之前 | `Before-Front` |
| 你把集团军移到其他战区，或解散战区 | `"theater"` | 命令生效之前 | `Before-Front` |

插件先扣住这条命令，等游戏写完存档再放行。
如果保存失败，命令照常执行，并记录日志。

- 60 秒内连续调整部队只存一次，保留第一步之前的状态。
  距上一次开战不到 60 秒时，国策、事件或盟友引发的新战争不再另存。

### 存档写到哪里

检查点和事件存档共用一个文件 `shelf_auto.hoi4`，不会动游戏自己的自动存档。
新存档会替换这个文件，历史功能把每个版本保留为 `SS-shelf_auto-...`。
手动存档请不要使用 `shelf_auto` 这个名字。

- 文件始终写在本地，即使自动存档设在云端也一样。
- 它不占用 `keep_manual` 的名额，原件也不会被压缩移除。
- 铁人模式和多人游戏中不会启用。两者均未实机测试。
- 仅支持 HOI4 1.20.2.1 的 Windows 版。
  游戏更新后，日志会提示 `unsupported game build`，这两项功能保持关闭，其他功能不受影响。

### 自定义名字

`save_name` 决定历史版本在读档列表里的名字。想要简短的中文名字，可以这样写：

```toml
save_name = "{label} {slot} {month}-{day} {hour}.{minute}"

[shelf.label_names]
war = "战争"
talks = "和谈"
peace = "和平"
justify = "正当化"
fronts = "调兵"
before = "{events}前"
after = "{events}后"
```

开战前存的一份就会显示为 `战争前 shelf_auto 12-31 14.29`。

| 占位符 | 含义 |
| --- | --- |
| `{label}` | 事件标签，没有事件时为空 |
| `{name}` | 完整的内部名字，如 `SS-manual-20261231-062902-62bd5abb`，其中时间为 UTC |
| `{slot}` | 原存档的名字 |
| `{id}` | 短编号 |
| `{year}` `{month}` `{day}` `{hour}` `{minute}` `{second}` | 游戏写出这份存档的本地时间 |

- 只改变显示的名字，已有的历史版本也会跟着变。离线恢复始终使用内部名字。
- 如果两份存档会重名，或已有同名的真实存档，插件会在后面加上短编号。
- 名字里不能有 `/ \ : < > * ? "` 和竖线。格式无效时使用默认名字，并在 `plugins/shelf.log` 中说明。
- `archive = true` 压缩的旧档保持原名。

### 事件标签

如需外交标签，将 `optional-events/mod` 合并到「文档」中的 HOI4 用户目录，使 `mod` 与 `save games` 同级。
在启动器当前播放集中启用 **HOI4 Save Shelf - Event Markers**。
此模组会改变游戏校验和，仅限非铁人单机使用。
卸载时先禁用，再删除 `mod/shelf_events.mod` 和 `mod/shelf_events`。

- `War`、`Talks`、`Peace` 分别表示宣战、和谈开始、和谈结束。
  `Goal` 标记首次观察到正在制造战争目标的那一天，重叠的目标可能合并。
- `Front` 无需额外模组，仅支持文本档。
  统计军团、元帅组、战区或前线命令指派发生变动的已有玩家部队。
  单换指挥官或单纯边界推进不计。游戏日期倒退时跳过比较。
  同一游戏小时内的调整仍会计数，因此同小时读档有可能误报。
- `Before` 和 `After` 标记信号前后可用的历史版本。
  例如 15:00 宣战，前后两次存档分别在 12:00 和 18:00，标签就加在这两份存档上。
  插件不会强制保存。信号可能合并、延迟或缺少一侧存档。
  按名称恢复时，使用历史日志中从 `SS-` 开始的完整文件名，去掉事件标签。

## 使用与排错

旧档按战役和格式分组，每组最多 10 个。
若差量比完整归档节省不足 25%，就从该存档开始新的一组。
不支持的文件和压完反而变大的文件保留原件。
读取时按 1 MiB 分块解压，不生成整份临时存档。
压缩、主动恢复和新存档仍需要磁盘空间。
遇到空间不足请在别处腾出空间再重试。
恢复时应预留原件总大小外加至少 64 MiB。

若在压缩期间重启游戏，未处理的存档会保留原件。
Proton 下新一局有时无法启动后台进程，插件有限次重试后会记录 `Worker deferred`。
保持 `archive = true`，等旧进程结束。
下次后台进程成功启动且游戏正常退出时，会重新扫描整个目录，按当时的保留设置处理，其余符合条件的旧档自动补做。
无需重新存档。
若等旧进程结束后再启动仍反复出现提示，请检查两处日志，并确认后台程序的 EXE 文件已安装。

请在游戏里删除或覆盖存档。
关闭自动归档后仍会处理删除，恢复时也会跳过已删除的存档。
有其他存档依赖的快照会隐藏，等最后一个依赖消失后再回收。
不要手动删除单个归档或标记文件。

若没有新日志，检查 `plugins/shelf.log`、加载器日志、目录层级和 Proton 启动选项。
游戏更新后若提示不支持 PhysFS 导出，请用离线恢复。
删除失败时请保留归档，检查日志再操作。

## 恢复、升级与卸载

先关闭游戏，再设为 `archive = false` 和 `history = false`。
等上一个后台进程结束，包括其他 Wine 前缀中的进程。
若已有同名文件，必须同时匹配内容和修改时间。
不同版本或仅大小写不同的重名归档会报告恢复不完整。
仅大小写不同的重名归档，可在不同备份副本中按准确大小写逐个恢复。
请保留全部归档，另做备份后排查冲突，再卸载。

- **通过游戏恢复** — 新建 UTF-8 文件 `plugins/hoi4_shelf_restore.txt`。
  第一行填写包含 `.hoi4` 的准确文件名，或填 `*` 恢复全部。
  启动游戏并正常退出，等待后台进程结束，确认日志出现 `Restore finished`，再删除请求文件。
- **离线恢复** — 关闭游戏，在游戏目录打开 PowerShell。
  也可以直接在新解压的安装包中运行，无需游戏或加载器。
  从备份恢复或重定向了「文档」时，请修改路径。

```powershell
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Paradox Interactive\Hearts of Iron IV\save games'
& .\plugins\hoi4_shelf_worker.exe --restore "$saves" '*' | Out-Null
$LASTEXITCODE
```

Linux 已安装 Wine 时，使用实际存档目录的绝对路径。
下面的例子适用于共享原生存档的情况，在解压目录中执行。

```sh
saves="$HOME/.local/share/Paradox Interactive/Hearts of Iron IV/save games"
wine plugins/hoi4_shelf_worker.exe --restore "$(winepath -w "$saves")" '*'
```

把 `'*'` 换成带引号的文件名即可单独恢复。
后台进程没有窗口，退出码 1 表示失败或仅部分恢复。
请检查两处日志、同名冲突，并在游戏里验证结果。

卸载、切回 Linux 原生版或重建 Proton 前缀前，先恢复全部并验证原件。
升级时只替换本插件的 DLL 和 EXE，保留 TOML 或旧版 INI。
卸载时移除这两个文件、对应 TOML、旧版 INI 和恢复请求文件。
保留共享加载器、其他插件及归档备份。
取消订阅不会移除手动复制的文件。
