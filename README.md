# MHGU Anime Toon

给兼容的平光角色 Mod 加上基于镜头方向的卡通光照。运行时按实际绘制识别材质，新角色使用兼容的平光材质即可，无需把角色名加入名单。

## 下载与安装

在 [GitHub Releases](https://github.com/Daozaa/MHGU-Anime-Toon/releases/latest) 按游戏版本下载 Windows 包。

| 游戏版本 | 下载包 |
| --- | --- |
| MHGU Relink 0.3.4，`0.3.4-20261118-autor-sheathe` 构建 | `MHGU_Anime_Toon_v5.4_Relink_0.3.4.zip` |
| MHGU Recomp 0.17.9 | `MHGU_Anime_Toon_v5.3_Recomp_0.17.9.zip` |

关闭游戏，解压 ZIP，双击 `Install.cmd` 并选择游戏可执行文件所在目录。安装器会安装 Windows 着色模块和 Forge 面板，保留已有调参。安装后直接启动游戏。

## 游戏内调参

按 **Insert → Plugin UI → 卡通光照**。可以实时调节亮暗、明暗分界、过渡宽度和渐变配色，或取消勾选「启用光照」即时关闭。设置自动保存。「默认参数」恢复随包发布的画风。

支持冷紫、暖色和自定义 Ramp。自制横向 PNG 时从左到右对应暗面到亮面。将图片放在 `engine_modules/anime_toon`，在同目录 `anime_toon.ini` 设好 `RampFile`，重启后在面板选择「自定义」。可与人物渲染修复补丁同时使用。

## 源码

两个目标的目录都包含构建脚本、着色模块源码、Forge 面板及 Ramp。构建需要 Zig 0.15.2，详细命令见各目录的使用说明。

- [Relink 0.3.4](relink-0.3.4/使用说明.md)
- [Recomp 0.17.9](recomp-0.17.9/使用说明.md)
