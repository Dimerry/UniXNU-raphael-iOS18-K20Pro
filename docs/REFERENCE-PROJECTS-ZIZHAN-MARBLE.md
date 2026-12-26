# 参考项目研读：UniXNU-zizhan / UniXNU-marble-ios18

日期：2026-12-26  
对照目标：本仓 `raphael`（Redmi K20 Pro 至尊版，SM8150，iOS 18.7.8 / 22H352，xnu-11215.81.4）

参考仓库：

- `qiumochen/UniXNU-zizhan`（main，2026-12-22 左右；小米 MIX Fold 2 / SM8475；iPadOS 18.7.10 / 22H374）
- `sing0626/UniXNU-marble-ios18`（分支 `port/ios18.7.11-marble`；红米 Note 12 Turbo / POCO F5 / SM7475；iOS 18.7.11 / 22H384）

> 说明：两份参考的系统版本与本机同为 Darwin 24（18.7.x），用户态 ABI 和 ObjC 接口相近，但 SoC 外设、GPU、Wi-Fi/蓝牙、基带和面板不同。下面按“可直接移植 / 可借设计 / 只可参考”分级。

---

## 0. 最值得先做的几项

| 优先级 | 项 | 来源 | 对应本仓缺口 | 预计工作量 |
| --- | --- | --- | --- | --- |
| P0 | `owner-dataprotect=1` 内核模拟 data-protection class | marble `patches/xnu-11417/sheng-owner-dataprotect.patch`（zizhan 文档也确认 sheng 用同一开关修壁纸） | HFS+ root 无 `MNT_CPROTECT`，PosterBoard/依赖 `NSFileProtection` 的 App 拿不到 class D；本仓仅靠 `sweetfp.dylib` 单独修 PosterBoard | 小；补丁约 100 行，加 boot-arg |
| P0 | `fractional-mhz-microtime.patch` | marble `patches/xnu-11417/fractional-mhz-microtime.patch` | 本机同样是 19.2 MHz 定时器；本仓 `rtclock.c` 仍是 `abstime / rtclock_usec_divisor`，每秒末尾微秒计数会多走约 10.5 ms 再回零，`microuptime()` 可能回跳 | 极小；4 行数学修正 |
| P0 | IOSurface 1D 宽表面限制 | zizhan `patches/xnu-ipados18/0057-zizhan-minisurf-1d-width.patch` | 本仓 `SweetSurface.cpp` 仍是 `width/height <= 16384`；Spotlight / 某些图标或大 1D 表面可能被拒 | 小；给 `height==1` 放宽到 16 MiB |
| P1 | iOS 上的 `IOSurfaceSharedEvent` | zizhan `patches/xnu-ipados18/0054-zizhan-iosurface-shared-event.patch`；本仓已有 `0298-sweet-macos-iosurfaceroot-sharedevent.patch` 但默认被当作 macOS 补丁跳过 | 跨进程 Metal 同步（Maps、Photos、游戏/第三方 Metal App）缺 create/lookup/addListener/wait/signal；本仓 0298 已实现大半但混有 macOS 代码 | 中；从 0298 抽取或参考 0054 合入 `SweetSurface.cpp` |
| P1 | 第三方 App 安装与免签运行 | marble `scripts/appsync/` + `patches/xnu-11417/appsync-user-trust.patch`；zizhan `userland/installer/ZizhanInstaller.m` + `userland/zizhan-ipa-install18.h` + `ui_compat18.c` 的 `installd stype=1` | 本仓目前靠 `sweetuicache` 手动注册源码构建的 App；无通用 IPA 安装器，root 也只剩约 411 MiB | 中到大；先接 userspace 签名/安装器，再处理内核信任 |
| P1 | 用户态兼容层（Keychain / AppGroup / Photos / Metal 属性） | zizhan `userland/zizhan-keychain18.h`、`ui_compat18.c`、`zizhan-photos-mtl-limits18.h`、`zizhan-cb-cm-guard18.h` 等 | 第三方 App 登录、沙盒、Photos/Maps、Metal 能力查询、系统设置细节；本仓尚未有通用兼容注入库 | 中；按需抽取 hook，配一个通用注入机制（参考 zizhan 0047 的 `exec_inject`） |
| P1 | 音频 HAL 加固 | zizhan `userland/ZizhanAudioWakeSync.h`、`ZizhanAudioPlugIn.c`；marble `hal/MarbleAudioIOERecovery.inc` | 本仓 SweetAudio 已能出声，但仍有 audiomxd 启动期被 RunningBoard watchdog 杀一次、锁屏/多会话路由稳定性待验；缺深睡唤醒首帧同步 | 中；先移植 HAL 的 vdef/fsiz/水位同步逻辑 |
| P2 | 图标/设置图标缺失线索 | zizhan 文档 `docs/research/2026-11-02-sibling-gpu-update.md`；marble `patches/xnu-11417/metal-cache-access.patch` | iconservicesagent 3 s 空闲清管线 + Metal 着色器磁盘缓存目录 `/var/empty/Library/Caches`（属主 `_iconservices`）；本仓无此目录/缓存修复 | 先验证目录与日志，成本低 |
| P2 | 传感器 / 相机用户态框架 | zizhan `0038-zizhan-sensors-device.patch`、`zizhan-hid-gyro-mag.h`、`zizhan-cllocation18.h`、`zizhan-sw-avmux18.h` | 本仓传感器/相机未工作；硬件驱动不可直接用，但 HID 桥、离线定位和软件 MJPEG+LPCM 封装可复用 | 大；等主链路稳定后再做 |

