# 发布指南 · Maintainer checklist

## GitHub 预览版

1. 在 package.nix 修改版本，更新 CHANGELOG.md 及两种语言的兼容性说明。
   更换加载器时重新核对来源、许可、上游 ZIP 及内部 DLL 的 SHA-256。
2. 运行 `nix build`、`wine result/tests/shelf-tests.exe` 和 `(cd result/release && sha256sum -c SHA256SUMS)`。
   在隔离存档目录测试全新安装、与加速器和输入法共存、归档后重启、删除、覆盖及离线恢复。
   开启历史，验证同名覆盖、自动档轮换、删除后退出与重启。
   启用 Event Markers 后，载入宣战前后两份历史档并对照外交状态。
   开启检查点，关闭原版自动保存，验证定时存档、读回旧档后重玩同一天、返回主菜单后重新开局。
   游戏更新后，先逐项重新确认 `src/game.hpp` 中的函数、对象字段和虚表地址，再登记新版本的 SHA-256。
   随后实测宣战、正当化和跨战区调动，确认 `autosave.hoi4` 未被改动。
   不向 GitHub 上传真实存档或个人日志。
3. 推送 main，确认 CI 通过后创建与版本一致的 v 标签并推送。
   标签工作流在 Windows 合成测试成功后生成预发布草稿。
   检查双语说明和两个附件后发布，保持 Pre-release 标志。
4. 使用同一次构建的 workshop 目录，逐字节比对 ZIP 和公开附件。
   上传前复制到可写的本地暂存目录，避免直接使用 Nix store 的软链接。

## 首次上传创意工坊

先核对当前游戏和 Steam 对本机插件的分发要求。
不要把 Steam 登录信息或私有上传配置放进代码仓库或 CI。

使用官方 Steam 客户端时，可在 Paradox Launcher 的模组工具创建本地模组，
把暂存目录内容放入本地模组目录，保留启动器在外部生成的路径配置。
选择上传至 Steam Workshop，确认首次可见性为私有。
若无法预设私有，改用下方流程。

Aurora [当前核对的版本](https://github.com/mollie2999/Aurora/blob/aff44337c2c3564eda045cc3d9543d1128e14b4e/docs/steam-compatibility.md#L280-L285)
未实现多文件 Workshop depot 上传。
本项目需同时分发描述文件、封面和 ZIP。
通过 Aurora 托管的游戏与启动器尚未实测上传。

### SteamCMD 私有上传

在暂存目录之外新建本地 VDF，替换为实际绝对路径。
首次使用 0 创建条目，visibility 2 指定私有。

```vdf
"workshopitem"
{
    "appid" "394360"
    "publishedfileid" "0"
    "contentfolder" "/absolute/path/to/workshop"
    "previewfile" "/absolute/path/to/workshop/thumbnail.png"
    "visibility" "2"
    "title" "HOI4 Save Shelf (Preview)"
    "description" "One-time manual installation required. 需要一次性手动安装。"
    "changenote" "Private installation test"
}
```

在本机交互式启动 SteamCMD，使用拥有游戏的账号登录并完成 Steam Guard。
执行 `workshop_build_item "/absolute/path/to/item.vdf"`。
成功后保留写回的 publishedfileid，并在下一版的 descriptor.mod 中设置对应 remote_file_id。
出现超时先检查个人 Workshop 条目，避免重复创建。
后续更新沿用同一 ID。
账号本人阅读并决定是否接受 [Workshop 协议](https://steamcommunity.com/sharedfiles/workshoplegalagreement)。

检查页面仍为私有，填入 workshop 下两份文案，并补上条目 ID 和下载目录。
用独立安装目录验证订阅下载、手动安装、保留配置升级、恢复、卸载和取消订阅。
记录游戏版本及平台，确认通过后再切换公开。
参阅 [Steam 官方上传与更新说明](https://partner.steamgames.com/doc/features/workshop/implementation)。
