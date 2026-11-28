# Anime Toon v6.4 · Recomp 0.20.5

需要 Python 3 和 Zig 0.15.2。在当前目录执行下面的命令。Zig 已加入 PATH 时可省略 `--zig`。

```powershell
python build.py --zig '<zig.exe 路径>' anime_toon.c build/anime_toon.nro
```

将生成的 `anime_toon.nro` 放入已解压的 v6.4 Mod 文件夹中的 `Anime_Toon/romfs/nativeNX/plugins/`。发布预设记录在 `preset.json`，面板「默认参数」读取 `toon_controls.h` 中的值。若修改了源码中的默认参数，可移走本地 `settings.bin` 让插件重新创建默认配置，或在面板点「默认参数」。

安装及目标版本见[仓库首页](../README.md)。