---

## 1. 立刻可评估的两个小补丁

### 1.1 `owner-dataprotect`（壁纸 + 其他依赖 data protection 的 App）

marble 补丁：`patches/xnu-11417/sheng-owner-dataprotect.patch`

- 在 `bsd/vfs/kpi_vfs.c` 的 `vfs_getattr`/`vfs_setattr` 中，对“可写且无 `MNT_CPROTECT` 的卷”：
  - `getattr`：优先读 xattr `com.unixnu.dataprotect-class`，没有则返回 class D（4）；
  - `setattr`：把调用者设置的 class 写入该 xattr，并从底层文件系统的 setattr 请求中清掉，避免被 HFS+/APFS 丢弃。
- 本仓现状：
  - `0026-sweet-builtin-hfs.patch` 明确在 HFS+ 中 `#undef CONFIG_PROTECT`；
  - `tools/renegade/root_tweaks18.py` 的 `posterboard()` 通过给 `PosterBoard.app/PosterBoard` 追加 `sweetfp.dylib` 的 `LC_LOAD_DYLIB` 来模拟 `NSURLFileProtectionKey`（且 `tools/sweetnet/sweetfp.m` 不在本仓，构建时容易缺件）；
  - 因此内核级实现更干净，并且不止修 PosterBoard。
- 注意：本仓 README 说“帧丢弃相关改动后壁纸可能黑屏”，所以它不一定解决当前所有黑屏；但 `owner-dataprotect` 仍是低风险、可单独 A/B 的开关，建议加 boot-arg `owner-dataprotect=1`，与现有 `sweetfp` 对照。
- HFS+ 已包含 `hfs_xattr.c`，补丁的 `vn_getxattr`/`vn_setxattr` 路径应可用；上机先看 `PosterBoard` 是否不再报 “Failed to migrate to Version 61 from 59/no wallpaper store”。

### 1.2 `fractional-mhz-microtime`

marble 补丁：`patches/xnu-11417/fractional-mhz-microtime.patch`

```c
- *microsecs = (uint32_t)(abstime / rtclock_usec_divisor);
+ *microsecs = (uint32_t)(abstime * USEC_PER_SEC / rtclock_sec_divisor);
```

