# Worklog 2026-12-24 — UniXNU iOS 18.7.8 on raphael dual-boot

Device: Redmi K20 Pro / Mi 9T Pro (`raphael`, SM8150, serial `73b3a77c`, 256 GB)
Repo: `Dimerry/UniXNU-raphael-iOS18-K20Pro` (fork of `Gsjsjzhznsz/UniXNU-raphael-iOS18-K20Pro`)

## Current phone layout (as of 2026-12-24)

| Partition | Content | Touched? |
| --- | --- | --- |
| `boot` | Android boot (daily Android / HyperOS 4) | no |
| `dtbo` | port ROM stub dtbo (required by Android) | no |
| `super`/`system`/`userdata` | Android (userdata 368.66 GiB f2fs) | no |
| `recovery` | UniXNU recovery image (test images built today; latest test = Dec-13 kernel) | yes |
| `darwin` (100.002 GiB) | first 20 GiB = HFSX root for iOS 18.7.8 (22H352, iPhone11,8 userland) | yes |

Normal power-on still boots Android. iOS entry: power+vol-up or from Android `adb reboot recovery`.

## Completed

1. **iOS 18.7.8 installed and verified with the original rec-v2 (2026-11-20) kernel**
   - Root source: Actions artifact `ios18-root` id `14828160919` from run `45192367637` (7,494,727,968 B zip,
     SHA-256 `ac9f73214c5807c27cbe68650fdb1ae37792fb3b0698f384b7c498c980d12d22`; `root.img.zst` SHA-256
     `3cc25fef05aaeca7f94e7b50a7c9c5a4e88d40aceedf00a40ac937bb452dbc1d`; uncompressed 20 GiB `root.img`).
   - Replaced both copies of the baked-in author SSH key (`raphael-ios-key-20261123`, 105 B) with a new
     ed25519 key line of the same length (`ssh-ed25519 ... raphael-ios18-2026-12-24`) by raw in-place patch.
   - Converted to dense ABL-order sparse (`raw2simg_dense.py`) and split with repo `split_for_abl.py`
     into 16 pieces (`p00..p15`, ~1.312 GiB each); `verify_pieces.py` = VERIFY OK.
   - Flashed `darwin` pieces in descending order; readback SHA-256 from Android over 20 GiB:
     `ad937ecd8aa5aef1d322f7a8b0b983b9657c4d11652ef8f2d9cfa1e0cb61a485` = PC raw image SHA-256.
   - Flashed `rec-ios18-skywalk-uc-v2.img` (release `rec-v2-20261120`,
     SHA-256 `9d582cf8995518977ff477bd6dab86e067963f0a3073025f944dc6cc568ed276`) to `recovery`.
   - Booted iOS 18.7.8; SSH root over USB CDC-ECM `1209:0001` works using WSL Ubuntu-24.04 + usbipd-win 5.3:
     `usbipd bind/attach --busid 1-9`, `/root/usblink.sh up`, phone 192.168.7.2.
   - GPU / Chlorophyll verified: `kern.sweet_gpu state=on` no hangs; backboardd `BGMTL_BB=1 (Metal)`.
   - Standby tune applied (`tools/ios-standby-tune.sh`, 28 labels disabled), date + `Asia/Shanghai` timezone set.
   - Pushed phone Wi-Fi firmware to `/usr/local/share/firmware/wifi/` (modem.mdt + modem.bNN + wlanmdsp.mbn
     + bd_f11cn.bin + 4 NV snapshots + 0-rmtfs-ram) and generated `firmware-5.bin` (60 B synthetic
     `QCA-ATH10K` metadata, per HeliumStudio-Dev/hackios-xnu-kernel README). Radio came up (`kern.sweet_wifi_step=255`).
   - Root tweaks / fixes still needed (next steps below).

2. **Root causes diagnosed**
   - **Severe flicker / tearing (user video 3.665 s, 3840x2160 HEVC 60 fps)**: frame-level brightness jumps
     30–50, half-screen content mixed from different frames. Old 2026-11-20 kernel lacks FB patches
     `0305-sweet-fb-scanout-wait-hold-slot` and `0306-sweet-fb-scanout-complete-unscanned-swaps`; old args
     carried diagnostic `sweetfb_holdflush=1` and no `sweetfb_swapsync=1`. `kern.sweet_fb` showed
     `scanout_declines=526 / scanout_frames=2771` (19% CPU copy fallbacks), `copy_frames=8`.
   - **Wi-Fi (old kernel)**: `wifi=1` radio works, wifid running, but wifid never issues scan requests
     (many Apple80211 481/483/485/51/106 requests REFUSED; no `SCAN_REQ` 10/86; old kernel predates
     2026-11-21/22 Wi-Fi IOKit/interface fixes). New kernel fixes the IOKit/interface side and adds
     `wifi_scan=1`: kernel log shows `THE SCAN HEARD 22 NETWORKS (20 at 2.4 GHz, 2 at 5 GHz, strongest -65 dBm)`.
   - **Not a GPU driver issue**: `kern.sweet_gpu` showed `state=on`, 0 recoveries/hangs; lag was display fallback.

3. **New kernel built from merged main (0bab83ab) via GitHub Actions on the fork**
   - CI fixes committed to fork `main`:
     - Enable workflows after fork (PUT actions/permissions false then true).
     - `macos-15-intel` jobs were cancelled exactly after ~15 min in queue → switch `xnu.yml` `runs-on` to `macos-15` (arm64).
     - ARM64 dxb PATH uses `/opt/homebrew/bin` only → symlink `/usr/local/bin/ccache` to `/opt/homebrew/bin/ccache`.
   - Successful run: `51545508549` (job `159304547306`), kernel artifact `xnu-kernel`.
     `kernel.development.sweet` 20,169,432 B, SHA-256
     `eb90a648b1d434670c3ef1c4eebccf064c955c1ed315e9c18ec92ef7332c4eff`.
     Contains `sweetfb_holdwait` (0305), `sweetfb_swapsync`, `geoblock`, `sweet_usbctl`,
     `WifiAddressData`, `IO80211SkywalkInterface`, `sweet_cpufreq` (0307).
   - Repack pipeline works (`mkboot-raphael.sh` + `make-recovery-image.py` + package `tools/avbtool.py`),
     using rec-v2 ADT (13,176 B) and base derived from rec-v2 (v0 header, 48 MiB FAT).
   - New kernel boot with args (with `ufsroot=darwin`, `geoblock=0`, `wifi_scan=1`, `sweetfb_swapsync=1`):
     - `kern.sweet_geoblock = 0` (mainland-IP filter disabled by boot-arg).
     - `kern.sweet_wifi_step = 255`; `en0` UP/RUNNING; kernel scan heard 22 networks.
     - **BLOCKER**: SpringBoard crash-loops (SIGTRAP, pc `0x1ad70ee30`, 7–35 crashes/min), `swaps=0`.
     - Ruled out: `sweetfb_swapsync`/`wifi_scan` args (removed → still crashes);
       `0307 cpufreq` (`sweetcpufreq=off` → still crashes).
     - Next isolation in progress: test the 2026-12-13 kernel artifact (`d703d683`, pre-merge, run
       `49118917800`, SHA-256 `4b4ddac62ba678496dd7636e37f2ba10d22fc821085f453fbd83e2369d568c5c`) with the
       same args. If it works, bisect the merged PR patches (0302 geoblock / 0303 usbctl / 0304 reboot
       mode / 0305+0306 display / 0307 cpufreq) by building variants without each; keep 0305/0306 + Wi-Fi.
       If it also crashes, check arm64-host build difference vs Intel build / boot args / ADT.

