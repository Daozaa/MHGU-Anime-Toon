# MHGU Anime Toon

**MHGUXX-Relink · Windows x64 / Android ARM64** · [下载 v10.1.1](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v10.1.1) · [安装说明和源码](mhguxx-relink/README.md)

Relink v10.1.1 可从「F1 → 模组 → 运行时模组 → Anime Toon → 设置」直接调节自阴影、预设和材质。适用于支持相应 Runtime Mods 接口的 Relink，推荐 Windows 1.1-preview。

给兼容平光材质的角色 Mod 加上可调卡通光照。光照方向随镜头转动，支持亮暗、过渡、渐变配色、暗部透色、描边光和丝绸高光调节。

v9.3.1 将所有内置风格和重置后的阴影色统一为 RGB 75、27、27。「卡通自阴影」排在首位，也是首次安装和全部重置的默认风格。它会开启角色自阴影和人物辉光。「卡通」关闭自阴影和两种辉光。边缘辉光可单独开启，内置预设默认关闭。「全部重置」恢复默认参数并保留自定义预设。

在 Windows Recomp 0.23.5 和 0.22.3 上自动记忆当前效果，支持六个自定义预设。按 Insert 打开 Forge → Plugin UI → Anime Toon → 我的预设。与衣橱配合时请使用 1.8.0。

v9.3 将 Forge 固定占用从 19.43 MiB 降至 2.85 MiB。描边、遮挡剪影和人物辉光首次使用时分别申请游戏内存。法线和材质遮罩按需加载，保留全部贴图级别。

v8.15 让兼容的半透明平光衣物接收自阴影。在库拉蒂的蓝色裙摆上，头发和上身的投影会随动作移动，裙尾保留原有透明度。村庄和任务的平光颜色都按场景补偿。

## 下载

| 游戏版本 | 下载 |
| --- | --- |
| MHGU Recomp 0.23.5 / 0.22.3，内置 Forge 2.0，GU 1.4.0 游戏数据 | [正式发布页](https://github.com/Daozaa/MHGU-Anime-Toon/releases) · [v9.3.1 说明](recomp-0.22.3/README.md) |
| MHGU Recomp 0.20.5，内置 Forge 2.0，GU 1.4.0 游戏数据 | [Anime Toon v8.1.1](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v8.1.1) |
| MHGU Relink 0.3.4，`0.3.4-20261118-autor-sheathe` 构建 | [Anime Toon v5.4](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v5.4) |
| MHGU Recomp 0.17.9 | [Anime Toon v5.3](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v5.4) |

## v9.3.1 · Recomp 0.23.5 / 0.22.3

- 在「自阴影与辉光参数 → 阴影分区」中分别调节皮肤、头发、金属和未标记区域的高光与边缘光。四个分区均可单独重置。
- 法线强度默认 100%。自阴影强度 25%，受光面亮度 115%，柔和度、明暗过渡和背光面强度均为 100%，默认阴影色为 RGB 75、27、27。旧默认色会在加载配置或应用预设时更新。
- 适配[猎人衣橱](https://github.com/Daozaa/MHGU-Hunter-Wardrobe)。切换同一套号的外观时，从各自目录读取法线和材质遮罩。贴图缓存扩至 48 MiB、64 张。
- 可搭配[人物渲染修复](https://github.com/Daozaa/MHGU-Character-Render-Fix) v2。独立使用 Anime Toon 也可以。

[安装、升级和参数表](recomp-0.22.3/README.md) · [历史版本](https://github.com/Daozaa/MHGU-Anime-Toon/releases)

## 源码与构建

- [Recomp 0.23.5 / 0.22.3](recomp-0.22.3/README.md)
- [Recomp 0.20.5](recomp-0.20.5/README.md)
- [Relink 0.3.4](relink-0.3.4/使用说明.md)
- [Recomp 0.17.9](recomp-0.17.9/使用说明.md)

## 许可

GPL-3.0，见 `LICENSE`。Copyright (C) 2026 Daze。