- 本仓 `research/xnu-local/dxb/xnu/osfmk/arm/rtclock.c:471` 仍是旧写法；
- 19.2 MHz 时 `rtclock_usec_divisor = 19`（整除截断），每秒内微秒计数按 19 而不是 19.2 计算，秒末会约多走到 1,010,526 µs，下一秒开始回跳约 10.5 ms；
- 可能影响 `microuptime()`、超时/调度、音频时钟及深睡计时；补丁极小，建议无脑合入。
- marble 还带 `native-rtc.patch`（PMIC RTC 读写），本仓已有自己的 RTC 补丁（`0245-beryllium-rtc-wall-clock.patch` 等），不需要照搬。

---

## 2. IOSurface / Metal 兼容

### 2.1 1D 大宽度

zizhan `0057-zizhan-minisurf-1d-width.patch`：

- 本仓 `SweetSurface.cpp` 有 `#define SWEET_SURFACE_MAX_DIM 16384`，`surfaceCreate` 对 width/height 都卡 16384；
- zizhan 允许 `height == 1 && elementHeight == 1` 时 `width <= 16 MiB`（并补了 plane 的同样规则和最小行字节数检查，防止越界分配）；
- 对应本仓 `SmartSurface`/`SweetSurface` 的 `surfaceCreate` 与 plane 校验，可直接移植；
- 避免 Spotlight/图标服务/截图类大 1D 表面被拒后崩溃或空白。

### 2.2 `IOSurfaceSharedEvent` 在 iOS 构建中被跳过

- 本仓 `xnu/patches-11215/0298-sweet-macos-iosurfaceroot-sharedevent.patch` 实现了：
  - methods 36/38/39/40/41 (`createSharedEvent` / `lookupSharedEvent` / `notify` / `addListener` / `removeListener`)
  - traps 6/7 (`waitUntilSignaledValue` / `setSignaledValue`)
  - `SweetSharedEvent` / listener / waiter 对象
- 但 `tools/xnu-local-build.sh` 的 `DEFAULT_XNU_SKIP_PATCHES` 把 0295–0303 作为 macOS-desktop 路径默认跳过。iOS 构建因此**没有**跨进程 IOSurfaceSharedEvent。
- zizhan 为 iPadOS 18.7.10 单独写了 `0054`（基于 `MiniIOSurface.cpp`，include Mach send right、共享 signaledValue 页、`IOSurfaceSharedEventRight`、listener/waiter 和 ownership tag），并在实机上修过原生 Maps/Photos 等 `IOSurfaceSharedEventAddEventListener failed`。
- 本仓做法：从 0298 中只抽取 `SweetSurface.cpp` 的 shared-event 部分合入 iOS（不要带 `SweetIOFramebuffer` 的 macOS console 改动），或按 0054 逻辑在 `SweetSurface.cpp` 实现同样四个 method + 两个 trap；加 boot-arg 默认开启便于回退。
- 预期收益：第三方 App / 系统 App 的 Metal 跨进程同步、`MPSKernel`/游戏/地图类不再因 shared event 缺失直接失败。

### 2.3 其他 IOSurface / Sandbox 项

- zizhan `0055-zizhan-3p-container-ipc-guard-policy.patch`：第三方容器按 3P `PINNED_SOFT` 处理 IPC/EXC_GUARD 策略，解决微信等 App 的 `kGUARD_EXC_MOD_REFS` 强杀；
- zizhan `0040-zizhan-minisandbox-extension-issue.patch`：`com.apple.security.exception`/AppGroup 沙盒扩展问题；
- 这两项与本仓已有的 `0116-sweet-sandbox-extensions`、`0319-sweet-amfi-dyld-policy-arm64` 是不同层面；若要跑大量第三方 App，建议对照查看是否仍会遇到对应错误；
- zizhan `zizhan-ios18` 还有 `0057`、`0054` 等补丁都带默认开关，便于 A/B。

---

## 3. 第三方 App：安装、签名与兼容层

这是两个参考项目投入最多、对本仓提升最直接的一块。

