# MHGU Anime Toon

给兼容平光材质的角色 Mod 加上可调卡通光照。光照方向随镜头转动，支持亮暗、过渡、渐变配色、暗部透色、描边光和丝绸高光调节。

## 下载

| 游戏版本 | 下载 |
| --- | --- |
| MHGU Recomp 0.20.5，内置 Forge 2.0，GU 1.4.0 游戏数据 | [Anime Toon v6.4](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v6.4) |
| MHGU Relink 0.3.4，`0.3.4-20261118-autor-sheathe` 构建 | [Anime Toon v5.4](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v5.4) |
| MHGU Recomp 0.17.9 | [Anime Toon v5.3](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v5.4) |

## 安装 v6.4

- **Windows** 退出游戏，将 ZIP 中的整个 `Anime_Toon` 文件夹放入游戏的 `mods` 目录，再启动游戏。若已有同名旧版，先备份并将旧文件夹移出 `mods`。
- **Android** 在 Recomp 设置的 Android 页选择「导入 Mod（ZIP）」，导入原 ZIP 后重启。Windows 已验证，Android 尚未实机验证。

如需保留 v6.0 至 v6.3 的调参和自定义渐变，更新前备份 `romfs/nativeNX/anime_toon/` 下的 `settings.bin` 和 `ramp.txt`，更新后放回同一目录。

Windows 按 **Insert → Plugin UI → 卡通光照** 打开面板。Android 从 Recomp 设置的 **Mods → 打开 Forge 菜单** 进入。改动会自动保存，「默认参数」恢复随包发布的 18 项预设。

v6.4 支持与人物渲染修复 v1.6 同时使用，兼容材质的角色可保留双面颜色、深度和屏幕阴影绘制。游戏会自动识别匹配的平光 Base Color 不透明或镂空材质。

## 源码与构建

- [Recomp 0.20.5](recomp-0.20.5/README.md)
- [Relink 0.3.4](relink-0.3.4/使用说明.md)
- [Recomp 0.17.9](recomp-0.17.9/使用说明.md)

