# GPU 栈迁移：Chlorophyll -> Turnip + metal2vulkan + SweetMetal2

日期：2026-12-27  
设备：Redmi K20 Pro（`raphael`，SM8150，Adreno 640），iOS 18.7.8 / 22H352  
内核：`xnu-11215.81.4`（`research/xnu-local/dxb`，`tools/xnu-local-build.sh --remake`）

## 结果概览

- **Turnip 底层已通过**：`libvulkan_freedreno.dylib`（Mesa `85fda3b3` + UniXNU 8 个 Mesa 补丁 + ios-flame `0100` + 自写 SweetAdreno630 适配器）在手机上 `vktest` 全过：`Turnip Adreno (TM) 640`，fill+copy 0 wrong，compute 0 wrong，256x256 draw 20808 red / 44728 blue / 0 other。
- **metal2vulkan 桥接已通过**：`m2vtest` 结果 `compute bad 0/1000, render bad 0/64, import bad 0/4096`；QuartzCore `default.metallib` 翻译 178 个函数，5 个计算 kernel 全部成功（13 个 tile kernel 因测试不带 tile attachment 被拒），17 个 vertex/fragment pair 成功（8 个为测试 descriptor 缺少 vertex attribute/attachment 被拒，与运行时无关）。
- **系统 Metal 路径已打通**：内核 `sweetmtl=2`（补丁 0332）发布 `MetalPluginName=SweetMetal2`；`/System/Library/Extensions/SweetMetal2.bundle` 的 `SweetMTL2Device` 由 Metal.framework 加载。`mtlsys` 用 `MTLCreateSystemDefaultDevice()` 拿到 `Turnip Adreno (TM) 640`，compute/render/IOSurface/heap/shared event 全通过（唯一 `fails=1` 是测试脚本按 Apple7 查询，而目标 `TARGET_FAMILIES` 是 Apple1–3 + Common1–2，Apple7 返回 NO 属预期）。
- **backboardd 已用 SweetMetal2 合成**：`sweetmtl=2` 启动后 `backboardd`（pid 60）通过 Turnip 渲染，干净启动可正常显示锁屏、主屏、设置；`kern.sweet_gpu` 显示 `submitted/completed` 持续增长，`hangs=0 recoveries=0`。
- **设置图标已修复**：根因是 `iconservicesagent` 通过 CoreImage 用 Metal 渲染 Settings 的 SF Symbol/graphic variant，但之前没有 Metal 设备，且后来即使给了 Chlorophyll 也受 libbgair AIR 前端 bug 影响。本轮：
  1. 给 `iconservicesagent` 的 IOKit user-client 白名单增加 `SweetAdrenoUserClient` 并重签（`tools/raphael/gpu-turnip/patch-iconservicesagent.sh`）；
  2. 让 SweetMetal2 内置允许 `iconservicesagent` 获取设备；
  3. 清空旧的空白图标缓存 `.../com.apple.IconsCache/*` 与 `/private/var/empty/Library/Caches/com.apple.iconservicesagent/*`。
  之后 `iconservicesagent` 日志出现 `device Turnip Adreno (TM) 640`，Settings 主页面全部彩色图标正常显示；重启后缓存复用，图标保持正常。
- **回归**：
  - 锁屏（壁纸、时钟、状态栏）与主屏正常合成；`sweettouch` 点击/主屏幕按钮/打开设置正常；
  - Wi‑Fi 连接 ASUS（`en0 inet 192.168.1.47`）；
  - 蓝牙设置页显示“打开”；
  - `SweetAudioTest`（`com.sweet.audiotest`）：`sr=48000 outCh=2 route=[扬声器(Speaker)] plays=2 fails=0`；
  - 原有 N841AP / iPhone XR 身份、owner-dataprotect=1、音频、显示、锁屏补丁未改动。

## 关键实现

### 内核