### 3.1 两条路线

**路线 A：zizhan 的用户态 IPA 安装器 + `installd` hook**

- `userland/installer/ZizhanInstaller.m`（2542 行）：
  - 设备内 HTTP `:8088` 流式上传（256 KiB 恒定缓冲，大 IPA 不爆内存）；
  - 流式 Zip 解包、Mach-O 检查、**4 KiB 页 Ad-hoc 重签**；
  - 保留 **XML + DER 双 entitlements**（slot 5 / slot 7），修复 `CKException: containerIdentifier can not be nil`；
  - 递归处理 `.framework` / `.appex`，把 `cd_ident` 对齐 `CFBundleIdentifier`；
  - 覆盖升级保留 Data，支持未安装/卸载/列表；
  - 配合 `userland/zizhan-ipa-install18.h` 的纯 C Mach-O parser / 4K 签名器（可主机构建测试）。
- `userland/ui_compat18.c:2946` 附近 hook `installd` 的 `MISValidationInfo`：写入 `kMISValidationInfoSignerType = 1 (AdHoc)`，绕过 “local key / app-management-domain” 拒绝；
- 任何需要无签名 IPA 启动的 `/System/Library` 注入（`zizhan-inject18.h`、XNU `0047`）都通过内核 `sysctl_exec_inject` 的列表注入 `/pong/libpong-ui18.dylib`，可按进程名过滤并带热开关（`zizhan_webkit_gpu_inject=0` 等）；
- 验证：实机 130/130 IPA 安装、118/130 渲染通过（含第三方中文 App）。

**路线 B：marble 的 AppSync 适配器**

- `scripts/appsync/AppSync.m` + `Signing.m` + `ldid-adhoc.patch` + `build.py`；
- 思路：
  - 修改系统里 `installd` / `MobileInstallationHelperService` 的 `MICodeSigningVerifier`，对所有位于 `/private/var`、`/var` 下的用户 bundle 允许 ad-hoc、关闭预置 trust cache 与在线认证、跳过 profile ID 校验；
  - 验签失败时调用内嵌 `ldid`（Procursus ldid 改造为库）递归重签，保留 XML/DER entitlements；
  - hook `SpringBoard` 的 `FBSSignatureValidationService trustStateForApplication:` 对用户 bundle 返回 trusted(8)；
  - 内核 `appsync-user-trust.patch` 在 `ubc_cs_blob_add` 把通过校验的用户 App CDHash 动态加入本次启动的 trust cache，并在 `kern_exec.c` 把这类 App 从 platform binary 降回普通第三方进程（否则 launch constraint 会杀）；
  - `unixnu-appinst` 用户态工具提供安装入口。
- 注意：该方案 pin 了 22H384 的 `installd`、helper、SpringBoard 二进制哈希（`profiles/appsync-22H384.json`），需要按本仓 22H352 root 重新提取二进制并适配 `deploy_target`（arm64e/arm64 按本仓 pacstrip 用户态实际架构调整）；内核还需要本仓具备对应 runtime trust cache 接口（当前 `0035`/`0319` 只覆盖部分 AMFI 策略，需要核对是否能复用 `unixnu-sheng` 的 trust cache 代码）。
- 优点：安装入口统一、可与系统分享/打开 IPA 集成；缺点：二进制定位和签名链更复杂。

**建议顺序**：先用 zizhan 的 userspace installer + `installd` hook（不依赖新内核 trust cache，本仓 HFS root 可直接写 `/usr/lib`），跑通 1–2 个自编译/开源 IPA；若后续需要系统级任意 IPA 安装，再评估 marble AppSync + 内核动态信任。

### 3.2 通用注入机制