## Useful boot args (latest candidate)

```
debug=0xc serial=3 cpus=8 rd=ufsroot0 unentitled_ios_sim_launch=1 ignition_level=1
launchd_unsecure_cache=1 wdt=-1 sweetfb_hz=60 sweetusb=2 sweetarm64e=1 sweetlog=0
sweetgpu=8 sweetgpufreq=g ufsrw=1 rootrw=1 sweetfb_noconsole=1 sweetfb_mdp=1
sweetfb_scale=2 sweetfb_scanout=1 sweetfb_swapsync=1 ufsroot=darwin geoblock=0
wifi=1 wifi_irq=0 wifi_file=0 wifi_lx=2 wifi_station=1 wifi_iokit=1 wifi_join=0
wifi_loud=1 wifi_smmu=2 wifi_bdf=bd_f11cn.bin wifi_keep=1 wifi_delay=20 wifi_scan=1
```

Notes: omit `sweetfb_holdflush=1` (diagnostic only, causes CPU copy fallbacks). For WPA2 auto-join add
`wifi_join=1 wifi_file=1 wifi_sae=0` and put `network` file (line 1 SSID, line 2 passphrase) in
`/usr/local/share/firmware/wifi/network`. Do not set `wifi_join=1` without that file (driver start returns ENOENT).

## Local artifacts kept on the PC (D:\hackios-raphael-backup\unixnu-ios18\)

- `root.img` (patched root, 20 GiB, sha256 ad937ecd...), `root.simg`, `pieces/p00..p15`
- `rec-ios18-skywalk-uc-v2.img`, `rec-ios18-new-20261224.img` (main kernel + sync args; SpringBoard crash),
  `rec-newkernel-nosync.img`, `rec-newkernel-nocpufreq.img`, `rec-dec13-nosync.img` (test)
- `build3/xnu-kernel/` (new kernel + build log), `xnu-kernel/` (Dec 13 kernel), `scripts/` (helper scripts +
  worklogs), `wifi-fw/` (phone Wi-Fi firmware + firmware-5.bin), `keys/` (root SSH key pair),
  `ios18-kernel.log` (UDP 5140 kernel log), `README.txt`
- Full step scripts: `build_new_rec.sh`, `build_nosync.sh`, `build_nocpufreq.sh`, `build_dec13.sh`,
  `patch_only.py`, `raw2simg_dense.py`, `run_pipeline.py`, `flash_ios18.ps1`

## Next steps

1. Finish isolating SpringBoard crash: test Dec-13 kernel; if OK, remove/exclude PR patches one by one
   (start with 0304/0303/0302; 0305/0306 are required for flicker) and rebuild via GitHub Actions.
   Consider building on x86_64 runner if arm64 build is suspect (macos-15-intel pool was timing out today).
2. Verify flicker fix with `sweetfb_swapsync=1` + 0305/0306: expect `scanout_declines ~0`, `copy_frames`
   low, `swap_wait_timeouts=0`, no whole-screen tearing in a new 60 fps video.
3. Wi-Fi scan/join: after UI boots, test Settings Wi-Fi scan with new kernel; if wifid still does not scan,
   either add missing Apple80211 requests or use `wifi_join=1` + `wifi_file=1` + `network` file with a WPA2
   hotspot (e.g. 荣耀 WIN) and verify DHCP + Safari/browser.
4. Optional: rebuild root image with larger `size` if more than ~3.3 GiB free needed (current 20 GiB root).
5. Restore phone to daily Android (HyperOS 4):
   - `boot` and `dtbo` are untouched → normal power-on already boots Android.
   - `recovery` currently holds a test iOS image; flash back TWRP `recovery.before.img` from the one-click
     package backup if a daily Android recovery is wanted (keep `darwin` intact to resume iOS work).
   - Continue iOS work from home by re-flashing a new recovery image via fastboot and booting recovery.

## Addendum — 2026-12-24 evening: stop GitHub Actions builds, continue on MacBook M5

- **Decision: no more GitHub Actions builds.** The fork is kept only as source archive, worklog and existing
  artifacts. Do not trigger `xnu.yml` (or other workflows) again.
- Next kernel builds will be done locally on the user's MacBook Air M5 (macOS 27 + latest Xcode).
  - The xnu-11215 / dxb toolchain in this repo is pinned to the macOS 15.3 / Xcode 16.2 era. On macOS 27 +
    latest Xcode expect SDK/header/clang differences. Options in order:
    1. Install Xcode 16.2 alongside the latest Xcode (if it runs on macOS 27) and point `DEVELOPER_DIR` at it.
    2. If Xcode 16.2 does not run on macOS 27, use a macOS 15 VM (UTM / VMware) on the M5 for the xnu build,
       or patch the build for the new Xcode/SDK and fix compile errors.
  - Local build recipe = the steps in `.github/workflows/xnu.yml`: fork main (0bab83ab), pinned
    `blacktop/darwin-xnu-build` 663906528d1cd5ea8fde7de6f16de73db9511549, copy `xnu/patches-11215/*.patch|*.sh`
    plus support files (`sweet_scanout.*`, `raphael_dsi.*`, `hakios.*`, `raphael_io80211_stub.cpp`,
    `sweet_geoblock*`, `sweet_usbctl*`), generate `sweet_geoblock_cn.h` with `tools/geoblock/mk_geoblock_cn.py --fetch`,
    build `ath10k.o` via `tools/mk-ath10k.py` and link with `KERNEL_EXTRA_OBJECTS`, use ccache at
    `/opt/homebrew/bin/ccache` on arm64.
  - Existing GitHub artifacts on the fork (kept for reference, not for new builds):
    - run `51545508549` `xnu-kernel` = arm64 main build (kb: boots, Wi-Fi scan OK, geoblock=0 OK, but SpringBoard
      SIGTRAP crash loop; sha256 `eb90a648b1d434670c3ef1c4eebccf064c955c1ed315e9c18ec92ef7332c4eff`).
    - run `49118917800` Dec-13 kernel (`4b4ddac6...`); the Dec-13 test boot also showed `swaps=0` / SpringBoard
      crashes in the captured log — recheck `ios18-kernel.log` locally to split segments before concluding.
- Phone restored for daily use: `boot` = Android (HyperOS 4) unchanged, `dtbo` = stub unchanged, normal power-on
  goes to Android. `recovery` held a test iOS image; if daily Android recovery is wanted, flash back the TWRP
  backup `recovery.before.img`. `darwin` keeps the iOS 18 root for later resumption.

