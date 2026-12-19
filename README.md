# MHGU Anime Toon

给兼容平光材质的角色 Mod 加上可调卡通光照。光照方向随镜头转动，支持亮暗、过渡、渐变配色、暗部透色、描边光和丝绸高光调节。

v8.14.1 修复「猎人」开关。取消勾选会同时停用猎人的着色、自阴影、描边、遮挡剪影和两种辉光。人物辉光默认开启，边缘辉光默认关闭。两种辉光只在读档进入游戏后生效，存档选择界面暂停。

## 下载

| 游戏版本 | 下载 |
| --- | --- |
| MHGU Recomp 0.22.3，内置 Forge 2.0，GU 1.4.0 游戏数据 | [Anime Toon v8.14.1](https://github.com/Daozaa/MHGU-Anime-Toon/releases) |
| MHGU Recomp 0.20.5，内置 Forge 2.0，GU 1.4.0 游戏数据 | [Anime Toon v8.1.1](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v8.1.1) |
| MHGU Relink 0.3.4，`0.3.4-20261118-autor-sheathe` 构建 | [Anime Toon v5.4](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v5.4) |
| MHGU Recomp 0.17.9 | [Anime Toon v5.3](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v5.4) |

## v8.14.1 · Recomp 0.22.3

- 在「角色自阴影 → 阴影分区」中分别调节皮肤、头发、金属和未标记区域的高光与边缘光。四个分区均可单独重置。
- 法线强度默认 100%。自阴影强度 25%，亮面亮度 115%，柔和度、明暗过渡和背光面强度均为 100%，颜色为 RGB 27、37、75。
- 适配[猎人衣橱](https://github.com/Daozaa/MHGU-Hunter-Wardrobe)。切换同一套号的外观时，从各自目录读取法线和材质遮罩。贴图缓存扩至 48 MiB、64 张。
- 可搭配[人物渲染修复 v1.12](https://github.com/Daozaa/MHGU-Character-Render-Fix/releases/tag/v1.12)。独立使用 Anime Toon 也可以。

[安装、升级和参数表](recomp-0.22.3/README.md) · [历史版本](https://github.com/Daozaa/MHGU-Anime-Toon/releases)

## 源码与构建

- [Recomp 0.22.3](recomp-0.22.3/README.md)
- [Recomp 0.20.5](recomp-0.20.5/README.md)
- [Relink 0.3.4](relink-0.3.4/使用说明.md)
- [Recomp 0.17.9](recomp-0.17.9/使用说明.md)

## 许可

GPL-3.0，见 `LICENSE`。Copyright (C) 2026 Daze。