- 本仓目前 `0314-sweet-helper-inject.patch` 只在 `kern_exec.c` 里硬编码给 `fairplayd.H2`/`MobileSafari` 注入 `DYLD_INSERT_LIBRARIES`；
- zizhan `0047-zizhan-app-inject-and-cam-sysctl.patch` 做了更通用的 `kern.exec_inject` / `sysctl_exec_inject` 字符串列表（库路径 + 进程名列表），并带按进程匹配、排除列表、boot-arg 热关闭；
- 可以先把 0314 泛化为“配置列表 + 进程名匹配”，这样 Keychain/AppSync/UI 兼容库都不用为每个进程改内核重启，也方便上机回退。

### 3.3 值得抽取的兼容 hook（zizhan `ui_compat18.c` 8524 行）

按收益排序：

1. **Keychain 回退**（`userland/zizhan-keychain18.h`，1155 行）：
   - 无硬件 keybag / 无 `NSFileProtection` 时，`SecItem*` 查询会失败或返回空；它用 plist/文件回退实现 `SecItemAdd/CopyMatching/Update/Delete`；
   - 处理 `kSecMatchLimitAll`、`r_PersistentRef`、`v_PersistentRef`、`agrp` 隔离、缺 `acct` 按 `svce` 通配、`kSecAttrSynchronizable`/`kSecUseDataProtectionKeychain` 回退、AppGroup 沙盒前缀、`Library/Preferences` 自动建目录、非 plist 值剥离等；
   - 第三方 App 登录/保存密码/微信/浏览器同步基本都依赖这一层。本仓 `0238-sweet-aks-key-wrap` 解决的是 AKS 包装，不一定覆盖 `SecItem` 的结果语义，建议实测后再决定抽取粒度。
2. **`installd` `stype=1`**（见 3.1），与安装器配套。
3. **Photos / Metal 能力补齐**（`zizhan-photos-mtl-limits18.h`，1610 行）：
   - 为 Turnip/Metal 桥补齐 `_MTLDevice -limits`（1D/2D/3D/Cube 纹理上限）、`-architecture`（返回真实 `applegpu_g9p` 而非 nil/Unknown）、`-recommendedMaxWorkingSetSize`（256 MiB 安全值）、`-maxBufferLength`、`-hasUnifiedMemory`、`-maxThreadgroupMemoryLength`、`maxThreadsPerThreadgroup` 零除兜底；
   - `MPSKernel` 初始化拦截守卫，防止 Photos 缩放/筛选器 `MPSCNNPoolingMax initWithDevice:` 断言崩溃；
   - 本仓 `bgmtl-inject.dylib` 字符串里已看到 `maxBufferLength`、`hasUnifiedMemory`、`maxThreadgroupMemoryLength`、`recommendedMaxWorkingSetSize`，但未见 `_limits`/`architecture`/`MPSKernel` 相关符号，建议先 `strings`/反汇编或实测 `Photos`/`Maps` 崩溃点，再补一个轻量兼容 dylib。
4. **AVAudioSession / 音频路由防护**（`ui_compat18.c` 部分）：
   - 校验 `AVAudioSession` 传入 `CFString`，避免类型错误；
   - 在 `setActive:YES` 前 `notify_post("com.zizhan.audio.drain_vdef")` 等；可参考移植到 SweetAudio 的 vdef 逻辑。
5. **Settings / 日期时间 / 电池 UI**：`settings_compat18.c` 对 Settings 电池健康/辅助功能树空指针守卫，可解决 `设置 > 日期与时间` 或电池页卡死；需要针对本仓 22H352 实际崩溃栈定位后抽取，不要整文件照搬。

### 3.4 系统设置图标缺失的两个线索

