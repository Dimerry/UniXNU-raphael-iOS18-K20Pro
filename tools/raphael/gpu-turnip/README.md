# Turnip + metal2vulkan + SweetMetal2 for raphael (Adreno 640, iOS 18.7.8 / 22H352)

This directory holds the userspace/kernel glue that replaces Chlorophyll with:

```
Metal.framework
  -> /System/Library/Extensions/SweetMetal2.bundle (SweetMTL2Device -> NativeBridgeMetalDevice)
       -> libnative_metal_bridge.a (metal2vulkan runtime + AIR->SPIR-V frontend)
            -> libvulkan_freedreno.dylib (Mesa Turnip, VK_ICD)
                 -> SweetAdreno630 / SweetAdrenoUserClient (kernel, xnu/gpu-abi/sweet_adreno_abi.h)
                      -> Adreno 640 (a630) GPU
```

The kernel side is two patches in `xnu/patches-11215/`:

- `0331-sweet-gpu-import-va.patch` adds `SWEET_GPU_SEL_IMPORT_VA` (`0x74`), pinning a caller's 16 KiB-aligned VA range with
  `IOMemoryDescriptor::withAddressRange()` (fallback `kIODirectionOut` -> read-only) as a BO and mapping it into the shared GPU
  page table.  Turnip's `BoImport` uses this for Metal host-imported / IOSurface-backed memory; the BO gets the kernel-assigned
  IOVA because `has_set_iova=false`.
- `0332-sweet-metal2-plugin.patch` makes boot-arg `sweetmtl=2` publish `MetalPluginName = SweetMetal2`,
  `MetalPluginClassName = SweetMTL2Device`, `IOGLBundleName = SweetMetal2` on `IOAcceleratorES` (Chlorophyll's
  `chlorophyll=1` branch is kept).  Without `sweetmtl=2` Metal still sees no device and the old path works unchanged.
- `0333-sweet-surface-webcontent-10bit.patch` (from ios-flame `0104`/`0123`/`0124`) sums planar surface geometry and
  remaps 10-bit WebContent surfaces to BGRA; `sweetsurf10=0/2` controls it.  Verified on the phone: Safari renders full pages with the CA preferences below.
- `0334-sweet-gpu-ddr-noc-vote.patch` (from ios-flame `0102`/`0120`/`0122`) adds a generic RPMh `sweet_rpmh_write()`
  and votes BCM `MC0`/`SH0` at GPU bring-up; `sweetddr=0` disables it.  Verified on the phone (works with `sweetgpuubwc=1`).

## Layout

| Path | Source |
| --- | --- |
| `mesa/tu_knl_darwin.cc` | Turnip `src/freedreno/vulkan/tu_knl_darwin.cc`: replaces the NativeAdreno KMD calls with the existing SweetAdreno630 IOKit ABI (`sweet_adreno_abi.h`). |
| `mesa/patches/` | UniXNU Mesa patches (8) + ios-flame Turnip patch (`0100-sweet-fetch-gmem-min-draws.patch`) applied before `tu_knl_darwin.cc` is dropped in. |
| `metal2/SweetMetal2.mm` | Metal plugin principal class `SweetMTL2Device`; adds process allow-listing, limits table fill, sandbox log fallback, etc. |
| `metal2/NativeBridgeMetalFrontend.mm` | Metal API frontend over the bridge; adds `setResponsibleTaskIDs:count:` (QuartzCore iOS 18), `getGPUPriority`/`getBackgroundGPUPriority` (WidgetRenderer), public Metal protocol conformance for the NB object classes (removes `vertexFunction is not a MTLFunction` NSLogs), no-op `makeAliasable` for resources, and `setDepthClipMode:` (clip default; clamp logged). |
| `metal2/bridge-patches/` | Patches to metal2vulkan from ios-flame `phone/metal2/bridge/patches/` (semantics fixes + 8 MiB block pool + padded writer aliasing). |
| `metal2/Info.plist` | Bundle plist (`NSPrincipalClass = SweetMTL2Device`). |
| `air/runtime_examples.air` | Tiny AIR fixture used only for `NMB_FIXTURE_AIR` when compiling the bridge (selftest/m2vtest, not the runtime path). |
| `ios18.cross` | Meson cross file used for the arm64 iOS Turnip build. |
| `patch-iconservicesagent.sh` | Adds `SweetAdrenoUserClient` to iconservicesagent's `com.apple.security.iokit-user-client-class` allow-list and re-signs it. |
| `install-device.sh` | Pushes a built `SweetMetal2.bundle` and state markers/assets to a running raphael over SSH. |

## Upstream code used

