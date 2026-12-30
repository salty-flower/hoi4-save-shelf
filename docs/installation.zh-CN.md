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
两项配置都放在 `[shelf]` 下。

<!-- shelf-options -->
| 配置项 | 默认值 | 含义 |
| --- | --- | --- |
| `archive` | `false` | 设为 `true` 后，正常退出游戏会压缩符合条件的旧档，校验成功才移除原件。设为 `false` 则停止自动压缩，仍可读写已有归档。 |
| `keep_manual` | `30` | 正整数，最小为 1。在所有自动存档之外，跨战役按修改时间保留这么多份最新手动存档原件。 |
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

先设为 `archive = false` 并关闭游戏。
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