- **Restored for travel (2026-12-24 evening):** phone boots Android HyperOS 4 (`V816`, `OS4.0.0.16.XPCCNXM`, Android 17, `CP2A.260605.016`); `recovery` flashed back to `images/twrp-original.img` (sha256 `4161f9f59b510d5dac34d1e21138e9f904aab0f9ad4b86664ff908ec8e84b8bf`, readback matches). `boot`, `dtbo`, `super`, `userdata` untouched; `darwin` keeps the iOS 18 root so work can resume at home by flashing a new UniXNU recovery image.

## Addendum — 2026-12-24 night: local MacBook build with Xcode 27 works; macOS-desktop gating fix (0308)

- **Local build environment set up on the MacBook (macOS 27.3, Xcode 27.3, Apple clang 21), no old Xcode / KDK.**
  - `tools/xnu-local-build.sh` rewritten for this repo: same recipe as `xnu.yml`, uses the installed Xcode, runs the
    APNIC geoblock generation, builds `ath10k.o` with `tools/mk-ath10k.py` (linked via `KERNEL_EXTRA_OBJECTS`), applies
    all patches/support files into dxb, with fatal-patch checks. `--remake` re-runs make on the existing tree;
    `XNU_SKIP_PATCHES="0297 0298"` leaves matching patches out for bisection.
  - Local tools live (gitignored) in `research/toolchain/bin`: cmake/ninja from the other toolchains, ccache 4.14.4,
    Python 3.13, ripgrep; `xnu-deps/` is now ignored. `research/xnu-local/apple-headers/TrustCache/` caches the five
    `EXTERNAL_HEADERS/TrustCache` headers dxb normally restores from the old git tag (shallow clone has no tag).
  - Xcode 27/SDK 27 compatibility fixes:
    - SDK 27 no longer ships `Kernel.framework/PrivateHeaders`: dxb is patched to point `INCFLAGS_PLATFORM` at
      libplatform's `private/platform` headers staged in `fakeroot/.../Kernel.framework/Versions/A/PrivateHeaders/platform`
      (the same hook is in `xnu.yml`).
    - `BOUND_CHECKS=0` in the local script and `xnu.yml`: clang 21 auto-detects `-fbounds-safety` and enables it,
      which then rejects Skywalk's `__counted_by` flexible-array macros; CI with Xcode 16.2 effectively built with 0.
    - `tools/mk-ath10k.py` applies every `wifi/lx/ath10k/patches/*.patch`, hashes files without `hashlib.file_digest`
      (works on Python 3.9), and `wifi/lx/ath10k/patches/no-counted-by.patch` drops the Linux 7.0.14 `ce.h`
      `__counted_by` annotation that clang 21 rejects.
    - `xnu.yml` no longer pins Xcode 16.2: `xcode_version` empty uses the runner's selected/default Xcode; the input
      still selects `/Applications/Xcode_<ver>*.app` if given.
  - Full local build produced `research/xnu-local/dxb/fakeroot/System/Library/Kernels/kernel.development.sweet`
    (sha256 `86c5d317c1e3e48b2b013c0dcdbe20d1e5c8f4587a36221986e0c3a755e51775`) with all current patches (0294-0307).

