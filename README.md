# MHGU Anime Toon

给兼容平光材质的角色 Mod 加上可调卡通光照。光照方向随镜头转动，支持亮暗、过渡、渐变配色、暗部透色、描边光和丝绸高光调节。

## 下载

| 游戏版本 | 下载 |
| --- | --- |
| MHGU Recomp 0.20.5，内置 Forge 2.0，GU 1.4.0 游戏数据 | [Anime Toon v7.2](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v7.2) |
| MHGU Relink 0.3.4，`0.3.4-20261118-autor-sheathe` 构建 | [Anime Toon v5.4](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v5.4) |
| MHGU Recomp 0.17.9 | [Anime Toon v5.3](https://github.com/Daozaa/MHGU-Anime-Toon/releases/tag/v5.4) |

## 安装

- **Windows** 退出游戏后，把压缩包里的 `Anime_Toon` 文件夹放进 Recomp 的 `mods` 目录。更新时可以把旧文件夹移到 `mods` 外备份，再将旧版的 `romfs/nativeNX/anime_toon/settings.bin` 和 `ramp.txt` 复制到新版相同位置。
- **Android** 在 Recomp 设置的 Android 页选择「导入 Mod（ZIP）」，导入后重启。v7.2 已在 Windows Recomp 0.20.5 验证。

## 游戏内设置

Windows 按 **Insert**，也可从 Recomp 设置的 **Mods → 打开 Forge 菜单** 进入。打开 **Plugin UI → Anime Toon**。顶部可分别启用猎人和随从猫，存档预览跟随猎人开关。修改会自动保存。

- **整体调色** 在卡通光照、彩色 AO、边缘光和高光合成后统一调整角色色相、饱和度、亮度、对比度和伽马。亮度与色相的中性值是 0，其余为 100%。伽马高于 100% 时会提亮中间调。「重置调色」只恢复本组默认，分别为色相 0°、饱和度 105%、亮度 −5%、对比度 105%、伽马 95%。
- **环境光遮蔽** 调节接触阴影的强度、范围和颜色。默认范围为 5，默认强度为 100%，颜色是 `#A33B3B`。强度设为 0 可关闭。存档选择界面使用预览猎人绘制的深度。
- **镜头光照与阴影** 可调亮暗面亮度、暗面范围、过渡宽度、光源方向、暗面补光和渐变配色。
- **边缘光与高光** 边缘光强度最高 150%，宽度控制覆盖范围，硬度独立控制过渡。硬度 0% 过渡最柔和，100% 轮廓最清晰，默认为 75%。

本 Mod 识别兼容的平光角色材质，对不透明和镂空材质使用卡通光照，对支持的半透明材质也应用整体调色并保留原有透明度。同时启用人物渲染修复时，可继续使用修复补丁的双面显示和透明合成。

自定义渐变使用 `romfs/nativeNX/anime_toon/ramp.txt`。从上到下填写暗部、过渡区和亮部的三行 RGB，每行填三个 0 至 255 的整数。保存后重启游戏，再从「渐变配色」选择「自定义」。

## 源码与构建

- [Recomp 0.20.5](recomp-0.20.5/README.md)
- [Relink 0.3.4](relink-0.3.4/使用说明.md)
- [Recomp 0.17.9](recomp-0.17.9/使用说明.md)