- `xnu/patches-11215/0331-sweet-gpu-import-va.patch`
  - `SweetAdrenoABI.h` / `xnu/gpu-abi/sweet_adreno_abi.h` 增加 `SWEET_GPU_SEL_IMPORT_VA = 0x74` 与 `struct sweet_gpu_import_va`。
  - `SweetAdrenoUserClient::importVa()` 用 `IOMemoryDescriptor::withAddressRange(first, length, kIODirectionInOut, fTask)`（失败回退 `kIODirectionOut` 只读）`prepare()` 调用者页面，通过 `mapGem()` 映射进全局 GPU IOVA；`releaseGem()` 中对 imported BO 调 `complete()` 后释放。
  - 对齐要求：地址按 xnu `PAGE_SIZE` 对齐，size 为 4 KiB 倍数且 ≤ 256 MiB。
- `xnu/patches-11215/0332-sweet-metal2-plugin.patch`
  - 在现有 `SWEET FB` 的 `IOAcceleratorES` 上增加 `sweetmtl=2` 分支，发布 `MetalPluginName=SweetMetal2`、`MetalPluginClassName=SweetMTL2Device`、`IOGLBundleName=SweetMetal2`；保留 Chlorophyll 分支。
- `xnu/patches-11215/0333-sweet-surface-webcontent-10bit.patch`（已上机验证）
  - 从 ios-flame `0104`/`0123`/`0124` 借鉴：planar IOSurface 缺省顶层 geometry 时按 plane 汇总 bytesPerRow/bytesPerElement；仅对 `com.apple.WebKit.WebContent` 把 `w30r`/`l10r`/`w30R`/`b3a8` 10-bit 表面重映射为单平面 BGRA，避免 Safari tile 白屏。`sweetsurf10=0` 禁用、`=2` 强制。
- `xnu/patches-11215/0334-sweet-gpu-ddr-noc-vote.patch`（已上机验证：`sweetddr=0` 可关）
  - 从 ios-flame `0102`/`0120`/`0122` 借鉴：`sweet_rpmh.c` 增加通用 1–4 命令 `sweet_rpmh_write()`（支持 VRM/ARC/BCM 资源），GPU bring-up（`a630_run` mode≥4）时对 BCM `MC0`/`SH0` 投最高档总线票；`sweetddr=0` 关闭。
- Turnip `tu_knl_darwin.cc` 适配器（`tools/raphael/gpu-turnip/mesa/tu_knl_darwin.cc`）把 NativeAdreno 调用翻译到 SweetAdreno630 的 user client：`INFO/GET_PARAM/GEM_NEW/GEM_MAP/GEM_INFO/GEM_CLOSE/SUBMIT/WAIT_FENCE/GET_TIMESTAMP/STATUS/DEBUG` 等；`BoImport` 调用 `SWEET_GPU_SEL_IMPORT_VA` 并使用内核返回的 IOVA（`has_set_iova=false`）。`NativeAdrenoParamsHostImport` 已打开。

### 用户态 metal2