- **Regression hypothesis and fix (new patch 0308-sweet-ios-gate-macos-windowserver.patch).**
  - The macOS 15.3 desktop-only additions (0296 Quarantine policy, 0297 built-in IOHIDSystem/SweetIOFramebuffer,
    0298 IOSurfaceRoot + graphics-comm-page/shared-event selectors, 0299 IOMobileFramebuffer selector 29/83, 0300
    `getService`, 0301 SHA3/SB emulation) were active on iOS 18 too: their gate fell back to `sweetarm64e=1`, which
    iOS 18 boots also pass for arm64e userland (so `SweetIOHIDSystem` registered an `IOHIDSystem` service and the new
    IOSurface paths answered iOS 18's IOSurface.framework differently). This is the most likely source of the
    SpringBoard SIGTRAP loop after the Dec-12/13 merges (old rec-v2 predates all of 0296-0303).
  - 0308 adds a shared `sweet_macos_enabled()` in `kern_exec.c`: explicit `sweetmacos=1/0` wins; iOS roots
    (`ufsroot=darwin`) return false; otherwise falls back to `sweetarm64e=1` for macOS desktop. It gates the above
    macOS pieces (Quarantine policy, IOHIDSystem/IOFramebuffer start, IOSurfaceRoot service + WCS selectors fall back
    to the old default reply, IOMobileFramebuffer 29/83, `getService` returning NULL, SHA3/SB emulation). Wi-Fi stack,
    display 0305/0306 fixes, cpufreq 0307, geoblock/usbctl remain active. Pass `sweetmacos=0` explicitly to force off
    on any other iOS root name, or `sweetmacos=1` for macOS.
  - Rebuilt kernel with 0308: `out/kernel.development.sweet.ios-gate-macos` (20,363,368 B, sha256
    `696c93da9a0d6df9966cd042116591a8efd4bb928b2da975e65e26329cddcd86`); baseline before 0308 was sha256 `86c5d317...`.
  - Next on phone: pack this kernel with `mkboot-raphael.sh`, flash `recovery`, boot with the worklog args (optionally
    add `sweetmacos=0`): expect no `SWEET SURF: IOSurfaceRoot registered`, no `SWEET Quarantine: "Quarantine" syscall
    policy registered`, `swaps > 0`, no SpringBoard crash loop. If it still crashes, bisect with
    `XNU_SKIP_PATCHES` (next: 0302 ext-resolver / 0303 sentinel) on the now-local build.

## Addendum — 2026-12-25: iOS-only build, SIGTRAP root cause, Wi-Fi works, Bluetooth port WIP

- The macOS desktop additions (0296–0303 macOS pieces) and the 0308 gate were removed from the iOS build; the
  local build script and `xnu.yml` now skip them by default, and 0308 was deleted.
- SpringBoard SIGTRAP at unslid `0x1a3332e30` was triggered by the old 0304 `CTLFLAG_KERN` sysctl and independently
  by 0307 cpufreq with scheduler core steering (`sweetamp=1`). New 0304 uses a direct `sweet_reboot_set_mode()`;
  with 0307 and `sweetamp=0` SpringBoard is stable and unlock is fast, while 0307 remains skipped by default for now.
- `phonectl.py` falls back to `/usr/bin/nc` when Python UDP sends fail on the USB point-to-point link; reboot over
  USB was verified.
- Wi-Fi: `xnu/patches-11215/hakios.wifi.c` got `wifi_ssid`/`wifi_psk` test fallbacks and a "don't rejoin if already
  joined" standing-network fix; `wifi/lx/src/lx_80211.c` stops sending `EAPOL-Start` after the handshake has begun
  (that frame crashed WLAN firmware), attaches the interface after join, and `hakios.lx.c` keeps the radio link down
  until associated. `0310-sweet-net-wifi-dhcp.patch` only marks static links as `HiddenConfiguration` so configd runs
  DHCP for en0; `hakios.sta.c` suppresses duplicate power events/rejoin loops. Verified on ASUS (WPA3 SAE/PMF):
  DHCP 192.168.1.19, gateway 192.168.1.200, ping and TCP/22 reachable from the Mac.
- Bluetooth WIP: `0311-raphael-bt-wcn3990.patch` ports the beryllium WCN3990 bring-up to raphael (UART13/QUP wrapper2
  at 0xc8c000, GCC 0x52014, TLMM gpio43–46, ldoa7+ldoc2 rails, UFS bluetooth-partition firmware/MAC fallback,
  HWCG-aware clock check). First probe read wrapper2 clocks correctly but treated the S/HWCG branch as off; fixed in
  the patch. Hardware validation of the fixed build is still pending (the phone became unresponsive during the
  previous test and was rebooted back to Android).
- Known remaining issues: lock-screen/home wallpaper is black after the lock-screen frame-drop work (PhotoPoster /
  PosterBoard path), some Settings icons are missing on all iOS 18 kernels, and Bluetooth needs the next hardware run.

## Addendum — 2026-12-25 night / 2026-12-26 early: Wi-Fi 18 join + power, Safari, BLE LE scan fix (bt29–bt33)

- Kernel artifacts: `out/kernel.development.sweet.iosonly-bt33` (20,267,920 B, sha256
  `3576f6ba38cec20649d3154fd167f357dd8fbf88fee457c54d900f4ede6b9378`) in
  `out/rec-ios18-bt33.img` (sha256 `54a277c66f3417cf7535d06bb9c4a424241ca4e68f553640a25ab388983df146`);
  currently flashed to `recovery` (bt29–bt32 are in `out/rec-ios18-bt29..bt32.img`).
- Wi-Fi:
  - bt29: iOS 18 scan requests are 5528 bytes; `SCAN_REQ` length layout extended and all channels scanned
    (`hakios.apple80211.c`). Candidate list works.
  - bt30: iOS 18 ASSOCIATE is 900 bytes; added `apple80211_assoc_ios18`
    (`ssid_len@0x10`, `ssid@0x14`, `bssid@0x34`, `key_len@0x40`, `key_cipher@0x44`, `key@0x4c`).
    Verified join of ASUS, DHCP 192.168.1.53, IPv6.
  - bt31: Wi-Fi switch off/on root cause: `/private/var/preferences/SystemConfiguration/com.apple.wifi.plist`
    had `AllowEnable=0`, so wifid started with `wirelessPowerOn=OFF`; when the radio appeared later, the driver
    raised device power ON, making `SET POWER OFF` a no-op in `WiFiManagerSetPower`. `hakios.sta.c` now:
    remembers `sta_on` before `sta_ops` exists, accepts early `ask_power`, returns OFF for `get 19` until the
    station attaches, and emits `HAKIOS_STA_DRIVER` + `POWER` to match the saved state at attach. Verified both
    startup paths with `AllowEnable=0` and `AllowEnable=1` in kernel logs. On the phone the plist was changed to
    `AllowEnable=1` (backup: `/private/var/tmp/com.apple.wifi.plist.allow0.bak`).
- Safari: bt28 full rebuild lost the manual dylib inject in `kern_exec.c`; `MobileSafari` was not getting
  `libsafari-helper.dylib`. Added `0314-sweet-helper-inject.patch`, restored injection for `fairplayd.H2` and
  `MobileSafari` (boot logs show `SWEET INJECT ...` + `helper exec flags 0x22000005`).
- Bluetooth LE scan (`0317-sweet-bt-le-periodic-list-size.patch`):
  - Root cause found on live hardware with a temporary kernel-control client (`out/sweet_btctl`): WCN3998
    answers **LE Read Periodic Advertiser List Size (0x204a)** with success/size 3, but after that the
    controller rejects legacy `LE Set Scan Parameters (0x200b)`, `LE Set Scan Enable (0x200c)` and
    `LE Read Advertising Channel Tx Power (0x2007)` with `Command Disallowed (0x0c)` until reset. Apple's
    bluetoothd sends 0x204a during init before the first scan, so LE scanning was permanently dead.
  - The earlier bt32 experiment forcing `Write LE Host Support` Simultaneous_LE_Host 1 → 0 was unrelated and
    removed (patch 0316 deleted).
  - 0317 intercepts 0x204a locally and answers `Command Complete status 0 param=3` (same value the controller
    reported), never sending it to the controller. Verified in bt33 boot log: 0x204a logged once as answered by
    kernel, **zero** `LE opcode ... Command Disallowed` lines, HCI RX packets increasing during scans.
    BLE scan enable is still to be verified visually in Settings.
- Current incident (2026-12-26 ~01:29): while using host LLDB + `/usr/libexec/debugserver --waitfor=amsfp2` to
  inspect AppleMediaServices, the phone stopped responding; kernel console last line at 01:29:25, USB Ethernet
  `en5` disappeared after a host `USBDeviceReEnumerate` attempt. Host port stats show 109 address/enumeration
  failures, so the phone needs a physical power-button reset (hold ~10 s), then normal boot returns to Android;
  re-enter iOS with `adb reboot bootloader` → flash/keep `rec-ios18-bt33.img` in recovery → `fastboot reboot` →
  `adb reboot recovery`. Avoid leaving debugserver attached / don't force-kill debugserver sessions; prefer
  static/helper diagnostics.
- FairPlay/AMS status (offline analysis): helper `ok1200 ool1200` is received by AMS as a valid 212-byte MIG
  reply (outblob/count/port/3 scalars parsed in lldb trace), but `AMSFairPlayGetHardwareInfo` (`hwraw`) still
  returns `-42018`, `AMSFairPlayGetDeviceType` (`dtraw`) `-42605`; helper fails MIG 1202/1203 with
  `KERN_FAILURE`. Wires: 1203 is a 24-byte no-arg call → 52-byte reply with 4 u32 outputs; 1202 is an 84-byte
  call with 1 OOL 16-byte hash + inline 16 bytes → 72-byte complex OOL reply. OneiOS docs (`/tmp/sapd.md`)
  confirm that even with FairPlay hardware info, Weather/Stocks need the local SAPD Mescal signer +
  `libhakios-mescal.dylib` hooks; just fixing fairplayd MIG is not enough for full AMS requests.
- Known still open: status bar Wi-Fi disconnected-state display, actual speaker sound (needs WCD9340/LPASS ADSP
  driver), FairPlay/AMS (needs real Mescal/SAPD signing path), visual BLE scan/UI tests, Wi-Fi switch/restart
  persistence validation after reboot.

## Addendum — 2026-12-26 morning: FairPlay MIG 1200/1202/1203 experiments, lost FairPlayIOKit bridge in bt28+

- No new kernel image was built/flashed; `recovery` remains `out/rec-ios18-bt33.img`. The phone is back on the
  stable `/usr/lib/libfairplay-helper.dylib` (`out/libfairplay-helper.dylib`, sha256 `c08a8fb9...`; rebuilt inode
  with `rm` + `cp`, fairplayd restarted and reloaded it). Diagnostic state restored to `/private/var/tmp/fp_mode =
  ok1200 ool1200`, `fp_inline_1200.hex` / `fp_rsp_1200.hex` = 24-byte `01000000..`, `fp_scalars_1200.hex = 0`.
  The experimental real-MIG branches were removed from `research/fairplay/sweet_fp_serve.c` again.
- Offline/device-side experiments against `fairplayd.H2` MIG (using helper probe builds with `/private/var/tmp/fp_mode`):
  - MIG 1203 (`0x23a0` wrapper) is a no-arg query whose real implementation (`0x487c`) simply returns
    `KERN_SUCCESS` with four fixed u32 outputs `74, 28, 0, 42`. The existing fake 52-byte reply is byte-identical
    to the real one; no further work needed there.
  - MIG 1202 real handler (`0x222c` wrapper -> impl `0x4230`) crashes `fairplayd.H2` with SIGSEGV when called
    directly from the helper (pc in shared cache, pushed from the helper after the wrapper); do not enable the
    `real1202` diagnostic mode. Fake 1202 success changes `dtraw` from `-42605` to `-42023`, but still fails.
  - MIG 1200 (`0x1fb8` wrapper -> impl `0x5390`) request is 64 bytes: complex, 1 OOL descriptor holding the
    1122-byte DER certificate, NDR, three u32 args `(2, 2, 1122)`. Its 212-byte reply layout in the helper is
    correct: OOL descriptor @0x1c (flags @0x24, size @0x28), port descriptor @0x2c, NDR @0x38, in/out u32 @0x40,
    128-byte inline out @0x44, OOL out length @0xc4, three u32 scalars @0xc8..0xd3. Varying inline/scalar contents
    or OOL length (24 vs 128 bytes) still gives `hwraw = -42018`; an empty OOL reply (`plen=0`) gives `hwraw =
    -42023`. Inline and OOL bytes are clearly consumed/validated beyond MIG shape, and fake zeros/ones cannot
    satisfy it — `AMSFairPlayGetHardwareInfo` / `GetDeviceType` need real FairPlay semantics, not a MIG stub.
- Important regression found while reviewing old logs: **bt23–bt27 kernels contained a minimal software
  `com_apple_driver_FairPlayIOKit` bridge** (`SWEET FP:` kernel messages; classes
  `com_apple_driver_FairPlayIOKit` / `com_apple_driver_FairPlayIOKitUserClient`; selectors 22/23/21/40/26;
  `fairplayd.H2` ran ~2.2–2.5 s and drove selectors 22/23/21 before exiting). That manual kernel change (like the
  manual `kern_exec.c` helper inject) was lost in the bt28 full rebuild; bt33 logs show
  `IOK fairplayd.H2: matching com_apple_driver_FairPlayIOKit -> 0 found` and `fairplayd leaving via destructor
  after 25 ms`. The source of that bridge is no longer in the worktree (only bt27 kernel binary retains it).
  Note the old minimal selector-26 response made `fairplaydeviceidentityd` crash (`far=0x100000060`), so it should
  not be restored blindly.
  - The full OneiOS solution is larger: a complete software FairPlayIOKit bridge
    (`OneiOS/kernel/patches/oneios-hosted/fairplay/OneiOSFairPlay.cpp`, 1510 lines, with kernel relay for
    selector 21 so real `fairplayd.H2` stays resident and serves MIG natively) **plus** the SAPD Mescal signing
    service (`tools/sapd` Rust binary + staged Apple assets) and `libhakios-mescal.dylib` injection into Weather/
    Stocks/AMS daemons (plus weatherd LaunchEvents preservation). Fake MIG success replies or the old echo bridge
    are not sufficient; this is a separate multi-part port.
- Current device status: iOS bt33 running, SSH `root@192.168.7.2` alive, fairplayd helper serving stable
  fast-fail/fake config, logs still arriving in `out/bt27b-log.txt`. Pending user verification: BLE scan list,
  Wi‑Fi list/ASUS join/toggle/persistence, Safari launch, status-bar Wi‑Fi disconnected state (needs exact
  symptom if still wrong). Still open beyond a single fix: speaker audio (WCD9340/LPASS ADSP driver) and
  FairPlay/AMS (full bridge + SAPD Mescal port above).

## Addendum — 2026-12-26 morning: Wi-Fi off→on -19 / firmware crash after disconnect (bt34, bt35)

- User test on bt33: Wi-Fi can list, join ASUS, switch off, and switch on, but after off→on joining a
  hotspot fails; may also disturb Bluetooth. Volume adjusts but there is still no speaker sound.
- Root cause found in the bt33 log (and reproduced) for the off→on failure:
  - While **connected** (WPA3 SAE/PMF), switching Wi-Fi off enters `boundary_power(false)` →
    `station_leave()`: it set the Protected bit on the deauthentication frame and attached
    `pairwise_key` (`frame_send()`), then sent it through ath10k's WMI management-TX path (no key /
    hardware-encryption parameters). The WCN3990 firmware crashed immediately (`MPSS changed ...
    wlan = 0x2`, QRTR WLFW service exits, `firmware crashed!`), ath10k entered recovery and the
    following `key_drop()` hit `failed to install key ... -60` (3 s timeout).
  - In the old bt33 path `station_down()`/`ath10k_stop()` additionally sent QMI WLFW_OFF, and the
    next start returned `-19` because `lx_os_radio_powered()` depends on the firmware-ready and
    not-crashed state; in bt34 the protected deauth alone was enough to crash firmware even with
    `station_down()` skipped.