- zizhan 文档记录：`iconservicesagent` 的 GPU 空闲 3 s 定时器会清空管线；其驱动按模块/入口/附件形状缓存管线，并补了 Metal 着色器磁盘缓存目录 `/var/empty/Library/Caches`（属主 `_iconservices`），重画从 0.91–1.06 s 降到 0.24–0.26 s；
- marble `patches/xnu-11417/metal-cache-access.patch`：给 `/var/mobile/Library/Caches/org.unixnu.metal` 和 `/var/root/...` 的 Metal 着色器缓存路径加 sandbox 放行（在 `mac_vnode_check_access/create/unlink` 中按 uid 与路径放行）；
- 本仓使用 Chlorophyll/Mesa 而非 NativeMetal，但 HFS+ root 很可能没有 `/private/var/empty/Library/Caches`（Renegade 创建脚本中未见），且 `iconservicesagent` 也许因缓存路径失败反复重建；
- 先上机检查：
  - `/private/var/empty/Library/Caches` 是否存在、属主是否为 `_iconservices`；
  - 日志里 `iconservicesagent` 是否报 cache 权限/目录错误、GPU 管线 nil；
  - 再看本仓 `bgmtl-inject` 是否需要补 `metal-cache-access` 类路径放行。
- 另参考 marble `webkit-gpu-page-size.patch`（放行 `hw.pagesize` 给 WebKit GPU 进程）；本仓 Safari/Firefox 已能渲染，但 WebContent/GPU 沙盒可能仍偶发需要，低成本可加。

---

## 4. 音频

本仓现状（2026-12-26 最新 worklog）：SweetAudio + kernel TFA9874 驱动已能真实出声，已修 host clock 19.2 MHz、RT max quantum（`-66681`）；但每个新 boot 的 audiomxd 仍可能被 RunningBoard watchdog 杀一次再重启，且深睡/锁屏/多会话路由持久稳定性未长期验证。

可参考：

1. **`ZizhanAudioWakeSync.h`**：深睡唤醒 / ADSP 重启后，HAL 共享页 `out_seq`/`out_anchor_host` 变化或 `out_written` 归零时，原子地重设 `zero_origin`、`zero_seed`、`clock_out_seq` 与 `io_out_seq`，避免 `DoIOOperation` 卡在 `t <= written` 静默追赶窗口；使用 lock-free CAS，可避免与 `GetZeroTimeStamp` 竞态。本仓 `SweetAudio.c` 可先对照其 `GetZeroTimeStamp`/`DoIOOperation` 实现补齐。
2. **`ZizhanAudioPlugIn.c` 的 vdef guard / fsiz fix**：
   - 针对 `VirtualAudioDevice_Default`（`vdef`）prewarm 引用泄漏后 `AudioQueueStart -66681`/路由卡住：在自身 `gIoUsers==0 && gStartIOInFlight==0` 且 `vdef goin != 0` 时循环调用 `AudioDeviceStop(vdef, NULL)`；
   - 若 `AVAudioSession` IO buffer > 30 ms（4096 帧）导致 HAL/路由异常，在新会话 `setActive:YES` 前把 preferred IO buffer 拉回 1024 帧（21.33 ms）。
   - 本仓 SweetAudio 已有 host clock ioctl 和 rt quantum 补丁，可把上述两段作为后续 `-66681`/多 App 切换复发的防线；注意 zizhan 使用 arm64 编译并剥离 PAC 高位，本仓 Dylib/HAL 构建方式需对应处理。
3. **marble `hal/MarbleAudioIOERecovery.inc`**：
   - 解决 22H384 VirtualAudio 在锁屏点击音期间 Speaker 的 aggregate IOProc 未 stop，导致 IOE 状态位 latched 0x2、之后会话 stall；
   - 通过 `AudioDeviceStart` hook 跟踪 IOE，在 lock click/空闲时补 `AudioDeviceStop` 清状态；同时用 `MGGetProductType` 返回设备型号来让 VirtualAudio 创建 `VirtualAudioDevice_Actuator`；
   - 它依赖 22H384 特定二进制偏移/UUID，不能直接搬到 22H352；但本仓若出现锁屏后无声/路由卡死/audiomxd 被 watchdog 杀，可参考其“跟踪 aggregate IOE、空闲时 AudioDeviceStop 清理”的模型，用本机 22H352 `VirtualAudio` 重新定位。