- `SweetMetal2.bundle`：metal2vulkan `720ef1ce` + 8 个 patch（`tools/raphael/gpu-turnip/metal2/bridge-patches/`）+ bridge 静态库 + `SweetMetal2.mm` + `NativeBridgeMetalFrontend.mm` + `libvulkan_freedreno.dylib`。
- 前端新增的 iOS 18 兼容点：
  - `NBCommandBuffer -setResponsibleTaskIDs:count:`（QuartzCore iOS 18 调用，否则 unrecognized selector 崩溃）；
  - `NBQueue -getGPUPriority` / `-getBackgroundGPUPriority`（WidgetRenderer_Default 调用）；
  - 沿用 andromeda 的 `sm2_fill_limits()` 填充 `_MTLDevice limits` 表；
  - 设备打开时为 `NBBuffer` / `NBTexture` / `NBLibrary` / `NBFunction` / `NB*Pipeline` / `NBSampler` / `NBDepthStencil` / `NBEvent` / `NBSharedEvent` / `NBFence` / `NBQueue` / `NBCommandBuffer` / `NB*Encoder` / `NBHeap` 通过 `class_addProtocol` 声明对应公开 Metal 协议（仍保留 `MTLTextureImplementation` 私有协议）；`mtlsys` 的 `vertexFunction is not a MTLFunction` 警告消失，无新增 missing selector；
  - `NB_RESOURCE_SPI` 增加 no-op `-makeAliasable`（`cameracaptured` 在允许 Metal 时原本因 `MISSING NBTexture -makeAliasable` 触发 NSInvalidArgumentException 崩溃循环；修复后已验证 cameracaptured 拿到 Turnip 设备且不再崩溃）；`NBRenderEncoder` 增加 `-setDepthClipMode:`（默认 clip 无操作，clamp 首次记录日志；此前 Maps 因 `MISSING NBRenderEncoder -setDepthClipMode:` 崩溃，修复后 Maps 可用 SweetMetal2 打开并渲染界面）；
  - `SweetMetal2.mm` 进程白名单内置 `iconservicesagent` / `Preferences` / `Settings` / `SpringBoard`，外部文件 `/var/local/mtl2-clients`，`backboardd` 需 `/var/local/mtl2-bb-allow` 标记（避免半初始化时误入合成器路径）；`mtl2-all` 文件可临时放行全部进程。客户端列表支持 `*` 与同文件 `-NAME` 排除；另外硬编码拒绝 `com.apple.WebKit.GPU` / `com.apple.WebKit.WebContent` / `chronod` / `AegirPoster`（即使 `*` 或 `mtl2-all` 生效也始终拒绝），保证 Safari 走 WebContent CPU/10-bit surface 路径、chronod 走 CPU 路径，避免 AegirPoster NanoUniverse 崩溃。
  - 日志：`/var/local/mtl2.log`，沙盒进程回退 `$HOME/Library/Caches/mtl2.log` / `/private/var/empty/Library/Caches/mtl2.log`。

### iconservicesagent

- 系统原版备份：`/var/root/bgmtl-backup/iconservicesagent`。
- 使用 `tools/raphael/gpu-turnip/patch-iconservicesagent.sh` 在原 entitlements 的
  `com.apple.security.iokit-user-client-class` 中加入 `SweetAdrenoUserClient` 并以 ad-hoc 签名。
- **必须用临时文件 + `mv` 原子替换**，不能 `cat >` 覆盖正在运行的二进制（本轮曾因此让内核卡死，需强制重启）。
- 首次切换后清理：
  - `/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.lsd.iconscache/Library/Caches/com.apple.IconsCache/*`
  - `/private/var/empty/Library/Caches/com.apple.iconservicesagent/*`
  然后重启 `iconservicesagent` 和 `Preferences`。

## 构建产物与安装

- `tools/raphael/gpu-turnip/`：源码/补丁/构建安装说明（详见其 `README.md`）。
- 本轮测试通过的最终内核与 recovery 镜像（`out/` 下，未跟踪）：
  - `out/kernel.development.sweet.gpu-mtl2-v2`（20,285,760 B，sha256 `c99ed6c3892ff9642eee89cf4ddd6df8cb1652961fbb4121448d662cbb8e6fdd`，含 0331–0334 + WebKit 10-bit 表面补丁）
  - `out/rec-ios18-gpu-mtl2-v2-ubwc.img`（67,108,864 B，sha256 `cbb26ba6d894da4560870cd945c7b5ae002678a0f20e1de9c65f4d8b14092d78`，启动参数 `sweetmtl=2 sweetgpuubwc=1`，当前真机运行）
  - `out/rec-ios18-gpu-mtl2-v2-noubwc.img`（67,108,864 B，sha256 `a240678e5535a3b51c5d75a312a04e9b1a80d000b2b2b68effd0afce8e3292b0`，仅 `sweetmtl=2`，UBWC 对照）
  - 上一轮基线：`out/kernel.development.sweet.gpu-mtl2` / `out/rec-ios18-gpu-mtl2-final.img`（启动参数仅 `sweetmtl=2`）。
  - 启动参数在基线上增加 `sweetmtl=2`（仍保留 `chlorophyll=1` 字符串但不会命中，因为 `sweetmtl=2` 分支优先；可去掉 `chlorophyll=1`；`sweetddr=0` 可关闭 0334 总线投票）。