- bt34 (`out/kernel.development.sweet.iosonly-bt34`, sha256
  `f233659978ca15ca9c174599abc0c659af3ebba869334290698f405b4d48794b`,
  `out/rec-ios18-bt34.img`, sha256
  `dc1f88c1dd5dbaa9e040589d54f8dabdf3cf8d082b7792ba94ae59c128a05c62`):
  - `wifi/lx/src/lx_80211.c` `boundary_power(false)` no longer calls `station_down()` (it keeps the
    interface/firmware up; only disconnects the station and emits POWER 0). This alone made
    off/on work when **not connected**, but a connected off still crashed firmware.
  - Verified via a tiny signed Apple80211 ioctl tool (`/private/var/tmp/wifitest3`, same
    SIOCGA80211/SIOCSA80211 requests as wifid): disconnected off/on cycles and scans worked, no
    `-19`, but connected off reproduced `MPSS changed wlan=0x2` + `firmware crashed!`.
- bt35 (`out/kernel.development.sweet.iosonly-bt35`, sha256
  `7f335c04bf5ee7df0b51d699e67459160da0b9f53e38ee29fc3bbd6c97a71df1` (20284256 B; FAT chain grew
  by 32 clusters / 16 KiB alignment page), `out/rec-ios18-bt35.img`, sha256
  `f697f5664a3ed1500efc6257cbd03e1ad9212f9d4375feb63cca98a325b22e5f`) — **currently flashed and
  booted on the phone**:
  - `frame_send()` no longer sets the Protected bit / `hw_key` on robust management frames; the
    deauth is sent unprotected through the WMI management-TX path (comment updated in
    `wifi/lx/src/lx_80211.c`). `boundary_power(false)` still keeps the radio up.
  - Tested the full connected sequence with wifitest3: join ASUS (SAE, `THE NETWORK IS JOINED`),
    set POWER 0 (wifid briefly asserted power 1 again since the test bypasses its preference, but
    the kernel ran `power switch 0 done: error 0`, `the network is left`, `the link, 0`, `power 0`),
    set POWER 1 (`power switch 1 done: error 0`, `power 1`), scan, join ASUS again → joined
    (`ASSOCIATE_RESULT` value 1). A second cycle also joined again. No `MPSS changed` at runtime,
    no `firmware crashed!`, no `failed to power on device: -19`, no interface teardown in the
    bt35 boot; the only remaining warning is `failed to install key ... -60` (3 s WMI
    disable-key completion timeout, which no longer crashes firmware and join still succeeds).
  - Device state after test: bt35 running, Wi-Fi joined to ASUS, SSH alive, log continuing in
    `out/bt27b-log.txt`.
