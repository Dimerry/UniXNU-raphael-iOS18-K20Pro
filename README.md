# 红米 K20 Pro 至尊版的 UniXNU / iOS 18 移植（raphael / raphaels，SM8150）

[English](README.en.md) | **简体中文**

[![iOS 18.7.8](https://img.shields.io/badge/iOS-18.7.8%20(22H352)-blue)](#status)
[![kernel](https://img.shields.io/badge/kernel-xnu--11215.81.4%20Heartwood-green)](#status)
[![GPU](https://img.shields.io/badge/GPU-Adreno%20640%20%2B%20Turnip%2Fmetal2vulkan%2FSweetMetal2-orange)](#status)

**红米 K20 Pro 至尊版（`raphaels`）的 iOS 18.7.8（Heartwood xnu-11215.81.4）移植；Wi-Fi、Safari/WebKit 以及第三方 arm64 应用已经可以在手机上运行。**

> 本机实为红米 K20 Pro 至尊版，即 `raphaels`。Redmi K20 Pro、Redmi K20 Pro 至尊版、Mi 9T Pro 三种型号名均可使用；`raphael` 与 `raphaels` 是同一移植目标的代号。

本仓库是
[Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro](https://github.com/Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro) 的 fork，
后者又基于 [jackyhowh/UniXNU-raphael](https://github.com/jackyhowh/UniXNU-raphael)。带镜像哈希和启动参数集合的详细
bring-up 记录见 [docs/WORKLOG-2026-12-24-raphael-ios18-dual.md](docs/WORKLOG-2026-12-24-raphael-ios18-dual.md)。

> 本副本经过审查和修改：上游作者的 SSH 公钥已移除，详见
> **[SECURITY-REVIEW.zh-TW.md](SECURITY-REVIEW.zh-TW.md)**。

<a id="status"></a>
## 当前状态（2026-12-27）

已在真机红米 K20 Pro 至尊版（`raphaels`，SM8150，Adreno 640，8 核 CPU；最近验证的内核包括 bt39 与 SweetMetal2 `sweetmtl=2` 内核，实验镜像在
gitignore 的 `out/` 中）上验证：

| 模块 | 状态 |
| --- | --- |
| 启动链 | Android ABL → Aloha UEFI → UniXNU → DarwinBoot → Heartwood xnu-11215.81.4（`SWEET`，8 核 CPU）；本工作记录从 `recovery` 分区启动，也可写入 `boot` |
| iOS 18.7.8 用户空间 | 在 SweetMetal2/Turnip GPU 合成下启动到锁屏、主屏幕与设置；HFS+ root 位于 `darwin` 分区（由 Renegade 构建，可读写） |
| 触控、按键 | GT9886（Normandy）触控，PON / 音量键（补丁 0260） |
| GPU | Adreno 640 内核驱动（0261：GMU、HFI v2、GX、zap、CP、257–585 MHz 调频）；`sweetmtl=2` 启用 **SweetMetal2.bundle**（Turnip + metal2vulkan + Mesa freedreno）在设备上编译着色器并由 `backboardd` 合成 UI（`0331` 导入调用方页面，`0332` 发布 Metal 插件）；Chlorophyll 保留为回退。Settings 图标缺失已修复（`iconservicesagent` 增加 `SweetAdrenoUserClient` 白名单 + 清理图标缓存） |
| Wi-Fi | `hakios` Apple80211/LinuxKPi/ath10k 协议栈：iOS 18 扫描和 ASSOCIATE 结构布局，从设置加入 WPA2 / WPA3-SAE，DHCP IPv4 + IPv6，Wi-Fi 关→开不崩溃，重启后保持，状态栏图标正确（配合 `WiFiManager` `LinkUpEventAfter4way` FeatureFlags 覆盖） |
| Safari / WebKit | `0318` 为 JIT 代码模拟 arm64e PAC 指令（`RETAA`/`RETAB`、`PAC*`/`AUT*`、`LDRAA`/`LDRAB`、`PACGA`）；MobileSafari 和 WebContent 可运行并加载 HTTPS 页面（TLS、图片、文本）。`0333` 补充 WebKit WebContent 10-bit/planar IOSurface 兼容；写入全局/backboardd CA 偏好（关闭 deep framebuffer 与压缩）后 Safari 可完整显示网页文本、图片与登录页 |
| 第三方 arm64 应用 | `0319` 让 AMFI dyld 策略对 arm64 同样开放 allow 位：已安装未签名的 arm64 Firefox 构建，经 `sweetuicache` 注册后可加载页面（WebKit WebContent） |
| 蓝牙 | WCN3990 HCI（UART13）及电源轨已 bring-up（`0311`–`0313`）；`0317` 在内核中响应 LE Read Periodic Advertiser List Size，使 BLE 扫描不再因 `Command Disallowed` 失败。完整蓝牙功能仍在验证 |
| USB SSH + 内核日志 | dropbear，仅使用**你自己的**公钥（`ssh_pubkey` 输入；留空则禁用 SSH）；内核日志走 UDP 5140（`tools/raphael/usblink.sh`） |
| 中国大陆 IP 过滤 | 内核 `sweet_geoblock`（补丁 0302）：丢弃来自和发往 APNIC `CN` 网段的流量，见 [docs/GEOBLOCK.md](docs/GEOBLOCK.md) |
| 通过 USB 控制手机 | 内核 `sweet_usbctl`（补丁 0303）+ `tools/raphael/phonectl.py`：从电脑执行重启 / fastboot / recovery / 关机，见 [docs/USBCTL.md](docs/USBCTL.md) |
| 扬声器音频 | 实验性 TFA9874 I2S 路径（`0320`：`/dev/sweet_audio` 内核驱动 + `tools/raphael/audio/` 中的 SweetAudio HAL）；已探测并编译，但尚未确认出声 |
| 尚未工作 | 扬声器音频（WCD9340/LPASS ADSP 路径仍待打通）、FairPlay/AMS（需要完整的 OneiOS FairPlayIOKit 桥接 + SAPD Mescal 移植）、蜂窝网络、相机、传感器；主屏小组件仍显示“等待中”；帧丢弃相关改动后锁屏/主屏壁纸可能保持黑屏 |
| 其他已知问题 | 启动期崩溃风暴（cryptexd `libimage4` panic → `ReportCrash` + `osanalyticshelper`）通过 `SWEET_QUIET=1` 缓解；显示路径仍是 `mode=copy`（逐帧拷贝，`sweetfb_direct`/`sweetfb_hw+sweetfb_zc` 仍在测试）；设置 > 日期与时间会卡死 |

### GPU / Metal（2026-12-27）

- 默认启动参数增加 `sweetmtl=2` 时，内核 `0332` 发布 `MetalPluginName=SweetMetal2`；`/System/Library/Extensions/SweetMetal2.bundle` 通过 metal2vulkan + Turnip 在设备上编译 Metal 着色器，`backboardd` / `SpringBoard` / `iconservicesagent` 等进程获得 Metal 设备。
- 已在真机验证：Turnip `vktest` 全通过；`m2vtest` compute/render/import 0 错；系统 `MTLCreateSystemDefaultDevice()`、锁屏/主屏/设置合成；Settings 全部彩色图标；`SweetAudioTest`（48 kHz 立体声扬声器）通过；Wi‑Fi 与蓝牙正常。
- 构建、安装、回退与已知限制见 [docs/GPU-TURNIP-METAL2.md](docs/GPU-TURNIP-METAL2.md) 和 [tools/raphael/gpu-turnip/README.md](tools/raphael/gpu-turnip/README.md)。`0333`（WebKit 10-bit 表面）与 `0334`（GPU 启动时 RPMh 投 MC0/SH0 总线票）已上机验证：Safari 页面正常显示，`sweetgpuubwc=1` 下 `vktest`/`m2vtest` 与主屏/设置合成通过；`/var/local/mtl2-clients` 仅保留 `WidgetRenderer_Default`（排除 `chronod`），CA 偏好由安装脚本写入。

## 背景

本 fork 合并了两个项目：

- **[UniXNU](https://github.com/UniXNU/UniXNU) 启动链**（来自
  [原始 UniXNU-raphael](https://github.com/JohnLeeeeeee678/UniXNU-raphael)）：面向 SM8150 的 Project Aloha UEFI，
  包含 UniXNU 菜单和 DarwinBoot，打包为 Android boot 镜像（`firmware-only.yml`、`patches/`、`board.toml`、
  `scripts/`）。
- **[Bergamota](https://github.com/ry-diffusion/Bergamota) iOS 18 路线**：ios-sweet "Heartwood" 内核
  （xnu-11215.81.4）及其上游补丁系列，移植到 raphael，并附带周边工具（`xnu/`、`tools/`、
  `tools/xnu-local-build.sh`）。详情见 **[docs/IOS18.md](docs/IOS18.md)**。

更早的 iOS 16.7.16 路线（UniXNU / xnu-8796 SWEET 内核，主屏幕 + 触控，CPU 渲染）归档在
[`ios16-sweet`](https://github.com/jackyhowh/UniXNU-raphael/tree/ios16-sweet) 分支。

## 目录结构

| 路径 | 内容 |
| --- | --- |
| `.github/workflows/` | 旧的工作流定义（内核、固件、root 镜像、镜像站）。已关闭 push 自动构建；内核在本地构建 |
| `xnu/patches-11215/` | Heartwood 补丁系列：上游 Bergamota 0001–0259；raphael 0260–0306（板级/按键/触控、A640 GPU、RTC/电池、显示/scanout、cpufreq）；0302 geoblock，0303 usbctl；0310 Wi-Fi DHCP/链路，0311–0313/0317 蓝牙 WCN3990，0314 辅助注入，0315 Wi-Fi 首选路由，0318 arm64e PAC 模拟，0319 AMFI dyld 策略，0320 TFA9874 音频，0321–0323 音频 host clock/work interval/RT quantum，0324 owner-dataprotect（模拟 data-protection class，测试壁纸/PosterBoard），0325 定点微秒计时修正（19.2 MHz 定时器），0326 SweetSurface 1D 大宽度（16 MiB），0327 解锁亮度选择器修正（忽略 AppleARMBacklight 下的 16.16 selector 50 修正值），0328 iOS IOSurfaceSharedEvent（从 0298 抽出的 SweetSurface 共享事件/监听器/trap；Apple80211 106 RSSI_BOUNDS 修复为直接改 `hakios.apple80211.c`），0329 scanout fence 异步等待 + tear-align 呈现 worker（显示提交离开工作循环、vsync 相位锁到 blanking、帧活动驱动 CPU/GPU boost），0330 raphael cpufreq 等 GPU 启动完成后再写 OSM（启用 0307 三域调频，避免 GMU 抢跑失败），0331 GPU 导入调用方 VA（Turnip BoImport，`SWEET_GPU_SEL_IMPORT_VA`），0332 发布 SweetMetal2 Metal 插件（`sweetmtl=2`），0333 WebKit WebContent 10-bit/planar IOSurface 兼容（已上机验证 Safari），0334 GPU 启动时 RPMh 投 MC0/SH0 总线票（`sweetddr=0` 可关） |
| `xnu/gpu-abi/` | 内核/用户空间 GPU 接口头文件（SweetAdreno 用户客户端） |
| `wifi/lx/` | 由 `tools/mk-ath10k.py` 编译进 `ath10k.o` 的 LinuxKPI + Linux ath10k + FreeBSD 兼容源码 |
| `xnu/patches-11215/hakios.*` | Wi-Fi 胶水层：Apple80211 用户客户端、station 边界、网络接口、QMI/QRTR、ath10k LinuxKPI OS 层 |
| `tools/xnu-local-build.sh` | 在 macOS 上用已安装的 Xcode 本地构建内核（与 `xnu.yml` 使用相同的补丁/dxb 流程）；`--remake` 为增量重建 |
| `tools/mk-ath10k.py`, `tools/geoblock/` | ath10k 对象文件和大陆 IP 表的构建辅助工具 |
| `tools/raphael/` | `mkboot-raphael.sh`、`usblink.sh`、`phonectl.py`、`make-recovery-image.py`、触控主机测试、`WiFiManager.Settings.plist`、Chlorophyll 暂存脚本、`gpu-turnip/`（Turnip/metal2vulkan/SweetMetal2 补丁与安装脚本），以及 WIP 的 `audio/` 驱动/HAL 测试 |
| `tools/mkadt.py`, `tools/adt-gpufw.py` | raphael 的 Apple Device Tree（`--board raphael`，取自 Apple 的 D22AP 设备树）及 GPU 固件注入 |
| `tools/renegade/` | Bergamota 的 Renegade（iOS root 构建器、`pacstrip`）；这里用于 Chlorophyll 暂存 |
| `tools/xnu-cc.py` | 根据 CI 构建日志重跑单个内核编译（本地语法检查） |
| `patches/`, `board.toml`, `scripts/` | UniXNU 固件构建（Aloha + UniXNU + DarwinBoot 补丁，root 刷写辅助脚本） |
| `docs/` | Bring-up 笔记：`IOS18.md`、工作记录、`WIFI-PORT-IOS18.md`、`GEOBLOCK.md`、`USBCTL.md`、`GPU-TURNIP-METAL2.md`、显示与交接笔记 |

## 构建

1. **内核（本地，当前路线）：** 在装有 Xcode 和 `research/toolchain/bin`（或 `PATH`）中工具的 Mac 上，运行
   `tools/xnu-local-build.sh` 进行干净构建，或运行 `tools/xnu-local-build.sh --remake -j8` 进行增量构建。脚本会拉取
   固定版本的 `blacktop/darwin-xnu-build`，应用 `xnu/patches-11215/`，构建并链接 ath10k 对象，最终将
   `kernel.development.sweet` 留在 `research/xnu-local/dxb/fakeroot/System/Library/Kernels/`。归档时复制为
   `out/kernel.development.sweet.iosonly-*`。内核构建不再使用 GitHub Actions。
2. **ADT：** 运行 `tools/mkadt.py --board raphael`，数据取自 Apple 的 D22AP 设备树（来自 Apple 公开 IPSW，绝不提交到仓库）。
3. **Boot / recovery 镜像：** 使用 `tools/raphael/mkboot-raphael.sh BASE.img kernel.development.sweet
   raphael.adt OUT.img` 打包（或用 `tools/raphael/make-recovery-image.py` 生成 recovery 镜像），启动参数取自
   [docs/IOS18.md](docs/IOS18.md) / 工作记录。先用 `fastboot boot OUT.img` 试用，确认后再刷入分区。
4. **iOS root：** 使用 Renegade 从 Apple IPSW 构建，属于私下构建产物（这是 Apple 的操作系统，不在本仓库发布）。
   `ios18-root.yml` 工作流定义仅作参考保留。

本仓库不包含、也从未发布：Apple IPSW 内容、iOS root 镜像、Apple 设备树、macOS SDK 的私有头文件，以及 Qualcomm
固件（GPU GMU / SQE / zap、Wi-Fi/BT 固件，均取自手机自带的厂商镜像）。

## 致谢与许可

见 [NOTICE.md](NOTICE.md)。上游 Bergamota 和原始 UniXNU-raphael 均未附带许可证；其代码在此注明出处后包含，作者保留
一切权利。
