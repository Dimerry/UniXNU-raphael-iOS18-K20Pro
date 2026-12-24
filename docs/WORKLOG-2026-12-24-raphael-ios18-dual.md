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
