# Anime Toon 10.0.0-beta.7 · MHGUXX-Relink

GU 1.4.0 / 作者 BY_Daze／岛子乐

本版使用 Relink 原生 Runtime Mods。Windows x64 版已通过村庄和任务回归。双平台包另含 Android ARM64 预览库，已完成交叉编译，尚无 Android 实机验证。

## 人物渲染修复

beta.6 修复训练场等场景下，低机位靠近猎人时画面下方的浅色布料和金属饰件大面积发白的问题。游戏先提亮再压暗的叠色会让中间画面的高光丢失细节。现在按绘制顺序逐层估算亮度上限，在过曝前平滑收住高光。保留地图原有的暗角和色调，不需要改动原有预设。平光回退、半透明和卡通材质共用这一步处理。

beta.5 将人物渲染修复 v2 并入 Anime Toon，同一个 DLL 负责材质识别和绘制。匹配的平光装备可使用曝光补偿，猎人与武器的兼容材质可使用双面绘制、Alpha 裁切阴影和半透明深度修复。半透明材质保留原贴图 Alpha，修复同深度穿出以及任务中的额外减色。

关闭「卡通着色」后，兼容的原版平光装备仍按人物渲染修复处理。更新前请停用旧 Anime Toon NRO 和独立的「人物渲染修复」插件 `character_render_fix.nro`，它们共用部分绘制入口。

## Windows 安装和启动

1. 关闭游戏。解压完整包，运行 Install.cmd，选择含 mhguxx-relink.exe 的文件夹。程序只安装着色器，保留已有启用列表、用户设置和自定义 ramp.txt。
2. 如果系统不允许运行脚本，可手动复制包内 `runtime_mods/anime-toon` 到启动器的 `runtime_mods` 目录。在 `runtime_mods/enabled.txt` 单独添加一行 `anime-toon`，保持原有条目。列表用 UTF-8 无 BOM 保存。
3. 启动后按 **F1 → 模组 → Anime Toon · 打开面板**。点「内置预设」可切换四个风格。数值支持左右拖动，长页面支持滚动。在新版 Daozaa 分支上，打开调色面板后启动器设置自动隐藏。按 F1 在两者之间往返，保留已展开的分组。按 Esc 或点 × 关闭调色面板，再从启动器设置按 F1 继续游戏。旧版启动器按 F1 会收起面板。
4. 暂停使用时，在「模组 → 运行时模组」停用 Anime Toon。使用 `enabled.txt` 控制加载的旧版启动器，移除单独的 `anime-toon` 行后重启。依赖本模组的扩展也需同时停用。

本包不含人物、武器或随从外观。需要兼容平光材质的外观才能看到完整效果。普通资源替换包仍放在 `mods/<名称>/romfs/nativeNX/...` 下，保留原有 arc、anime_toon/normals 和 anime_toon/masks 目录结构。如同时安装猎人衣橱 3.0 原生版，着色器通过只读接口按当前外观取得法线和材质遮罩。衣橱的分类文件夹可自由调整，外观无需另放到启动器的 mods。

## Android 预览包

使用 Relink `0.26.0-preview` ARM64 或更新的兼容版本及 GU 1.4.0。关闭游戏，将双平台包中的 `runtime_mods/anime-toon` 整个复制到 Relink 文件目录内的 `runtime_mods`。重启后在「设置 → 模组」打开 Anime Toon 面板。新版 Relink 会自动加载新目录，先前手动停用的模组可在「运行时模组」重新启用。与猎人衣橱联动时也安装衣橱的双平台包。

## 渲染和配置

打开「运行状态与资源」查看模组申请的游戏内存、法线和遮罩用量、相同贴图复用次数及分配失败次数。用量不等于显卡显存。若启动器支持 rm_native_guest_arena_stats，还会显示所有 Runtime Mods 的在用量和可复用空间，后者不含尚未分配的共享堆。

配合猎人衣橱 3.0.0-beta.4，法线和遮罩在一次只读映射中完成校验和上传。只有类型、头信息、有效载荷全部相同时才共用纹理，保留原分辨率、格式和 mip 层级。旧版衣橱继续使用原读取接口。两个新版面板切换时自动关闭前一个。

- 首次安装使用「卡通自阴影」，自阴影色 RGB 75、27、27，人物辉光与自阴影联动，边缘辉光独立且默认关闭。原版猎人不参与人物辉光提取。
- 选档和实战分别匹配着色器。保留猎人、武器、随从分项，法线、遮罩、描边、剪影、AO、半透明受影与曝光补偿。场景空气透视默认关闭，不随预设切换。
- 支持卡通自阴影、卡通、写实、写实2 和六个自定义槽。「全部重置」需再次确认，保留自定义槽。
- 配置与预设保存在 `runtime_mods/anime-toon/data/anime_toon_a.bin` 和 `anime_toon_b.bin`，采用交替保存、原子替换和写后校验。兼容 9.4.0 的配置记录。迁移时关游戏，将原 save_0 下这两个文件复制到空的 data 目录，已有新版配置请先备份。模组不会改写角色存档。
- 启动器首次运行可能自动把 %APPDATA% 下的 MHGURecomp 目录改名为 MHGUXX-Relink。需保留两个独立进度时，请先备份。

## 自检

打开启动器目录内的 log.txt，查找 `Native x64 rendering ready: 22 NVN routes`，确认绘制入口已接通。`[Character Render Fix] Integrated` 行显示准备好的平光程序与 Alpha 投影配对数。遇到 `Cannot attach` 时，检查旧 Anime Toon 或独立人物渲染修复是否还在启用。遇到 `Unsupported Relink native ABI` 时，请记录启动器提交号和接口版本。

渲染依赖 Relink 的 `hle_lookup_impl`、`hle_register`、GU 1.4.0 的 NVN 函数表和 CPU 布局。支持原生接口 v13 和 v17。原生模组在游戏进程内运行，仅启用可信来源的模组。

## 开发者

使用 Zig 0.15.2 和 Python 3.12，运行 `python build.py --zig zig --out out` 构建 Windows 版。加上 `--ndk <Android NDK r28 或更新版本的目录>` 可同时构建 Android ARM64。运行 `python package.py --build out --dist dist` 打包。请用独立输出目录，构建脚本会写入测试用的单模组 enabled.txt。扩展接入见 sdk/README.md。

Anime Toon 代码随附 GPL-3.0 许可证。人物渲染修复的原始许可见 CHARACTER-RENDER-FIX-LICENSE.txt。host 目录含 MHRelink/MHGUXX-Relink 提交 bda3906c 的接口头及 cpu.h 节选，随附木兰宽松许可证第 2 版。
