# UniXNU / iOS 18 on the Redmi K20 Pro (raphael, SM8150) · 红米 K20 Pro 的 UniXNU / iOS 18

[![iOS 18.7.8](https://img.shields.io/badge/iOS-18.7.8%20(22H352)-blue)](#status)
[![kernel](https://img.shields.io/badge/kernel-xnu--11215.81.4%20Heartwood-green)](#status)
[![GPU](https://img.shields.io/badge/GPU-Adreno%20640%20%2B%20Chlorophyll%2FMesa-orange)](#status)

**红米 K20 Pro / Mi 9T Pro（`raphael`，骁龙 855，Adreno 640）的 iOS 18.7.8（Heartwood xnu-11215.81.4）移植；Wi-Fi、Safari/WebKit 以及第三方 arm64 应用已经可以在手机上运行。**

**iOS 18.7.8 (Heartwood xnu-11215.81.4) port for the Redmi K20 Pro / Mi 9T Pro (`raphael`, Snapdragon 855,
Adreno 640), with Wi-Fi, Safari/WebKit and third-party arm64 apps running on the phone.**

本仓库是
[Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro](https://github.com/Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro) 的 fork，
后者又基于 [jackyhowh/UniXNU-raphael](https://github.com/jackyhowh/UniXNU-raphael)。带镜像哈希和启动参数集合的详细
bring-up 记录见 [docs/WORKLOG-2026-12-24-raphael-ios18-dual.md](docs/WORKLOG-2026-12-24-raphael-ios18-dual.md)。

This repository is a fork of
[Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro](https://github.com/Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro), which
itself builds on [jackyhowh/UniXNU-raphael](https://github.com/jackyhowh/UniXNU-raphael). The detailed bring-up
log, with image hashes and boot-argument sets, is in
[docs/WORKLOG-2026-12-24-raphael-ios18-dual.md](docs/WORKLOG-2026-12-24-raphael-ios18-dual.md).

> 本副本经过审查和修改：上游作者的 SSH 公钥已移除，详见
> **[SECURITY-REVIEW.zh-TW.md](SECURITY-REVIEW.zh-TW.md)**。
>
> This copy was reviewed and changed: the upstream author's SSH key is gone, see
> **[SECURITY-REVIEW.zh-TW.md](SECURITY-REVIEW.zh-TW.md)**.

<a id="status"></a>
## 当前状态 / Status (2026-12-26)

### 中文

已在真机红米 K20 Pro（`raphael`，SM8150，Adreno 640，8 核 CPU；最近验证的内核为 bt39，bt40–bt43 音频实验在
gitignore 的 `out/` 中）上验证：

| 模块 | 状态 |
| --- | --- |
| 启动链 | Android ABL → Aloha UEFI → UniXNU → DarwinBoot → Heartwood xnu-11215.81.4（`SWEET`，8 核 CPU）；本工作记录从 `recovery` 分区启动，也可写入 `boot` |
| iOS 18.7.8 用户空间 | 在 GPU 合成下启动到主屏幕；HFS+ root 位于 `darwin` 分区（由 Renegade 构建，可读写） |
| 触控、按键 | GT9886（Normandy）触控，PON / 音量键（补丁 0260） |
| GPU | Adreno 640 内核驱动（0261：GMU、HFI v2、GX、zap、CP、257–585 MHz 调频）；Chlorophyll（Mesa freedreno + Metal ABI）合成 UI（`backboardd` 链接 `bgmtl-env.dylib` + `bgmtl-inject.dylib`），iOS 18 壁纸由 GPU 渲染 |
| Wi-Fi | `hakios` Apple80211/LinuxKPi/ath10k 协议栈：iOS 18 扫描和 ASSOCIATE 结构布局，从设置加入 WPA2 / WPA3-SAE，DHCP IPv4 + IPv6，Wi-Fi 关→开不崩溃，重启后保持，状态栏图标正确（配合 `WiFiManager` `LinkUpEventAfter4way` FeatureFlags 覆盖） |
| Safari / WebKit | `0318` 为 JIT 代码模拟 arm64e PAC 指令（`RETAA`/`RETAB`、`PAC*`/`AUT*`、`LDRAA`/`LDRAB`、`PACGA`）；MobileSafari 和 WebContent 可运行并加载 HTTPS 页面（TLS、图片、文本） |
| 第三方 arm64 应用 | `0319` 让 AMFI dyld 策略对 arm64 同样开放 allow 位：已安装未签名的 arm64 Firefox 构建，经 `sweetuicache` 注册后可加载页面（WebKit WebContent） |
| 蓝牙 | WCN3990 HCI（UART13）及电源轨已 bring-up（`0311`–`0313`）；`0317` 在内核中响应 LE Read Periodic Advertiser List Size，使 BLE 扫描不再因 `Command Disallowed` 失败。完整蓝牙功能仍在验证 |
| USB SSH + 内核日志 | dropbear，仅使用**你自己的**公钥（`ssh_pubkey` 输入；留空则禁用 SSH）；内核日志走 UDP 5140（`tools/raphael/usblink.sh`） |
| 中国大陆 IP 过滤 | 内核 `sweet_geoblock`（补丁 0302）：丢弃来自和发往 APNIC `CN` 网段的流量，见 [docs/GEOBLOCK.md](docs/GEOBLOCK.md) |
| 通过 USB 控制手机 | 内核 `sweet_usbctl`（补丁 0303）+ `tools/raphael/phonectl.py`：从电脑执行重启 / fastboot / recovery / 关机，见 [docs/USBCTL.md](docs/USBCTL.md) |
| 扬声器音频 | 实验性 TFA9874 I2S 路径（`0320`：`/dev/sweet_audio` 内核驱动 + `tools/raphael/audio/` 中的 SweetAudio HAL）；已探测并编译，但尚未确认出声 |
| 尚未工作 | 扬声器音频（WCD9340/LPASS ADSP 路径仍待打通）、FairPlay/AMS（需要完整的 OneiOS FairPlayIOKit 桥接 + SAPD Mescal 移植）、蜂窝网络、相机、传感器；部分设置图标缺失；帧丢弃相关改动后锁屏/主屏壁纸可能保持黑屏 |
| 其他已知问题 | 启动期崩溃风暴（cryptexd `libimage4` panic → `ReportCrash` + `osanalyticshelper`）通过 `SWEET_QUIET=1` 缓解；显示路径仍是 `mode=copy`（逐帧拷贝，`sweetfb_direct`/`sweetfb_hw+sweetfb_zc` 仍在测试）；设置 > 日期与时间会卡死 |

### English

Verified on a real Redmi K20 Pro (`raphael`, SM8150, Adreno 640, 8 CPUs; latest verified kernel bt39, with
bt40–bt43 audio experiments in the gitignored `out/`):

| Area | State |
| --- | --- |
| Boot chain | Android ABL → Aloha UEFI → UniXNU → DarwinBoot → Heartwood xnu-11215.81.4 (`SWEET`, 8 CPUs); booted from `recovery` in this worklog, also flashable to `boot` |
| iOS 18.7.8 userland | Boots to the home screen with GPU compositing; HFS+ root on the `darwin` partition (Renegade-built, read-write) |
| Touch, buttons | GT9886 (Normandy) touch, PON / volume keys (patch 0260) |
| GPU | Adreno 640 kernel driver (0261: GMU, HFI v2, GX, zap, CP, 257–585 MHz governor); Chlorophyll (Mesa freedreno + Metal ABI) composites the UI (`backboardd` links `bgmtl-env.dylib` + `bgmtl-inject.dylib`), and the iOS 18 wallpaper runs on the GPU |
| Wi-Fi | `hakios` Apple80211/LinuxKPi/ath10k stack: iOS 18 scan and ASSOCIATE layouts, WPA2 / WPA3-SAE join from Settings, DHCP IPv4 + IPv6, Wi-Fi off→on without firmware crash, persistence across reboot, and a correct status-bar icon (with the `WiFiManager` `LinkUpEventAfter4way` FeatureFlags override) |
| Safari / WebKit | `0318` emulates arm64e PAC instructions (`RETAA`/`RETAB`, `PAC*`/`AUT*`, `LDRAA`/`LDRAB`, `PACGA`) for JIT code; MobileSafari and WebContent run and load HTTPS pages (TLS, images, text) |
| Third-party arm64 apps | `0319` grants AMFI dyld policy allow bits to arm64 as well as arm64e: an unsigned arm64 Firefox build is installed, registered with `sweetuicache`, and loads pages (WebKit WebContent) |
| Bluetooth | WCN3990 HCI over UART13 and power rails brought up (`0311`–`0313`); `0317` answers LE Read Periodic Advertiser List Size in the kernel so BLE scanning no longer dies with `Command Disallowed`. Full Bluetooth functionality is still being verified |
| SSH + kernel log over USB | dropbear with **your own** key only (`ssh_pubkey` input; none = no SSH), kernel log on UDP 5140 (`tools/raphael/usblink.sh`) |
| Mainland-China IP filter | kernel `sweet_geoblock` (patch 0302): drops traffic from and to APNIC `CN` ranges, see [docs/GEOBLOCK.md](docs/GEOBLOCK.md) |
| Phone control over USB | kernel `sweet_usbctl` (patch 0303) + `tools/raphael/phonectl.py`: reboot / fastboot / recovery / power off from the PC, see [docs/USBCTL.md](docs/USBCTL.md) |
| Speaker audio | experimental TFA9874 I2S path (`0320`: `/dev/sweet_audio` in-kernel driver + SweetAudio HAL in `tools/raphael/audio/`); detected and built, but not yet confirmed audible |
| Not working yet | Speaker audio (WCD9340/LPASS ADSP path still open), FairPlay/AMS (needs the full OneiOS FairPlayIOKit bridge + SAPD Mescal port), cellular, camera, sensors; some Settings icons are missing and the lock-screen/home wallpaper can stay black after the frame-drop changes |
| Other known issues | Boot-time crash storm (cryptexd `libimage4` panic → `ReportCrash` + `osanalyticshelper`) is mitigated with `SWEET_QUIET=1`; display path is still `mode=copy` (per-frame copy, `sweetfb_direct`/`sweetfb_hw+sweetfb_zc` under measurement); Settings > Date & Time hangs |

## 背景 / Background

### 中文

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

### English

This fork combines two projects:

- **[UniXNU](https://github.com/UniXNU/UniXNU) boot chain** (from the
  [original UniXNU-raphael](https://github.com/JohnLeeeeeee678/UniXNU-raphael)): Project Aloha UEFI for SM8150 with
  the UniXNU menu and DarwinBoot, packed as an Android boot image (`firmware-only.yml`, `patches/`, `board.toml`,
  `scripts/`).
- **[Bergamota](https://github.com/ry-diffusion/Bergamota) iOS 18 route**: the ios-sweet "Heartwood" kernel
  (xnu-11215.81.4) with upstream's patch series, ported to raphael, plus the tools around it (`xnu/`, `tools/`,
  `tools/xnu-local-build.sh`). Details: **[docs/IOS18.md](docs/IOS18.md)**.

The earlier iOS 16.7.16 route (UniXNU / xnu-8796 SWEET kernel, home screen + touch, CPU rendering) is archived on
branch [`ios16-sweet`](https://github.com/jackyhowh/UniXNU-raphael/tree/ios16-sweet).

## 目录结构 / Layout

### 中文

| 路径 | 内容 |
| --- | --- |
| `.github/workflows/` | 旧的工作流定义（内核、固件、root 镜像、镜像站）。已关闭 push 自动构建；内核在本地构建 |
| `xnu/patches-11215/` | Heartwood 补丁系列：上游 Bergamota 0001–0259；raphael 0260–0306（板级/按键/触控、A640 GPU、RTC/电池、显示/scanout、cpufreq）；0302 geoblock，0303 usbctl；0310 Wi-Fi DHCP/链路，0311–0313/0317 蓝牙 WCN3990，0314 辅助注入，0315 Wi-Fi 首选路由，0318 arm64e PAC 模拟，0319 AMFI dyld 策略，0320 TFA9874 音频 |
| `xnu/gpu-abi/` | 内核/用户空间 GPU 接口头文件（SweetAdreno 用户客户端） |
| `wifi/lx/` | 由 `tools/mk-ath10k.py` 编译进 `ath10k.o` 的 LinuxKPI + Linux ath10k + FreeBSD 兼容源码 |
| `xnu/patches-11215/hakios.*` | Wi-Fi 胶水层：Apple80211 用户客户端、station 边界、网络接口、QMI/QRTR、ath10k LinuxKPI OS 层 |
| `tools/xnu-local-build.sh` | 在 macOS 上用已安装的 Xcode 本地构建内核（与 `xnu.yml` 使用相同的补丁/dxb 流程）；`--remake` 为增量重建 |
| `tools/mk-ath10k.py`, `tools/geoblock/` | ath10k 对象文件和大陆 IP 表的构建辅助工具 |
| `tools/raphael/` | `mkboot-raphael.sh`、`usblink.sh`、`phonectl.py`、`make-recovery-image.py`、触控主机测试、`WiFiManager.Settings.plist`、Chlorophyll 暂存脚本，以及 WIP 的 `audio/` 驱动/HAL 测试 |
| `tools/mkadt.py`, `tools/adt-gpufw.py` | raphael 的 Apple Device Tree（`--board raphael`，取自 Apple 的 D22AP 设备树）及 GPU 固件注入 |
| `tools/renegade/` | Bergamota 的 Renegade（iOS root 构建器、`pacstrip`）；这里用于 Chlorophyll 暂存 |
| `tools/xnu-cc.py` | 根据 CI 构建日志重跑单个内核编译（本地语法检查） |
| `patches/`, `board.toml`, `scripts/` | UniXNU 固件构建（Aloha + UniXNU + DarwinBoot 补丁，root 刷写辅助脚本） |
| `docs/` | Bring-up 笔记：`IOS18.md`、工作记录、`WIFI-PORT-IOS18.md`、`GEOBLOCK.md`、`USBCTL.md`、显示与交接笔记 |

### English

| Path | What |
| --- | --- |
| `.github/workflows/` | Legacy workflow definitions (kernel, firmware, root image, mirrors). Automatic push builds are disabled; kernel work is built locally |
| `xnu/patches-11215/` | Heartwood patch series: upstream Bergamota 0001–0259; raphael 0260–0306 (board/keys/touch, A640 GPU, RTC/battery, display/scanout, cpufreq); 0302 geoblock, 0303 usbctl; 0310 Wi-Fi DHCP/link, 0311–0313/0317 Bluetooth WCN3990, 0314 helper inject, 0315 Wi-Fi preferred route, 0318 arm64e PAC emulation, 0319 AMFI dyld policy, 0320 TFA9874 audio |
| `xnu/gpu-abi/` | Kernel/userland GPU interface header (SweetAdreno user client) |
| `wifi/lx/` | LinuxKPI + Linux ath10k + FreeBSD compat sources built into `ath10k.o` by `tools/mk-ath10k.py` |
| `xnu/patches-11215/hakios.*` | Wi-Fi glue: Apple80211 user client, station boundary, network interface, QMI/QRTR, ath10k LinuxKPI OS layer |
| `tools/xnu-local-build.sh` | Local kernel build on macOS with the installed Xcode (same patch/dxb recipe as `xnu.yml`); `--remake` for incremental rebuilds |
| `tools/mk-ath10k.py`, `tools/geoblock/` | Build helpers for the ath10k object and the mainland-China IP table |
| `tools/raphael/` | `mkboot-raphael.sh`, `usblink.sh`, `phonectl.py`, `make-recovery-image.py`, touch host test, `WiFiManager.Settings.plist`, Chlorophyll staging scripts, and the WIP `audio/` driver/HAL tests |
| `tools/mkadt.py`, `tools/adt-gpufw.py` | Apple Device Tree for raphael (`--board raphael`, from Apple's D22AP tree) and GPU firmware into it |
| `tools/renegade/` | Bergamota's Renegade (iOS root builder, `pacstrip`); used here for the Chlorophyll staging |
| `tools/xnu-cc.py` | Re-run single kernel compiles from a CI build log (local syntax checks) |
| `patches/`, `board.toml`, `scripts/` | UniXNU firmware build (Aloha + UniXNU + DarwinBoot patches, root flashing helpers) |
| `docs/` | Bring-up notes: `IOS18.md`, the worklog, `WIFI-PORT-IOS18.md`, `GEOBLOCK.md`, `USBCTL.md`, display and handover notes |

## 构建 / Building

### 中文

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

### English

1. **Kernel (local, current path):** on a Mac with Xcode and the tools from `research/toolchain/bin` (or in
   `PATH`), run
   `tools/xnu-local-build.sh` for a clean build or `tools/xnu-local-build.sh --remake -j8` for an incremental
   build. It fetches the pinned `blacktop/darwin-xnu-build`, applies `xnu/patches-11215/`, builds and links the
   ath10k object, and leaves `kernel.development.sweet` under
   `research/xnu-local/dxb/fakeroot/System/Library/Kernels/`. Copy it to `out/kernel.development.sweet.iosonly-*`
   for archiving. GitHub Actions is no longer used for kernel builds.
2. **ADT:** `tools/mkadt.py --board raphael` from Apple's D22AP device tree (taken from Apple's public IPSW,
   never committed).
3. **Boot / recovery image:** pack with `tools/raphael/mkboot-raphael.sh BASE.img kernel.development.sweet
   raphael.adt OUT.img` (or `tools/raphael/make-recovery-image.py` for a recovery image), using the boot-args
   from [docs/IOS18.md](docs/IOS18.md) / the worklog. Try it with `fastboot boot OUT.img` before flashing it.
4. **iOS root:** built with Renegade from Apple's IPSW, privately (it is Apple's operating system and is not
   published here). The `ios18-root.yml` workflow definition is kept for reference only.

## 不包含在仓库中的内容 / Not included in this repository

本仓库不包含、也从未发布：Apple IPSW 内容、iOS root 镜像、Apple 设备树、macOS SDK 的私有头文件，以及 Qualcomm
固件（GPU GMU / SQE / zap、Wi-Fi/BT 固件，均取自手机自带的厂商镜像）。

Not in this repository and never published: Apple IPSW contents, iOS root images, Apple device trees, the macOS
SDK's private headers, and Qualcomm firmware (GPU GMU / SQE / zap, Wi-Fi/BT firmware, taken from the phone's own
vendor image).

## 致谢与许可 / Credits and licences

见 [NOTICE.md](NOTICE.md)。上游 Bergamota 和原始 UniXNU-raphael 均未附带许可证；其代码在此注明出处后包含，作者保留
一切权利。

See [NOTICE.md](NOTICE.md). Upstream Bergamota and the original UniXNU-raphael carry no licence; their code is
included here with attribution, and the authors keep all rights to it.
