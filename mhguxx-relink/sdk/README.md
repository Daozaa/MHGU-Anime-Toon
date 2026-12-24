# Anime Toon Relink 扩展 API v1

扩展也可以作为独立 Runtime Mod 发布。这里的 v1 是 Windows x64 C 接口。ARM32 插件的回调逻辑可以复用，原先的 NRO 需要改为 DLL 并重新编译。

1. 复制 observer.c 与 mod.ini，保留 anime_toon_ext.h 及 host 目录。将示例的模组 ID、DLL 名、扩展 ID 改成自己的值。在清单的 dependencies 中声明 anime-toon 依赖。
2. 在自己的 rmod_init 里查询注册入口。支持 rm_native_query_interface 的分支可按模组 ID anime-toon、接口名 anime-toon.register、ABI 1、长度 sizeof(AtxService) 查询。定义 ATX_RELINK_DISCOVERY 启用该声明。群版使用已加载 anime_toon.dll 的 `anime_toon_register_v1`。将 ATX_ENTRY 定义的函数传入注册入口，成功返回 0，失败返回负数。须在首帧前注册。自己的入口应最后做注册，成功后直接返回 0，避免加载失败时留下无效回调。
3. 填写 size、abi、required、id 和所需回调。入口成功返回 ATX_OK，即 1。ID 长度 1 到 31 字符，小写字母开头，后续可用小写字母、数字、下划线和短横线。最多八个扩展，描边策略和材质准入策略各允许一个独占提供者。扩展存储按 ID 分开，单条数据至多 4096 字节。
4. 在源码根目录执行 `zig cc -target x86_64-windows-gnu -O2 -shared -s sdk/observer.c -o observer.dll`。将生成的 DLL 和 sdk/mod.ini 放进 `runtime_mods/atx-observer`，在 enabled.txt 新增一行 atx-observer。进村后查找 `[rm:atx-observer]`。示例只记录第一次发现的各类绘制，不改画面。

| 标志 | 用途 |
| --- | --- |
| ATX_MATERIAL | 用 on_material 识别材质，on_release 清理复用的槽位 |
| ATX_DRAWS | on_drawn 接收实际绘制的对象和标记 |
| ATX_FRAMES | on_frame 读取上一帧汇总，可返回 ATX_REFRESH 触发重新判定 |
| ATX_STORAGE | 在 on_ready 和 on_update 中调用宿主的 read/write |
| ATX_SURFACE | 与 ATX_MATERIAL 一起声明，提供材质准入或保留原版的决定 |
| ATX_OUTLINE | 由 on_style 为三种对象提供描边策略 |

遵守头文件中的结构大小与调用约定。回调参数和目录字符串的所有权属于宿主，需要长期保存的内容自行复制。避免在绘制回调里进行磁盘读写。旧版 ATX_FORGE 声明及入口扫描已移除，扩展的菜单、按键和日志改用自己的 Runtime Mods API。示例支持经核对的 v13、v17 两种表结构，扩展需与当前宿主匹配。