- 设备端安装：`tools/raphael/gpu-turnip/install-device.sh <SweetMetal2.bundle> [--reset-icons]`（要求 `/var/local/mtl2-bb-allow`、`/var/root/bgmtl-backup/iconservicesagent` 存在，SSH key 默认 `research/keys/raphael_ios_ed25519`）。
  - 安装脚本写入 `/var/local/mtl2-clients`（仅 `WidgetRenderer_Default`，排除 `chronod`），并通过 `set-ca-prefs.py` 将 `CAEnableDeepFramebuffer` / `CAEnableFramebufferCompression` / `CAEnableIOSurfaceCompression` 设为 `false`（全局、mobile、root 与 `com.apple.backboardd`）；随后需重启。
  - 验证结果：Safari 完整显示网页（文本、图片、登录页）；`sweetgpuubwc=1` 下 `vktest` 全过、`m2vtest` 0 错，主屏/设置合成正常；`/var/local/mtl2-clients` 排除 `chronod` 后其走 CPU 路径，`WidgetRenderer_Default` 仍可用 SweetMetal2；`mtlsys` 仅剩预期的 Apple7 查询失败，`vertexFunction is not a MTLFunction` 警告已消失。
  - 兼容性 A/B：临时把 `Photos` / `Weather` / `Maps` 加入白名单后都能用 SweetMetal2 正常显示（Maps 地图瓦片区域因无网络/数据为黑，UI 正常且无崩溃）；`cameracaptured` 也用上 Metal 不再崩溃；但不要使用 `*`/`-chronod` 全放行：`com.apple.WebKit.GPU` 获得 Metal 后 Safari 页面变白（保持不列出时走 CPU 正常），`AegirPoster` 在 `*` 下会因 NanoUniverse assertion 崩溃。因此日常保持 `/var/local/mtl2-clients` 仅 `WidgetRenderer_Default`。
  - 修复 `install-device.sh` 上传 `iconservicesagent.new` 缺少 stdin 重定向导致二进制变成 0 字节、开机黑屏/SpringBoard 等待图标服务的问题（已用 `ls -l` 78,336 B 与 Settings 图标验证）。


## 性能分析（2026-12-27）

现象：Settings 连续滚动时约 20–30 fps；`kern.sweet_gpu` 显示 GPU 在最高 585 MHz，但 `busy_pct` 只有 12–40%，不是 GPU 算力打满。

实测（`kern.sweet_fb_trace` + frontend telemetry + Rust runtime 分段计时）：

- 帧间隔中位 33.8 ms（~30 fps），`swap→scan` 中位 15.3 ms，`SwapWait` 中位 14.1 ms；编码 + GPU 约 20 ms，超过 16.7 ms 一帧预算，错过一个 VSync 后锁在 30 fps。
- 单帧活跃路径（Settings，约 12–15 个 render pass / 100–140 draw / 5.8M 像素）：
  - GPU `commit→complete`：~10.4 ms
  - SweetMetal2 前端 + metal2vulkan 编码：~9–10 ms
    - `nmb_render_draw`（实际进入 metal2vulkan `draw_primitives`）：97 次约 6.0 ms（~62 µs/draw）
    - `endEncoding`：10 次约 2.0 ms（~205 µs/pass）
    - `renderCommandEncoderWithDescriptor`：10 次约 0.7 ms
  - `draw_primitives` 内部按 draw 平均约 60 µs：`settle_draw` 9.3 µs、`instantiate_draw` 7.4 µs、bind/descriptor 写入与 pipeline 选择 ~10.8 µs、动态状态/vertex buffer 准备 ~9 µs、`Recording::record`（实际 `vkCmd*`）~10.3 µs、其余状态机 ~13 µs。
- 已尝试/排除：
  - `TU_AUTOTUNE_ALGO=prefer_gmem`：帧率与 GPU 耗时基本不变；
  - CA `ReduceTransparencyEnabled`、CA framebuffer 偏好：pass 数未明显减少，帧率无改善；
  - Chlorophyll/bgmtl 回退 A/B：同样约 30 ms 帧间隔，无明显收益；
  - **LTO**（bridge release `lto="fat"` + `codegen-units=1`）：bundle 20 MB → 15 MB，帧间隔中位 33.8 → 32.6 ms、均值 40.6 → 37.8 ms（约 5–10%，未达到 60 fps），已保留在最终 bundle18。
