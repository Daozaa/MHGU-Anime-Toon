# Anime Toon 10.1.2 · MHGUXX-Relink

GU 1.4.0 / 作者 BY_Daze／岛子乐

本版使用 Relink 原生 Runtime Mods。Windows x64 版已通过村庄和任务回归。双平台包另含 Android ARM64 预览库，已完成交叉编译，尚无 Android 实机验证。

10.1.2 使用 Relink 的可展开设置分类。柔化、强度、渲染质量和自阴影开关直接显示，预设、材质遮罩、描边和分对象参数按类展开。使用尚未支持 `settings_groups.ini` 的 Relink 时，仍会显示原有的平铺设置页。

## 自阴影

原版日光深度图和屏幕阴影均使用九点加权滤波。深度图比较的偏移随几何表面和光线的夹角变化，减少斜着照到表面时的锯齿和噪点。省电模式沿用单点采样。

在 Anime Toon 的 F1 设置页调整柔化、强度和深度偏移倍率。三项默认均为 1，叠加在预设的原有设置上。10.1.1 将预设、分对象着色、材质遮罩、描边和辉光等调节项直接注册到 Relink 的 F1 设置页。现有配置和自定义预设槽可继续使用。

## 人物渲染修复

beta.6 修复训练场等场景下，低机位靠近猎人时画面下方的浅色布料和金属饰件大面积发白的问题。游戏先提亮再压暗的叠色会让中间画面的高光丢失细节。现在按绘制顺序逐层估算亮度上限，在过曝前平滑收住高光。保留地图原有的暗角和色调，不需要改动原有预设。平光回退、半透明和卡通材质共用这一步处理。

beta.5 将人物渲染修复 v2 并入 Anime Toon，同一个 DLL 负责材质识别和绘制。匹配的平光装备可使用曝光补偿，猎人与武器的兼容材质可使用双面绘制、Alpha 裁切阴影和半透明深度修复。半透明材质保留原贴图 Alpha，修复同深度穿出以及任务中的额外减色。

关闭「卡通着色」后，兼容的原版平光装备仍按人物渲染修复处理。更新前请停用旧 Anime Toon NRO 和独立的「人物渲染修复」插件 `character_render_fix.nro`，它们共用部分绘制入口。

## 安装与启动

1. 关闭游戏。把安装 ZIP 的内容直接解压到 Relink 的 `runtime_mods`，确认路径为 `runtime_mods/anime-toon/mod.ini`。更新时合并同名目录并覆盖包内文件，已有 `data` 和自定义 `defaults/ramp.txt` 会保留。
2. 启动游戏，Relink `0.26.0-preview` 或更新的兼容版本会自动加载模组。在 Windows 按 **F1 → 模组 → 运行时模组 → Anime Toon → 设置**。支持原生浮点滑块的 Relink 可拖动或输入精确数值。预设和常用开关在列表前部，向下滚动可调节渲染参数。
3. 曾经手动停用时，在「模组 → 运行时模组」重新启用并重启。只支持通过 `enabled.txt` 启用模组的旧版 Relink，需要在文件中增加 `anime-toon` 一行。

本包不含人物、武器或随从外观。需要兼容平光材质的外观才能看到完整效果。普通资源替换包仍放在 `mods/<名称>/romfs/nativeNX/...` 下，保留原有 arc、anime_toon/normals 和 anime_toon/masks 目录结构。如同时安装猎人衣橱 3.0 原生版，着色器通过只读接口按当前外观取得法线和材质遮罩。衣橱的分类文件夹可自由调整，外观无需另放到启动器的 mods。

## Android 预览包

使用 Relink `0.26.0-preview` ARM64 或更新的兼容版本及 GU 1.4.0。把双平台 ZIP 的内容解压到 Relink 文件目录内的 `runtime_mods`。重启后在「设置 → 模组 → 运行时模组 → Anime Toon」访问设置。与猎人衣橱联动时也安装衣橱的双平台包。

## 渲染和配置

打开「运行状态与资源」查看模组申请的游戏内存、法线和遮罩用量、相同贴图复用次数及分配失败次数。用量不等于显卡显存。若启动器支持 rm_native_guest_arena_stats，还会显示所有 Runtime Mods 的在用量和可复用空间，后者不含尚未分配的共享堆。

配合猎人衣橱 3.0.0，法线和遮罩在一次只读映射中完成校验和上传。只有类型、头信息、有效载荷全部相同时才共用纹理，保留原分辨率、格式和 mip 层级。旧版衣橱继续使用原读取接口。

- 首次安装使用「卡通自阴影」，自阴影色 RGB 75、27、27，人物辉光与自阴影联动，边缘辉光独立且默认关闭。原版猎人不参与人物辉光提取。
- 选档和实战分别匹配着色器。保留猎人、武器、随从分项，法线、遮罩、描边、剪影、AO、半透明受影与曝光补偿。场景空气透视默认关闭，不随预设切换。
- 支持卡通自阴影、卡通、写实、写实2 和六个自定义槽。调节与应用预设会即时预览，通过 F1 的「保存」提交或用「放弃」恢复。「保存到预设槽」独立保存当前效果，覆盖已有槽时要再按「确认覆盖预设」。恢复全部默认效果会保留自定义槽。
- 在 Relink 的 Windows 1.1-preview 中可以应用预设及复制共用参数。这些操作需要宿主提供 F1 草稿写入接口。旧宿主仍可直接调节已注册的控件。
- 自定义色阶可把 `defaults/ramp-example.txt` 复制为 `defaults/ramp.txt` 后编辑。已有的 `ramp.txt` 优先读取。
- 配置与预设保存在 `runtime_mods/anime-toon/data/anime_toon_a.bin` 和 `anime_toon_b.bin`，采用交替保存、原子替换和写后校验。兼容 9.4.0 的配置记录。迁移时关游戏，将原 save_0 下这两个文件复制到空的 data 目录，已有新版配置请先备份。模组不会改写角色存档。
- 启动器首次运行可能自动把 %APPDATA% 下的 MHGURecomp 目录改名为 MHGUXX-Relink。需保留两个独立进度时，请先备份。

## 自检

打开启动器目录内的 log.txt，查找 `Native x64 rendering ready: 22 NVN routes`，确认绘制入口已接通。`[Character Render Fix] Integrated` 行显示准备好的平光程序与 Alpha 投影配对数。遇到 `Cannot attach` 时，检查旧 Anime Toon 或独立人物渲染修复是否还在启用。遇到 `Unsupported Relink native ABI` 时，请记录启动器提交号和接口版本。

渲染依赖 Relink 的 `hle_lookup_impl`、`hle_register`、GU 1.4.0 的 NVN 函数表和 CPU 布局。支持原生接口 v13 和 v17。原生模组在游戏进程内运行，仅启用可信来源的模组。

## 开发者

使用 Zig 0.15.2 和 Python 3.12，运行 `python build.py --zig zig --out out` 构建 Windows 版。加上 `--ndk <Android NDK r28 或更新版本的目录>` 可同时构建 Android ARM64。运行 `python package.py --build out --dist dist` 打包。请用独立输出目录，构建脚本会写入测试用的单模组 enabled.txt。扩展接入见 sdk/README.md。

Anime Toon 代码随附 GPL-3.0 许可证。人物渲染修复的原始许可见 CHARACTER-RENDER-FIX-LICENSE.txt。host 目录含 MHRelink/MHGUXX-Relink 提交 bda3906c 的接口头及 cpu.h 节选，随附木兰宽松许可证第 2 版。