4. **HAL 挂载**：zizhan 使用 `0041-bindfs` 把 `/pong/audio-hal18` 挂进只读 SystemOS；本仓 HFS+ root 可写，直接安装 `/Library/Audio/Plug-Ins/HAL/SweetAudio.driver` 即可，无需搬 bindfs。
5. **缺失的 D22 tuning**：本仓已有 `ProductIDOverride=24` 和 `SweetAudio` 路由修复；zizhan 用 `ZizhanAudio.driver` 完整 AudioReach + CS35L41，硬件不同不可直接复用，但其 HAL 属性应答表/诊断日志结构可对照补全 SweetAudio 的 `routediscoverer` 应答（audiomxd 启动期 watchdog 可能与某属性/路由发现超时有关，建议先对 SweetAudio 开 `routediscoverer` 日志确认是哪个 selector 超时）。

---

## 5. 电源、深睡与显示

本仓目前未实现完整平台深睡；zizhan 在 SM8475 上的整套方案可作为设计参考（不可直接复制 SoC 代码）：

- `patches/xnu-ipados18/0046-zizhan-platform-sleep.patch`：在 `IOCPUSleepKernel`/平台钩子中接 `arm64_platform_sleep_hook`，按 PSCI CPU_OFF + RPMh 投票进入 `<1 W` 深睡；
- `0053-zizhan-sleep-cancel-race.patch`：亮屏/电源键取消睡眠时，安全中止 `IOPMrootDomain` 的 `askChangeDownDone()` 等待，防止 `PMRD` 睡眠竞态挂死；
- zizhan 的睡眠实现文档强调：
  - `WILL_SLEEP` 阶段先恢复全速，`disk_sync_callout` 之后再降频，避免重脏页导致 30 s 挂起；
  - 相机/VPU/音频 busy 退出后增加 4 s 自动睡眠冷静窗，防止后台拆链撞高频自动睡眠；
  - 本仓还有 19.2 MHz 定时器和 `microuptime` 回跳问题（先合 `fractional-mhz-microtime.patch`），否则深睡计时/音频时钟会更不稳定。
- 显示：zizhan `0039-swap-fence-snapshot`（SwapEnd 快照 GPU fence 给 scanout）、`0013-latch-async`、`0012-swapwait`、`0054` 等构成其 120 Hz/零拷贝体验；本仓已有 0305/0306 scanout、0243+ 等显示补丁，**不要整套搬**，重点对照：
  - 本仓 `SweetScanout` 是否在 `SwapEnd` 就快照 fence 给 DPU（避免合成器下一帧覆盖正在扫描的 surface）；
  - 若后续出现“扫描输出 tearing/黑块”且 GPU fence 时序可疑，再参考 0039 的思路到 `SweetSurface`/`SweetScanout`。
- 本仓目前的“锁屏/主屏壁纸黑”更可能同时涉及 `owner-dataprotect`、`sweetfp.dylib`、`bgmtl.sync`/PosterBoard 状态；先按 P0 两项做 A/B，不要先动显示驱动。

---

## 6. 传感器、相机、蜂窝：只借框架

- **传感器**：zizhan `0038` 在 `pong_input` 中加第三个输入队列 `/dev/zizhan-sensors`，用户态 `zizhan-hid-gyro-mag.h` 把加速度/陀螺/磁力/光感包装成 HID/CoreMotion 事件，`zizhan-cllocation18.h` 提供离线位置缓存与超时回退，避免 App 卡在定位；
  - 本仓 SM8150 也有 SLPI/传感器子系统，但寄存器/PAS ID 与 SM8475 不同，驱动需按本机硬件重写；用户态 HID 桥和定位缓存可直接参考。
- **相机**：
  - `userland/zizhan-stock-camera18.h`：接管原版 Camera.app UIKit 取景器，实现拍照/录像/切镜；
  - `userland/zizhan-sw-avmux18.h`：纯 C 软件 MJPEG + LPCM 双轨 `.mov` 封装，不依赖 VPU 硬编码，适合本仓还没有视频硬解/硬件 ISP 的阶段；
  - `zizhan-photos-mtl-limits18.h` / Metal SoftISP 思路可参考，但 SM8150 的相机 IFE/ISP 驱动完全不同，不可直接搬。