- 结论：瓶颈在 metal2vulkan runtime 每 draw/pass 的翻译/状态规划 CPU 开销 + 60 Hz 帧预算锁相，不是 Adreno 640 性能不足。要回到 60 fps 需要在 runtime 内为 CoreAnimation 常见简单 draw/pass 做快速路径/缓存（目标：编码 + GPU < 16.7 ms），或减少 CA 的 render pass/draw 数。

## 回退

- 删除 `/var/local/mtl2-bb-allow` 后重启 backboardd/系统：backboardd 不再拿 SweetMetal2 设备（可配合恢复 `/private/var/tmp/bgmtl-bb.arm` + 持久化 `/private/var/mobile/Library/Preferences/bgmtl-bb.arm` 回到 Chlorophyll 合成路径）。
- 或刷不含 `sweetmtl=2` 的旧 recovery（如 `out/rec-ios18-p0.img` 基线）并恢复 stock `iconservicesagent`、清空 iconscache。
- `mtl2-all` 标记文件仅用于调试全进程放行，正式状态已删除。

## 已知限制 / 后续

- 主屏小组件仍显示“等待中…”；`WidgetRenderer_Default` 有/无 SweetMetal2 设备（已 A/B 测过 CPU 路径）都同样显示等待，`chronod` 允许/排除 Metal 也相同；WidgetKit 扩展会被 `chronod` 正常 spawn 并 check-in（Batteries/ScreenTime 等），`WidgetRenderer` 也持续写 `snapshot-cache`，但 `BarcodeScannerWidgetExtension` 在 WidgetKit Swift assertion 中崩溃。进一步查 `chronod` 的 `chrono.sql`（19 个扩展只有 Control Center / Batteries / ScreenTime / People / BarcodeScanner 等，主页最上层 Smart Stack 的 Weather / Maps / Notes / Calendar / News / Photos 扩展根本没有 Descriptor），删除 DB 并重启 chronod/整机重建后仍只有 19 个，问题更像扩展/Descriptor 发现链路而非 GPU 白名单。
- 已完成并验证：`/var/local/mtl2-clients` 排除 `chronod`；CA 全局/backboardd 偏好写入；`sweetgpuubwc=1`；`0333` Safari/WebKit 10-bit 表面；`0334` RPMh MC0/SH0 总线投票。
- 后续可选：
  1. 继续做 `sweetddr=0` / `sweetgpuubwc=0` 的性能与温度对比，确认默认值。
  2. 排查主屏小组件“等待中”的 `WidgetRenderer_Default`/扩展链路（与 `chronod` 已排除无关）。
  3. 对照 UniXNU `audit-metal-api-surface.py` 和主机 Metal 测试补前端 selector；跨进程 `MTLSharedEvent` 等。
  4. 开放第三方 App Metal 前补 GPU 内存配额/reserve 与 hang 恢复（ios-flame `0117`/`0122`）；音频 watchdog 参考 zizhan `vdef` guard/work sync 与 marble `AudioIOERecovery`。
- 未启用第三方 App 的 Metal（默认仅白名单进程；`mtl2-clients` 可按需添加，风险自负）。
- SweetMetal2 前端对 Metal API 仍是部分实现（无跨进程 shared event 完整语义等），尚未对 WebKit GPU/游戏做全面兼容。
- 既有限制不变：`audiomxd` 冷启动偶发 RunningBoard watchdog 一次、FairPlay/AMS 未处理、关于本机容量/媒体加载 0 未处理；`sweetgpuubwc` 默认 0 未改。
- 设备测试提示：替换运行中的系统二进制必须原子 `mv`；强制杀 `backboardd`/`SpringBoard` 前先确认 `/var/local/mtl2.log` 与 `kern.sweet_gpu` 状态。
