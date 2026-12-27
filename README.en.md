# UniXNU / iOS 18 on the Redmi K20 Pro 至尊版 (raphael / raphaels, SM8150)

**English** | [简体中文](README.md)

[![iOS 18.7.8](https://img.shields.io/badge/iOS-18.7.8%20(22H352)-blue)](#status)
[![kernel](https://img.shields.io/badge/kernel-xnu--11215.81.4%20Heartwood-green)](#status)
[![GPU](https://img.shields.io/badge/GPU-Adreno%20640%20%2B%20Turnip%2Fmetal2vulkan%2FSweetMetal2-orange)](#status)

**iOS 18.7.8 (Heartwood xnu-11215.81.4) port for the Redmi K20 Pro 至尊版 (`raphaels`), with Wi-Fi,
Safari/WebKit and third-party arm64 apps running on the phone.**

> This device is a Redmi K20 Pro 至尊版, i.e. `raphaels`. All three model names — Redmi K20 Pro,
> Redmi K20 Pro 至尊版 and Mi 9T Pro — may be used; `raphael` and `raphaels` are codenames for the same port target.

This repository is a fork of
[Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro](https://github.com/Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro), which
itself builds on [jackyhowh/UniXNU-raphael](https://github.com/jackyhowh/UniXNU-raphael). The detailed bring-up
log, with image hashes and boot-argument sets, is in
[docs/WORKLOG-2026-12-24-raphael-ios18-dual.md](docs/WORKLOG-2026-12-24-raphael-ios18-dual.md).

> This copy was reviewed and changed: the upstream author's SSH key is gone, see
> **[SECURITY-REVIEW.zh-TW.md](SECURITY-REVIEW.zh-TW.md)**.

<a id="status"></a>
## Status (2026-12-27)

Verified on a real Redmi K20 Pro 至尊版 (`raphaels`, SM8150, Adreno 640, 8 CPUs; recent verified kernels include bt39 and the
SweetMetal2 `sweetmtl=2` kernel; experimental images live in the gitignored `out/`):

| Area | State |
| --- | --- |
| Boot chain | Android ABL → Aloha UEFI → UniXNU → DarwinBoot → Heartwood xnu-11215.81.4 (`SWEET`, 8 CPUs); booted from `recovery` in this worklog, also flashable to `boot` |
| iOS 18.7.8 userland | Boots to the lock screen, home screen and Settings with SweetMetal2/Turnip GPU compositing; HFS+ root on the `darwin` partition (Renegade-built, read-write) |
| Touch, buttons | GT9886 (Normandy) touch, PON / volume keys (patch 0260) |
| GPU | Adreno 640 kernel driver (0261: GMU, HFI v2, GX, zap, CP, 257–585 MHz governor); `sweetmtl=2` enables **SweetMetal2.bundle** (Turnip + metal2vulkan + Mesa freedreno), which compiles shaders on device and is used by `backboardd` for UI compositing (`0331` imports caller pages, `0332` publishes the Metal plugin); Chlorophyll remains as fallback. Missing Settings icons are fixed (`iconservicesagent` gets a `SweetAdrenoUserClient` entitlement entry and the icon cache is cleared) |
| Wi-Fi | `hakios` Apple80211/LinuxKPi/ath10k stack: iOS 18 scan and ASSOCIATE layouts, WPA2 / WPA3-SAE join from Settings, DHCP IPv4 + IPv6, Wi-Fi off→on without firmware crash, persistence across reboot, and a correct status-bar icon (with the `WiFiManager` `LinkUpEventAfter4way` FeatureFlags override) |
| Safari / WebKit | `0318` emulates arm64e PAC instructions (`RETAA`/`RETAB`, `PAC*`/`AUT*`, `LDRAA`/`LDRAB`, `PACGA`) for JIT code; MobileSafari and WebContent run and load HTTPS pages (TLS, images, text). `0333` adds WebKit WebContent 10-bit/planar IOSurface compatibility; with the global/backboardd CA preferences (deep framebuffer and compression disabled) Safari renders full pages (text, images, login UI) |
| Third-party arm64 apps | `0319` grants AMFI dyld policy allow bits to arm64 as well as arm64e: an unsigned arm64 Firefox build is installed, registered with `sweetuicache`, and loads pages (WebKit WebContent) |
| Bluetooth | WCN3990 HCI over UART13 and power rails brought up (`0311`–`0313`); `0317` answers LE Read Periodic Advertiser List Size in the kernel so BLE scanning no longer dies with `Command Disallowed`. Full Bluetooth functionality is still being verified |
| SSH + kernel log over USB | dropbear with **your own** key only (`ssh_pubkey` input; none = no SSH), kernel log on UDP 5140 (`tools/raphael/usblink.sh`) |
| Mainland-China IP filter | kernel `sweet_geoblock` (patch 0302): drops traffic from and to APNIC `CN` ranges, see [docs/GEOBLOCK.md](docs/GEOBLOCK.md) |
| Phone control over USB | kernel `sweet_usbctl` (patch 0303) + `tools/raphael/phonectl.py`: reboot / fastboot / recovery / power off from the PC, see [docs/USBCTL.md](docs/USBCTL.md) |
| Speaker audio | experimental TFA9874 I2S path (`0320`: `/dev/sweet_audio` in-kernel driver + SweetAudio HAL in `tools/raphael/audio/`); detected and built, but not yet confirmed audible |
| Not working yet | Speaker audio (WCD9340/LPASS ADSP path still open), FairPlay/AMS (needs the full OneiOS FairPlayIOKit bridge + SAPD Mescal port), cellular, camera, sensors; home-screen widgets still show “waiting”; the lock-screen/home wallpaper can stay black after the frame-drop changes |
| Other known issues | Boot-time crash storm (cryptexd `libimage4` panic → `ReportCrash` + `osanalyticshelper`) is mitigated with `SWEET_QUIET=1`; display path is still `mode=copy` (per-frame copy, `sweetfb_direct`/`sweetfb_hw+sweetfb_zc` under measurement); Settings > Date & Time hangs |

### GPU / Metal (2026-12-27)

- With boot-arg `sweetmtl=2`, kernel patch `0332` publishes `MetalPluginName=SweetMetal2`; `/System/Library/Extensions/SweetMetal2.bundle` translates Metal via metal2vulkan and compiles shaders with Turnip on the device; `backboardd`, `SpringBoard`, `iconservicesagent` and listed clients receive a Metal device.
- Verified on the phone: Turnip `vktest` all pass; `m2vtest` compute/render/import zero errors; system `MTLCreateSystemDefaultDevice()`, lock-screen/home/Settings compositing; all Settings icons; `SweetAudioTest` (48 kHz stereo speaker); Wi‑Fi and Bluetooth. See [docs/GPU-TURNIP-METAL2.md](docs/GPU-TURNIP-METAL2.md) and [tools/raphael/gpu-turnip/README.md](tools/raphael/gpu-turnip/README.md) for build/install/fallback details. `0333` (WebKit 10-bit surfaces) and `0334` (RPMh MC0/SH0 bus vote at GPU bring-up) are verified on the phone: Safari shows pages, `vktest`/`m2vtest` and home/Settings compositing work with `sweetgpuubwc=1`; `/var/local/mtl2-clients` keeps only `WidgetRenderer_Default` (`chronod` excluded), and CA preferences are written by the installer.

## Background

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

## Layout

| Path | What |
| --- | --- |
| `.github/workflows/` | Legacy workflow definitions (kernel, firmware, root image, mirrors). Automatic push builds are disabled; kernel work is built locally |
| `xnu/patches-11215/` | Heartwood patch series: upstream Bergamota 0001–0259; raphael 0260–0306 (board/keys/touch, A640 GPU, RTC/battery, display/scanout, cpufreq); 0302 geoblock, 0303 usbctl; 0310 Wi-Fi DHCP/link, 0311–0313/0317 Bluetooth WCN3990, 0314 helper inject, 0315 Wi-Fi preferred route, 0318 arm64e PAC emulation, 0319 AMFI dyld policy, 0320 TFA9874 audio, 0321–0323 audio host clock/work interval/RT quantum, 0324 owner-dataprotect (emulated data-protection class for wallpaper/PosterBoard), 0325 fractional-MHz microtime fix (19.2 MHz timer), 0326 SweetSurface 1D wide surface (16 MiB), 0327 unlock brightness selector fix (ignore 16.16 selector 50 correction when AppleARMBacklight drives DCS), 0328 iOS IOSurfaceSharedEvent (SweetSurface shared events/listeners/traps extracted from 0298; Apple80211 106 RSSI_BOUNDS fixed directly in `hakios.apple80211.c`), 0329 async scanout fence + tear-aligned presentation worker (off the work loop, vsync phase locked to blanking, frame-activity CPU/GPU boost), 0330 raphael cpufreq waits for GPU bring-up before writing OSM (enables the three-domain frequency governor without racing GMU boot), 0331 GPU imports caller VA ranges for Turnip BoImport (`SWEET_GPU_SEL_IMPORT_VA`), 0332 publishes the SweetMetal2 Metal plugin (`sweetmtl=2`), 0333 WebKit WebContent 10-bit/planar IOSurface compatibility (Safari verified), 0334 RPMh MC0/SH0 bus vote at GPU bring-up (`sweetddr=0` disables) |
| `xnu/gpu-abi/` | Kernel/userland GPU interface header (SweetAdreno user client) |
| `wifi/lx/` | LinuxKPI + Linux ath10k + FreeBSD compat sources built into `ath10k.o` by `tools/mk-ath10k.py` |
| `xnu/patches-11215/hakios.*` | Wi-Fi glue: Apple80211 user client, station boundary, network interface, QMI/QRTR, ath10k LinuxKPI OS layer |
| `tools/xnu-local-build.sh` | Local kernel build on macOS with the installed Xcode (same patch/dxb recipe as `xnu.yml`); `--remake` for incremental rebuilds |
| `tools/mk-ath10k.py`, `tools/geoblock/` | Build helpers for the ath10k object and the mainland-China IP table |
| `tools/raphael/` | `mkboot-raphael.sh`, `usblink.sh`, `phonectl.py`, `make-recovery-image.py`, touch host test, `WiFiManager.Settings.plist`, Chlorophyll staging scripts, `gpu-turnip/` (Turnip/metal2vulkan/SweetMetal2 patches and install scripts), and the WIP `audio/` driver/HAL tests |
| `tools/mkadt.py`, `tools/adt-gpufw.py` | Apple Device Tree for raphael (`--board raphael`, from Apple's D22AP tree) and GPU firmware into it |
| `tools/renegade/` | Bergamota's Renegade (iOS root builder, `pacstrip`); used here for the Chlorophyll staging |
| `tools/xnu-cc.py` | Re-run single kernel compiles from a CI build log (local syntax checks) |
| `patches/`, `board.toml`, `scripts/` | UniXNU firmware build (Aloha + UniXNU + DarwinBoot patches, root flashing helpers) |
| `docs/` | Bring-up notes: `IOS18.md`, the worklog, `WIFI-PORT-IOS18.md`, `GEOBLOCK.md`, `USBCTL.md`, `GPU-TURNIP-METAL2.md`, display and handover notes |

## Building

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

Not in this repository and never published: Apple IPSW contents, iOS root images, Apple device trees, the macOS
SDK's private headers, and Qualcomm firmware (GPU GMU / SQE / zap, Wi-Fi/BT firmware, taken from the phone's own
vendor image).

## Credits and licences

See [NOTICE.md](NOTICE.md). Upstream Bergamota and the original UniXNU-raphael carry no licence; their code is
included here with attribution, and the authors keep all rights to it.