- **蜂窝**：
  - mock 本仓目前无蜂窝；zizhan 明确停放基带（无射频）；
  - marble 是唯一在 iOS 18.7.11 手机上有双 SIM 5G 数据 + VoLTE 通话结果的参考：CommCenter/AppleBaseband 46 个 modem service、modem 固件从 `modem_pr`/TFTP、AVAudioSession 路由切到语音/扬声器/听筒、`AVSystemController` 上行静音等；具体寄存器与固件是 SM7475/X70 的，不能移植到 SM8150/X24，但排查顺序和用户态音频路由桥接方法可学习。
- **VPU 视频硬解**：zizhan 的 SM8475 Iris2 VPU 驱动/寄存器不适用于 SM8150 的 Venus，不能直接搬。

---

## 7. 存储 / root 布局

- 本仓目前 `darwin` 分区 100 GiB，但只用了前 20 GiB HFS+ root，root 剩余空间紧张（装 Firefox 后只剩约 411 MiB）；
- zizhan 支持在 Android `/data` 内放非破坏性连续根镜像（64 GiB root + 48 GiB Data，保留 19.4 GiB 回退镜像），并有双系统菜单；
- marble 把 Data 容器扩到 240 GiB 并从 UFS 512 KiB PRDT 并发/写缓存优化（SM7475 驱动不可直接搬，但布局迁移脚本 `scripts/install_ios18_ufs.py`/`install_persistent.py` 可参考）；
- 对本仓更实际的短期方案：既然 `darwin` 有 100 GiB，考虑在剩余空间建 HFS+ Data 卷或扩大 root/HFS 卷（需在 Renegade/刷机脚本层做，不影响内核），比塞满 20 GiB root 更稳。zizhan 的多根卷回退与 UUID 保留思路可作为设计参考。

---

## 8. 哪些不要直接搬

- zizhan/marble 的 SM8475/SM7475 外设驱动：`PongAdreno`（A730）、`PongPower`（CS35L41/TFA9873/WCD9385）、`PongWifi`（QCA6490/Ath12k）、`QcomIris` VPU、`PongUfs`、`Marble*` 等，硬件不同；只读其接口/状态机和测试方法。
- marble 的 `marble-retained-sleep.patch`、`sheng-amp.patch`、`arm64e.patch` 等与真 arm64e/PAC 架构相关的内容；本仓 SM8150 无 PAC，使用 `0318` 模拟，不要合并。
- marble AppSync 的 22H384 二进制 pin 不能直接用于本仓 22H352；必须按本仓 root 重新提取并校验哈希。
- zizhan 的折叠屏外屏/霍尔/铰链（`0059`/`0060`/`0048` 等）不适用。

---

## 9. 建议的落地顺序

1. 合 `fractional-mhz-microtime.patch`（极小、纯正确性）；
2. 移植 `owner-dataprotect` + boot-arg，做壁纸/PosterBoard A/B；
3. 移植 `SweetSurface` 1D 宽度规则，检查 Spotlight/图标表面；
4. 从 0298 抽 `IOSurfaceSharedEvent` 到 iOS `SweetSurface`，测 Maps/Photos/第三方 Metal App；
5. 检查 `/private/var/empty/Library/Caches` + `iconservicesagent` 日志，评估 `metal-cache-access` / `webkit-gpu-page-size`；
6. 将 SweetAudio 按 zizhan `ZizhanAudioWakeSync.h`/vdef/fsiz 加固，并抓 `routediscoverer` 启动日志定位 audiomxd watchdog；
7. 泛化 `0314` 为可配置注入列表，先上 `installd stype=1` + zizhan userspace 安装器/Keychain 兼容层；
8. 之后再评估 marble AppSync 动态信任、传感器/相机用户态、深睡与存储布局。