- Remaining known open: speaker still silent (needs WCD9340/LPASS ADSP audio driver); FairPlay/AMS
  needs the full OneiOS FairPlayIOKit + SAPD Mescal port; status-bar Wi-Fi disconnected state
  still needs user confirmation of the exact symptom after bt35 testing.

## Addendum — 2026-12-26 afternoon: bt36–bt38, WebKit arm64e PAC emulation, Wi-Fi status-bar fix

- **WebKit JIT arm64e PAC emulation (bt36; verified on bt37).** WebKit's JIT emits arm64e PAC
  instructions at runtime (`RETAB` at `0xd65f0fff` was the first SIGILL), while the system userland
  is pacstripped. `osfmk/arm64/sleh.c` now has `sweet_emulate_pac()` (under `sweetarm64e=1`, EL0
  only) covering RETAA/RETAB, PAC/AUT*, XPACI/XPACD, BRAA/BLRAA*, LDRAA/LDRAB with writeback, and
  PACGA (same deterministic mix as `tools/renegade/pacstrip.py`). The diff was local-only during
  the bt36/bt37 builds; it is now tracked as `xnu/patches-11215/0318-sweet-arm64e-pac-emulation.patch`
  and matches `research/xnu-local/dxb/xnu/osfmk/arm64/sleh.c`.
  - bt36: `out/kernel.development.sweet.iosonly-bt36` (20,284,440 B, sha256
    `c1eb9f49032d4460de7311e71c3e1e089830613dade8596f6c3f12ba88c02a78`), `out/rec-ios18-bt36.img`
    (sha256 `f9938f5d56c0f61f7321232c1928dae70c3a7046f711f8ed85efd8538b5c92c8`).
  - Verified on bt37: kernel log `SWEET: emulating RETAB at pc=... instr=0xd65f0fff`, no
    `CRASH com.apple.WebKit`; MobileSafari, WebContent, GPU and Networking extension processes all
    stay running; Safari loads `https://cn.bing.com` fully (TLS, images, page text) with network up.
  - bt37 network tweak: `hakios.net.c` `hakios_net_link_state_unit()` clears/sets `IFF_RUNNING`
    with link state (measured `en0` flags `8803<UP,BROADCAST,SIMPLEX,MULTICAST>` on Wi-Fi off).
    `out/kernel.development.sweet.iosonly-bt37` (sha256
    `973bf3b55620519f13a0511febdb3c83509f87a3b8ff64c630bbe6c3590de9db`),
    `out/rec-ios18-bt37.img` (sha256 `1873ab21a89d9155853f340f8ef2426eda726c480d56d700cb14cf1ca28fab1a`)
    — **currently flashed in `recovery` and booted on the phone**.
  - bt38 (built, **not flashed**): `hakios.net.c` `SIOCSIFFLAGS` only sets `IFF_RUNNING` for a
    wireless interface when `IFF_UP && n->up`. `out/kernel.development.sweet.iosonly-bt38`
    (20,300,824 B, sha256 `bc79bbecb33284629b70b5f369e70960a190643a3e7ff926dedeb65946cd157e`),
    `out/rec-ios18-bt38.img` (sha256 `26d7dcb2fc80099141b8c736da3f13ba0849bf7070b4a4f7e5c1e56a31dbd4f2`).
- **Wi-Fi status-bar grey icon root cause and fix (verified on bt37).**
  - wifid's `__WiFiManagerDeviceLinkCallback` deliberately holds off the client link-up event when
    `WiFiManager/LinkUpEventAfter4way` is enabled and the association is WPA/RSN
    (`Hold off dispatching client link up event until 4 way completes.`). It waits for
    `APPLE80211_M_SUPPLICANT_EVENT` from the kernel, which this port never posts, so it never logs
    `Dispatching client link up event.` After a Wi-Fi link-down, `SBWiFiManager` misses the next
    link-up callback and keeps its cached `signalStrength=0` (grey icon) even while Internet works.
    Kernel log confirms the 4-way handshake itself completes (`lx: ... THE KEYS ARE GIVEN TO THE DRIVER`).
  - Fix: standard FeatureFlags override at `/Library/Preferences/FeatureFlags/Settings.plist`
    (`/private/var/preferences/FeatureFlags/Settings.plist`): `WiFiManager` ->
    `LinkUpEventAfter4way` -> `Enabled=false` (repo copy:
    `tools/raphael/WiFiManager.Settings.plist`). `_os_feature_enabled_impl()` reads the
    `com.apple.featureflags.shm` shared memory built by `/usr/libexec/init_featureflags` from the
    plists; `FFConfiguration stateForFeature:domain:` reads plists directly, which explained why it
    reported disabled while `_os_feature_enabled_impl` still returned 1 until the shm was regenerated
    (`shm_unlink("com.apple.featureflags.shm")` + `/usr/libexec/init_featureflags`). After that
    `_os_feature_enabled_impl("WiFiManager","LinkUpEventAfter4way")=0`.
  - With the flag disabled, UI Wi-Fi off→on→tap ASUS immediately updated the status bar from grey to
    black/full bars (192.168.1.43, default route via 192.168.1.200), and after a full reboot
    (rebooted to Android, then `adb reboot recovery` into bt37) the flag was still 0 at boot without
    manual shm steps; joining ASUS from Settings produced the black Wi-Fi icon again. `Safari`
    launched after boot also loads pages. Root cause B in the handover (kernel
    `APPLE80211_M_SUPPLICANT_EVENT`) is unnecessary for now, though still the more upstream-correct
    long-term fix.
  - Phone state: bt37 running, Wi-Fi associated to ASUS, Settings Wi-Fi page open, screen unlocked;
    deleted `/private/var/tmp/sd2` sysdiagnose directory to free ~380 MB.