- Mesa `85fda3b3` (`src/freedreno/vulkan/tu_knl_darwin.cc` and the sparse tree on which all patches were applied).
- metal2vulkan `720ef1ce` (unmodified after the 8 patches in `metal2/bridge-patches/`).
- UniXNU `b6ae99c1` (`patches/mesa/`).
- ios-flame `745c4341` (`phone/metal2/`, `phone/turnip/patches/0100-sweet-fetch-gmem-min-draws.patch`); the
  andromeda `phone/metal2/patches/0001-andromeda-device-limits.patch` change (`sm2_fill_limits`) is folded into `SweetMetal2.mm`.

## Build

### 1. Turnip (`libvulkan_freedreno.dylib`)

On Mesa `85fda3b3`:

```sh
git -C mesa apply /path/to/tools/raphael/gpu-turnip/mesa/patches/*.patch
cp xnu/gpu-abi/sweet_adreno_abi.h <ios-flame-src>/phone/turnip/sweet_adreno_abi.h
cp tools/raphael/gpu-turnip/mesa/tu_knl_darwin.cc mesa/src/freedreno/vulkan/tu_knl_darwin.cc

PATH="<meson+python; bison; ninja; glslangValidator; llvm-as wrapper>:$PATH" \
/private/tmp/raphael-gpu-work/tools/venv313/bin/meson setup build-turnip-ios mesa \
  --cross-file tools/raphael/gpu-turnip/ios18.cross \
  -Dgallium-drivers= -Dvulkan-drivers=freedreno -Dfreedreno-kmds=darwin \
  -Dtu-darwin-abi-dir=<ios-flame-src>/phone/turnip \
  -Dplatforms=macos -Dglx=disabled -Degl=disabled -Dgbm=disabled -Dopengl=false \
  -Dgles1=disabled -Dgles2=disabled -Dllvm=disabled -Dshared-glapi=disabled \
  -Dxmlconfig=disabled -Dshader-cache=disabled -Dtools= -Dbuild-tests=false \
  -Dvideo-codecs= -Dvulkan-layers= -Dlibunwind=disabled -Dlmsensors=disabled \
  -Dvalgrind=disabled -Dexpat=disabled -Dzstd=disabled -Dbuildtype=release \
  -Db_ndebug=true -Dwrap_mode=nodownload
ninja -C build-turnip-ios src/freedreno/vulkan/libvulkan_freedreno.dylib
```

`ios18.cross` currently points at Xcode's iPhoneOS 27.3 SDK and `-target arm64-apple-ios18.0`; update those paths if the
toolchain moves. The `llvm-as` wrapper used at build time invokes Xcode clang's
`-cc1 -emit-llvm-bc -triple=arm64-apple-ios18.0` for the Mesa shader-pack build.

### 2. metal2vulkan + bridge + SweetMetal2.bundle

```sh
git -C metal2vulkan apply /path/to/tools/raphael/gpu-turnip/metal2/bridge-patches/*.patch
```

Create a small staticlib crate (for example beside the ios-flame checkout) whose `lib.path` is
`<ios-flame-src>/phone/metal2/bridge/NativeMetalBridge.rs`, with dependencies `metal2vulkan` (features `["ash"]`) and
`metal2vulkan-runtime` pointing at the patched metal2vulkan checkout, plus `libc` and `sha2` with `asm`:

```toml
[package]
name = "native-metal-bridge"
version = "0.1.0"
edition = "2024"
rust-version = "1.98"
[workspace]
[lib]
crate-type = ["staticlib"]
path = "/abs/path/to/ios-flame/phone/metal2/bridge/NativeMetalBridge.rs"
[dependencies]
metal2vulkan = { path = "/abs/path/to/metal2vulkan/crates/metal2vulkan", features = ["ash"] }
metal2vulkan-runtime = { path = "/abs/path/to/metal2vulkan/crates/metal2vulkan-runtime" }
libc = "0.2"
sha2 = { version = "0.10", features = ["asm"] }
[profile.release]
panic = "unwind"
debug = 1
opt-level = 3
lto = "fat"          # ~5-10% lower CPU overhead in the runtime; build ~5 min, bundle 20 MB -> 15 MB
codegen-units = 1
```

Build with Rust 1.98.0 (`rustup target add aarch64-apple-ios`; `rsproxy` mirror was used offline):

```sh
NMB_FIXTURE_AIR=$PWD/tools/raphael/gpu-turnip/air/runtime_examples.air \
  cargo build --release --target aarch64-apple-ios
```

Then link the bundle against our `SweetMetal2.mm` and `NativeBridgeMetalFrontend.mm` (headers from the ios-flame
`phone/metal2` tree) and the staticlib:

```sh
SDK=$(xcrun --sdk iphoneos --show-sdk-path)
cp tools/raphael/gpu-turnip/metal2/{SweetMetal2.mm,NativeBridgeMetalFrontend.mm,Info.plist} <bundle-build>/
xcrun --sdk iphoneos clang++ -target arm64-apple-ios18.0 -isysroot "$SDK" \
  -x objective-c++ -std=c++17 -fobjc-arc -O2 -g -Wall -Wno-deprecated-declarations -Wno-unused-function \
  -I<ios-flame-src>/phone/metal2 -bundle -o SweetMetal2.bundle/SweetMetal2 \
  <bundle-build>/SweetMetal2.mm <bundle-build>/NativeBridgeMetalFrontend.mm -x none \
  <bridge-build>/aarch64-apple-ios/release/libnative_metal_bridge.a \
  -Wl,-dead_strip -lc++ -framework Foundation -framework Metal -framework IOSurface -framework IOKit -framework CoreFoundation
strip -x SweetMetal2.bundle/SweetMetal2
cp <ios-flame-src>/phone/turnip/.../libvulkan_freedreno.dylib SweetMetal2.bundle/libvulkan_freedreno.dylib
codesign -f -s - SweetMetal2.bundle/libvulkan_freedreno.dylib
codesign -f -s - SweetMetal2.bundle
```

(Do not leave a `.dSYM` directory inside the bundle; it is not needed on device.)

### 3. Kernel

Rebuild with `tools/xnu-local-build.sh --remake -j8` after ensuring `0331`/`0332` are in the tree; pack the kernel with
`tools/raphael/mkboot-raphael.sh` and add `sweetmtl=2` to the boot args (or to the `unixnu.toml` `args` line), then make a
recovery image with `tools/raphael/make-recovery-image.py` for flashing to `recovery`.

## Device install / state

On device (SSH root `192.168.7.2`, key `research/keys/raphael_ios_ed25519`):

- `SweetMetal2.bundle` -> `/System/Library/Extensions/SweetMetal2.bundle` (root:wheel, binaries 0755).
- `/var/local/mtl2-bb-allow` must exist for `backboardd` (it is intentionally gated so a missing marker leaves stock/CPU
  rendering instead of a half-initialised compositor).
- `/var/local/mtl2-clients` lists additional processes; built-ins in `SweetMetal2.mm` are `iconservicesagent`,
  `Preferences`, `Settings`, `SpringBoard`.  Only `WidgetRenderer_Default` is listed.  Tokens support `*` (all) and
  `-NAME` (exclude); put exclusions in the same file, e.g. `* -chronod`.  `SweetMetal2.mm` also has a hard contract
  denylist that always denies `com.apple.WebKit.GPU`, `com.apple.WebKit.WebContent`, `chronod` and `AegirPoster`
  even if the file contains `*` or the bundle contains `mtl2-all`: WebKit's GPU process with a Metal device makes
  Safari pages white, WebContent must stay on the CPU/10-bit-surface path, chronod's CPU widget path is the
  working one, and AegirPoster aborts in NanoUniverse.  A file named `mtl2-all` inside the bundle enables every
  other process for debugging; remove it afterwards.
- CA preferences: `set-ca-prefs.py` (called by `install-device.sh`) sets `CAEnableDeepFramebuffer`,
  `CAEnableFramebufferCompression` and `CAEnableIOSurfaceCompression` to false in the any-user global domain, the
  global domain of mobile and root, and `com.apple.backboardd` for both users.  Without them backboardd picks the
  `b3a8` deep framebuffer and Core Animation draws nothing.  Reboot after installing.
- `/var/local/mtl2.log` (0666) is the log; sandboxed processes fall back to `$HOME/Library/Caches/mtl2.log` or
  `/private/var/empty/Library/Caches/mtl2.log`.
- `iconservicesagent`: the stock binary in `/System/Library/CoreServices/iconservicesagent` is patched by
  `patch-iconservicesagent.sh` so its sandbox allows opening `SweetAdrenoUserClient`; the stock original stays at
  `/var/root/bgmtl-backup/iconservicesagent`.  Install the patched binary with an **atomic `mv`** (never `cat >` over a
  running executable).  Clear `/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.lsd.iconscache/Library/Caches/com.apple.IconsCache/*`
  once so previously blank icon cache entries are re-rendered through SweetMetal2.  `iconservicesagent` then logs
  `device Turnip Adreno (TM) 640` and renders Settings row icons through CoreImage.
- `install-device.sh BUNDLE_DIR [--reset-icons]` does the bundle/copy/markers/CA-prefs/iconservicesagent steps.

## Fallback / disable

- Remove `/var/local/mtl2-bb-allow` (or restore `/private/var/tmp/bgmtl-bb.arm` + the persistent
  `/private/var/mobile/Library/Preferences/bgmtl-bb.arm` and restart `backboardd`) to return to the Chlorophyll/CPU
  compositor path.
- Boot without `sweetmtl=2` and with `chlorophyll=1` to use Chlorophyll as before; the kernel patch leaves the old branch.