- Remaining known open: actual speaker sound (WCD9340/LPASS ADSP driver), FairPlay/AMS (full
  OneiOS FairPlayIOKit + SAPD Mescal port), third-party browser IPA install/evaluation (Firefox iOS
  unsigned build exists outside the repo at `/Users/chang/opencode/打包/build/FirefoxDD/Build/Products/Firefox-iphoneos/Client.app`).

## Addendum — 2026-12-26 late afternoon: bt39 AMFI dyld policy for arm64 apps, Firefox installed & verified

- **bt39 (flashed & running) — third-party arm64 apps can load `@rpath` frameworks.**
  - Installed the unsigned arm64 Firefox build (`/Users/chang/opencode/打包/build/FirefoxDD/Build/Products/Firefox-iphoneos/Client.app`,
    359 MB source / 394 MB on disk) to `/Applications/Firefox.app` (tar over SSH) and registered it
    with `sweetuicache /Applications/Firefox.app`; registration persists across boot. (Launching while
    SpringBoard was still on its pre-registration process returned SBSLaunchError 9; after a
    SpringBoard respawn it returned 0, and later boots find it directly.)
  - First launch still died in dyld (`Client-2026-12-26-142157.ips`): `Library not loaded:
    @rpath/Dip_1DBDD420_PackageProduct.framework/Dip_1DBDD420_PackageProduct`, `Reason: tried:
    '/usr/lib/swift/...' ... (security policy does not allow @ path expansion)`. Ad-hoc signing Client
    with `codesign -s -` did not change it. Disassembling device `/usr/lib/dyld` showed
    `ProcessConfig::Security` gets policy from `amfi_check_dyld_policy_self` (AMFI op 0x5a) and only
    expands `@rpath`/`@executable_path` when bit 0 of the returned flags is set
    (`SecurityC2` stores `w0 & 1` at ProcessConfig+0x121; `Loader::getLoader` checks it).
  - Root cause in `bsd/kern/sweet_amfi.c`: `SWEET_AMFI_OP_DYLD_POLICY` was gated with
    `sweet_arm64e_enabled() && sweet_proc_is_arm64e(p)`, so every arm64 third-party app (Xcode default
    ARCHS is arm64) got `ENOPOLICY`, dyld marked it restricted and refused `@rpath` expansion. Changed
    the condition to just `sweet_arm64e_enabled()` (grants the same
    `AMFI_DYLD_OUTPUT_ALLOW_ALL = 0x3ff` bits to arm64 and arm64e processes), tracked as
    `xnu/patches-11215/0319-sweet-amfi-dyld-policy-arm64.patch` (source matches
    `research/xnu-local/dxb/xnu/bsd/kern/sweet_amfi.c`; dry-run applied cleanly to the pre-edit file).
  - `out/kernel.development.sweet.iosonly-bt39` (20,284,440 B, sha256
    `2aca8933d6fa98f0f1c06c266c9838cc25656f9c616e31b84aef7da496774dd8`) built with
    `tools/xnu-local-build.sh --remake -j8`. `out/rec-ios18-bt39.img` (67,108,864 B, sha256
    `75718678dd88247151d41c6b15c14a05662876e08c9ea0a76dd9bec3cb365146`, header name `IOSBT39`, body id
    `549a860dee1352a0`). Because `mcopy`/mtools is not installed on this Mac, the v0 image was packed by
    copying `/private/tmp/bt37-v0.img` (same 20,284,440 B kernel size) and overwriting the kernel
    payload's FAT cluster chain in place; then `make-recovery-image.py --dtbo /private/tmp/dtbo.bin
    --dtb /private/tmp/dtb.bin --name IOSBT39` on `/private/tmp/bt39-v0.img`, and
    `avbtool add_hash_footer --partition_name recovery --partition_size 67108864 --algorithm NONE
    --hash_algorithm sha256 --salt <sha256(body)>`; flashed `recovery` in Android bootloader and booted
    iOS with `adb reboot recovery`.
  - Verified on bt39: `_os_feature_enabled_impl("WiFiManager","LinkUpEventAfter4way")=0` at boot
    (override persists across the reboot/flash), fresh boot + Settings Wi-Fi join of ASUS shows the
    black 3-bar Wi-Fi status-bar icon, and Firefox launches/stays running (spawns WebKit WebContent),
    shows its home page with top sites, and loads `https://baidu.com` fully (logo/search/footer
    rendered; screenshots `/private/tmp/fx_baidu2.png`, `/private/tmp/firefox_bt39_9.png`). Tapping the
    Google top site gives an SSL error because google.com is blocked on this network (expected).
  - Firefox onboarding: first-run Terms of Use card works (accepting sets
    `profile.termsOfUseAccepted=true` in `group.org.mozilla.ios.Firefox.plist`), then the OnboardingKit
    card is a blank red screen with only Skip (Skip taps didn't register; log shows Nimbus "didn't get
    to create, because of a nil dbPath"). Worked around with
    `sweetprefs mobile group.org.mozilla.ios.Firefox profile.IntroViewControllerSeen int 1`; after
    killing/relaunching Firefox it goes straight to the browser. Firefox prefs live in
    `/private/var/mobile/Library/Preferences/org.mozilla.ios.Firefox.plist` and
    `group.org.mozilla.ios.Firefox.plist`.
  - Phone state: bt39 running, Wi-Fi ASUS 192.168.1.43, Firefox open on baidu.com, `/Applications/Firefox.app`
    installed (394 MB; 411 MB free on rootfs), screen unlocked; SSH unaffected. On-device helper
    `/private/var/tmp/sweettype` (IOHID keyboard injection) exists but HID keyboard events didn't type;
    used `sweettouch` taps on the on-screen keyboard instead.
- Remaining known open: actual speaker sound (WCD9340/LPASS ADSP audio driver), FairPlay/AMS (full
  OneiOS FairPlayIOKit + SAPD Mescal port).

## Addendum — 2026-12-26 evening: bt44–bt46 real speaker output works (HAL routing + host clock + RT quantum)

- **VirtualAudio speaker routing root cause (user space).**
  - `DeviceFactory_Aspen.cpp` selects `Device_Speaker_Aspen` vs `Device_Thunderbolt_Aspen` by
    matching the HAL device **UID CFString** (read via `kAudioDevicePropertyDeviceUID`) against the
    built-in class list (`Speaker`, `Receiver`, `Mic`, ...). With `SW_DEVICE_UID="SweetAudioSpeakerUID"`
    our device fell through to the transport switch (`thun`) → `Device_Thunderbolt_Aspen`, which
    creates `ptbo`/`ptbi`; D22 routing has no supported route for those (`RoutingManager.cpp:3654`).
  - Fixed in `tools/raphael/audio/SweetAudio.c`: `SW_DEVICE_UID` is now `"Speaker"` (display/model
    name remains `"Redmi K20 Pro Speaker"`; core export is unchanged). VirtualAudio then creates
    `Device_Speaker_Aspen` with `pspk`/`pmbi` ports; route `pap -> pspk` (aggregate device +
    `d32_speaker_general` DSP chain) activates successfully.
  - `ProductIDOverride=24` at `/private/var/mobile/Library/Preferences/com.apple.audio.virtualaudio.plist`
    stays required because MobileGestalt reports iPhone10,3 (product ID 16 is unknown in
    `RoutingSettingsFactory_Aspen`); repo copy: `tools/raphael/audio/com.apple.audio.virtualaudio.plist`.
  - Original Apple-signed `VirtualAudio.plugin` restored to `/Library/Audio/Plug-Ins/HAL/VirtualAudio.plugin`
    (all earlier VirtualAudio binary hacks are obsolete). SweetAudio driver installed at
    `/Library/Audio/Plug-Ins/HAL/SweetAudio.driver`; D22 tunings (`/Library/Audio/Tunings/D22`) are
    absent, so `AUSpeakerProtectionV3` still warns about a missing plist/20 dB attenuation, but the
    route and speaker output work.
- **Kernel bt44/bt45 host clock ioctl.**
  - bt44 added `SWEET_IOCTL_SET_HOST_CLOCK 0x80085301` in `bsd/dev/sweet_audio.c` (rewrites
    CoreAudio's shared-cache 24 MHz host-clock constant to 19.2 MHz via `pmap_find_phys` + kernel
    mapping) and `sys_work_interval.c` ops 6/7/8 no-op success.
  - bt44 bug: XNU `ioctl()` had already copied the 8-byte IOC_IN argument into a kernel buffer; the
    driver did `copyin(data, ...)` on that kernel pointer and returned `EFAULT` (`ioctl=-1 errno=14`).
    bt45 changed it to read `*(uint64_t *)data` directly. Verified: plugin logs
    `host clock: addr=... ioctl=0 ... before=24000000 after=19200000`; serial kernel log shows
    `SWEET AUDIO: host clock 0x... 0x4176e36000000000 -> 0x41724f8000000000 (hz=19200000)`.
- **bt46 RT max-quantum fix (fixes `AudioQueueStart -66681` after HAL IO buffer becomes 4096).**
  - On bt44/bt45, once a client set the HAL IO buffer frame size to 4096 (happens right after boot
    sound), `AudioQueueStart` returned `-66681` (`kAudioQueueErr_CannotStart`). CoreAudio logs:
    `Thread_Utilities.cpp:90 Throwing Exception ... thread_policy_set failed ... Cycle Size: 1638400
    Thread Parameters: 1638400 1200000 1638400 1`, then `HALS_IOThread.mm:313 ... Failed to change
    thread to realtime priority`, then `AQMEIO.cpp:201 timed out after 3.000s`.
  - Root cause: kernel `mach_timebase_info` is 625/12 (19.2 MHz), so 50 ms `max_rt_quantum` is only
    960,000 ticks; AMCP requests computation=1,200,000 ticks (its 50 ms budget at 24 MHz), and
    `thread_policy_set(THREAD_TIME_CONSTRAINT_POLICY)` returns `KERN_INVALID_ARGUMENT` (`tpstest`:
    computation 1,200,000 -> error 4; 960,000 -> 0).
  - Fixed in `osfmk/kern/sched_prim.c`: raise max rt computation 50 ms → 75 ms (1,440,000 ticks at
    19.2 MHz; patch `0323`). bt44/45/46 patch series added in `xnu/patches-11215/`:
    `0321-sweet-audio-host-clock.patch`, `0322-sweet-work-interval-audio-ops.patch`,
    `0323-sweet-rt-max-quantum-audio.patch`.
  - Artifacts: bt44 kernel `06db629b...9d40e3689`, `rec-ios18-bt44.img` `d113fcc...5ea2e95d0`;
    bt45 kernel `d66c6d61...a813f763`, `rec-ios18-bt45.img` `09f429ae...df577c59`; bt46 kernel
    `out/kernel.development.sweet.iosonly-bt46` (20,269,552 B, sha256
    `0e0202b5f76741dea72b12bd7d59c873230570355653d2d562b39e6184b1de7e`) and
    `out/rec-ios18-bt46.img` (67,108,864 B, sha256
    `d8fd571e10d13ad46a414bbc81d7f2f14f798e05fff6d96c6779560a0aa8d752`, body id
    `72c5e8e6266a0df7`, header name `IOSBT46`).
- **Verified on bt46 (fresh boot, after flashing recovery via fastboot).**
  - `routeinfo`: `active err=none sr=48000 outCh=2`, `OUT portType=Speaker name=扬声器 uid=Speaker`,
    `outputs=1`; VirtualAudio creates `Device_Speaker_Aspen` ports `pspk`/`pspr`/`pstp` and activates
    `pap -> pspk`.
  - `sweetsound2` (AVAudioSession/AudioQueue) returns `AudioQueueStart st=0` both immediately after
    boot and again after boot sound / 4096-frame IO buffer; HAL log shows `StartIO client=97`,
    `WriteMix ... frames=1024/4096 write=4096`, `StopIO`; serial log shows
    `SWEET AUDIO: stop frames=... starts=4 stops=4`.
  - Real application: `/Applications/SweetAudioTest.app` (`sweetopen com.sweet.audiotest`) reports
    `route=[扬声器(Speaker)] sr=48000 outCh=2 plays=... fails=0`; ran ~4.3 min of 1 kHz tone, plugin
    `WriteMix #11998`, kernel `SWEET AUDIO: stop frames=12298431 zero=12000 starts=4 stops=4`, and
    the user confirmed the real Redmi K20 Pro speaker clearly outputs the tone.
- **State / cleanup notes.**
  - Device is on bt46; SweetAudioTest was stopped; screen at home.
  - Temporary CoreAudio debug logging preference moved aside:
    `/Library/Preferences/Logging/Subsystems/com.apple.coreaudio.plist` →
    `/private/var/tmp/com.apple.coreaudio.plist.debug.bak` (re-enable only for log debugging).
  - `ProductIDOverride=24` is kept at `/private/var/mobile/Library/Preferences/com.apple.audio.virtualaudio.plist`
    (required; repo copy at `tools/raphael/audio/com.apple.audio.virtualaudio.plist`).
  - System HAL plugins remain moved from `/System/Library/Audio/Plug-Ins/HAL` to
    `/private/var/tmp/HAL.plugins.disabled` (only `BTAudioHALPlugin.driver` remains in the system dir);
    not restored/re-verified yet. Original VirtualAudio backup is `/private/var/tmp/VirtualAudio.plugin.orig`.
  - Known open issue: on each fresh boot audiomxd is killed once by the RunningBoard watchdog
    (`RPCTimeout ... com.apple.coremedia.routediscoverer.xpc Opcode '.set' DiscoveryMode`, stackshots
    `stacks+audiomxd-*.ips` in `/private/var/mobile/Library/CrashReporter`), then launchd restarts it
    and audio works; root cause not yet fixed.
- Remaining known open: FairPlay/AMS as before.
