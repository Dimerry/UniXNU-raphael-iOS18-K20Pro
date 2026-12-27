#!/bin/bash
# Local Heartwood kernel build for raphael (iOS 18, xnu-11215.81.4, MACHINE_CONFIG=SWEET).
#
# Same preparation as .github/workflows/xnu.yml, on this Mac with the installed Xcode.
#   tools/xnu-local-build.sh                     full build (clean xnu, ccache warm)
#   tools/xnu-local-build.sh --remake [-jN]      only re-run xnu's make on the existing tree
#                                                (in-place fixes under $XNU_LOCAL_DIR/dxb/xnu)
# Env: XNU_LOCAL_DIR (default research/xnu-local, gitignored)
#      KERNEL_CONFIG (DEVELOPMENT / RELEASE / DEBUG)
#      KERNEL_EXTRA_OBJECTS (default: the ath10k.o built by tools/mk-ath10k.py)
#      XNU_SKIP_PATCHES  whitespace-separated filename prefixes not copied into dxb (A/B bisects).
#                        Default: the macOS-desktop-only additions (0295-0303 macOS pieces) and the
#                        0308 desktop gate; set to "" to build all. The raphael cpufreq governor 0307
#                        is enabled (paired with 0330 waiting for GPU bring-up before touching OSM).
#                        e.g. "0295" skips only 0295; keep the support files, only listed patches are left out.
#      GEOBLOCK_REFRESH=1 re-download the APNIC CN table even if sweet_geoblock_cn.h exists.
#      CCACHE_DIR defaults to $XNU_LOCAL_DIR/ccache.
#
# Toolchain: works with the system Xcode (tested with Xcode 27.3 / SDK 27.3 / Apple clang 21 on
# macOS 27). Xcode 27 no longer ships Kernel.framework's PrivateHeaders; dxb is patched to take
# platform private headers from libplatform in the fakeroot instead (the old Xcode's SDK
# Kernel.framework/PrivateHeaders/platform), so no old Xcode or KDK is needed for SWEET.
# Output: $XNU_LOCAL_DIR/dxb/fakeroot/System/Library/Kernels/kernel.development.sweet
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
REMAKE=0
JOBS=-j8
MACOS_VERSION=15.3
while [ $# -gt 0 ]; do
    case "$1" in
        --remake) REMAKE=1; shift ;;
        -j*) JOBS=$1; shift ;;
        -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
        *) MACOS_VERSION=$1; shift ;;
    esac
done
if [ "$MACOS_VERSION" != 15.3 ]; then
    echo "this repo carries only the xnu-11215.81.4 (macOS 15.3) SWEET series; got $MACOS_VERSION" >&2
    exit 1
fi
W=${XNU_LOCAL_DIR:-$ROOT/research/xnu-local}
KERNEL_CONFIG=${KERNEL_CONFIG:-DEVELOPMENT}
KERNEL_TYPE="$(echo "$KERNEL_CONFIG" | tr '[:upper:]' '[:lower:]').sweet"
ATH10K_O="${KERNEL_EXTRA_OBJECTS:-$ROOT/xnu-deps/build/ath10k/out/ath10k.o}"

# Local portable tools (ccache/cmake/ninja/python3/rg) live in research/toolchain/bin on this Mac;
# use them when present, otherwise require the tools in PATH.
if [ -x "$ROOT/research/toolchain/bin/ccache" ]; then
    export PATH="$ROOT/research/toolchain/bin:$PATH"
fi
for t in cmake ninja ccache jq rg python3; do
    if ! command -v "$t" >/dev/null 2>&1; then
        echo "missing build tool: $t (install it or put it in $ROOT/research/toolchain/bin)" >&2
        exit 1
    fi
done
mkdir -p "$W/toolbin"
for t in xcodes gum; do
    if ! command -v "$t" >/dev/null 2>&1; then
        printf '#!/bin/sh\nexit 0\n' > "$W/toolbin/$t"
        chmod +x "$W/toolbin/$t"
    fi
done
LOCAL_TOOL_BIN="$W/toolbin"
for t in ccache cmake ninja rg; do
    d=$(cd "$(dirname "$(command -v "$t")")" && pwd)
    case ":$LOCAL_TOOL_BIN:" in *":$d:"*) ;; *) LOCAL_TOOL_BIN="$LOCAL_TOOL_BIN:$d" ;; esac
done
export LOCAL_TOOL_BIN
export DEVELOPER_DIR="${DEVELOPER_DIR:-$(xcode-select -p)}"
export CCACHE=ccache
export CCACHE_DIR="${CCACHE_DIR:-$W/ccache}"
export CCACHE_COMPRESS=1
export CCACHE_MAXSIZE=5G
export CCACHE_SLOPPINESS=include_file_mtime,include_file_ctime
export CCACHE_COMPILERCHECK=content
# xnu passes -MJ <json> on every compile; ccache 4.14 does not support it and would reject
# 100% of the compiles without this (it only skips hashing the option, clang still writes the json).
export CCACHE_IGNOREOPTIONS=-MJ
export KERNEL_EXTRA_OBJECTS="$ATH10K_O"
# Bounds-safety is off in the CI/Xcode-16.2 build: clang 21 enables -fbounds-safety by default when
# asked to probe it, and then rejects Skywalk's counted_by flexible-array macros. Match the CI flags.
export BOUND_CHECKS=0

if [ "$REMAKE" = 1 ]; then
    D=$W/dxb
    [ -d "$D/build/xnu.obj" ] || { echo "no previous build in $D; run a full build first" >&2; exit 1; }
    mkdir -p "$W/no-kdk"
    KDK=${KDKROOT:-$W/no-kdk}
    cd "$D/xnu"
    export KERNEL_BUILD_DATE="$(TZ=UTC git -C "$D/xnu" log -1 --format=%cd --date=format-local:'%a %b %e %T %Z %Y')"
    export KERNEL_BUILD_OBJROOT="$(git -C "$D/xnu" describe --tags --always)"
    exec make install "$JOBS" -k VERBOSE=YES \
        CTFCONVERT="$D/fakeroot/usr/local/bin/ctfconvert" \
        CTFMERGE="$D/fakeroot/usr/local/bin/ctfmerge" \
        CTFDUMP="$D/fakeroot/usr/local/bin/ctfdump" \
        SDKROOT=macosx TARGET_CONFIGS="$KERNEL_CONFIG ARM64 SWEET" CONCISE=0 LOGCOLORS=n \
        BUILD_WERROR=0 BUILD_LTO=0 SRCROOT="$D/xnu" OBJROOT="$D/build/xnu.obj" \
        SYMROOT="$D/build/xnu.sym" DSTROOT="$D/fakeroot" FAKEROOT_DIR="$D/fakeroot" \
        KDKROOT="$KDK" TIGHTBEAMC=tightbeamc-not-supported RC_DARWIN_KERNEL_VERSION=24.3.0 \
        MEMORY_SIZE="$(sysctl -n hw.memsize)" SYSCTL_HW_PHYSICALCPU="$(sysctl -n hw.physicalcpu)" \
        SYSCTL_HW_LOGICALCPU="$(sysctl -n hw.logicalcpu)" KERNEL_BUILDS_IN_PARALLEL=1
fi

DXB_REPO=https://github.com/blacktop/darwin-xnu-build
DXB_SHA=$(sed -n 's/^  DXB_SHA: //p' "$ROOT/.github/workflows/xnu.yml")
SERIES="$ROOT/xnu/patches-11215"

echo "== Xcode: $(xcodebuild -version | tr '\n' ' ') ($DEVELOPER_DIR)"
mkdir -p "$W"
if [ ! -d "$W/dxb/.git" ]; then
    git init -q "$W/dxb"
    git -C "$W/dxb" fetch -q --depth 1 "$DXB_REPO" "$DXB_SHA"
    git -C "$W/dxb" checkout -q FETCH_HEAD
fi
cd "$W/dxb"
# Fresh dxb scripts, then our sweet-* patches/support files, exactly like xnu.yml.
git checkout -q -- .
for f in patches/15.0/*; do
    [ -e "$f" ] || continue
    git ls-files --error-unmatch "$f" >/dev/null 2>&1 || rm -f "$f"
done
if [ ! -d xnu/.git ]; then
    echo "== Cloning xnu-11215.81.4 (shallow)"
    git clone -q --depth 1 --branch xnu-11215.81.4 https://github.com/apple-oss-distributions/xnu.git xnu
fi
echo "== Resetting xnu and checking the restore_files tags"
git -C xnu reset --hard -q
git -C xnu clean -fdxq
# restore_files.sh restores EXTERNAL_HEADERS/TrustCache from xnu-8796.101.5 (the DriverKit restore is a
# no-op on xnu-11215). A shallow clone lacks that old tag, so keep the five headers cached instead of
# pulling a full history/tag over the network on every build.
HDR_CACHE="${XNU_APPLE_HEADERS:-$W/apple-headers}/TrustCache"
if [ ! -s "$HDR_CACHE/API.h" ]; then
    echo "== Downloading the 5 xnu-8796.101.5 TrustCache headers into $HDR_CACHE"
    mkdir -p "$HDR_CACHE"
    for f in API.h RawTypes.h Return.h Types.h TypesConfig.h; do
        curl -fsSL --retry 3 -o "$HDR_CACHE/$f" \
            "https://raw.githubusercontent.com/apple-oss-distributions/xnu/xnu-8796.101.5/EXTERNAL_HEADERS/TrustCache/$f"
    done
fi
mkdir -p xnu/EXTERNAL_HEADERS/TrustCache
cp "$HDR_CACHE"/*.h xnu/EXTERNAL_HEADERS/TrustCache/

# iOS-only kernel: these macOS 15.3 desktop additions (Quarantine policy, IOHIDSystem/SweetIOFramebuffer,
# IOSurfaceRoot/WCS additions, IOMobileFramebuffer macOS selectors, getService, SHA3/SB emulation,
# macOS ext_resolver and sandbox sentinel, plus the 0308 desktop gate) are not used by iOS 18. The old
# 0304 CTLFLAG_KERN triggered SpringBoard SIGTRAP at 0x1a3332e30 and is replaced by the direct setter
# patch. 0307 runs the raphael cpufreq governor; 0330 delays its OSM writes until GPU bring-up finishes
# (writing perf states while the GMU boots made the GMU stop in about half the boots).
DEFAULT_XNU_SKIP_PATCHES="0295 0296 0297 0298 0299 0300 0301 0302-sweet-macos-ext-resolver 0303-sweet-macos-sandbox-sentinel-quarantine 0308"
SKIP_PATCHES="${XNU_SKIP_PATCHES-$DEFAULT_XNU_SKIP_PATCHES}"

skipped=""
for f in "$SERIES"/*.patch "$SERIES"/*.sh; do
    base=$(basename "$f")
    skip=0
    for pat in $SKIP_PATCHES; do
        case "$base" in "$pat"*) skip=1 ;; esac
    done
    if [ "$skip" = 1 ]; then
        skipped="$skipped $base"
    else
        cp "$f" "patches/15.0/sweet-$(basename "$f")"
    fi
done
[ -z "$skipped" ] || echo "== skipped patches:$skipped"
cp "$SERIES/sweet_scanout.c" "$SERIES/sweet_scanout.h" \
   "$SERIES/raphael_dsi.c" "$SERIES/raphael_dsi.h" \
   "$SERIES"/hakios.*.c "$SERIES"/hakios.*.h \
   "$SERIES/raphael_io80211_stub.cpp" \
   "$SERIES/sweet_usbctl.c" "$SERIES/sweet_usbctl.h" 'patches/15.0/'
GEO_H="$SERIES/sweet_geoblock_cn.h"
if [ ! -s "$GEO_H" ] || [ "${GEOBLOCK_REFRESH:-0}" = 1 ]; then
    echo "== Generating the mainland-China IP table from APNIC"
    python3 "$ROOT/tools/geoblock/mk_geoblock_cn.py" --fetch --out "$GEO_H"
fi
cp "$SERIES/sweet_geoblock.c" "$SERIES/sweet_geoblock.h" \
   "$SERIES/sweet_geoblock_match.h" "$GEO_H" 'patches/15.0/'

# Patch dxb/build.sh: arm64 libfirehose, fatal patch failures, Xcode 27 SDK private headers,
# and keep the local tool directory in the sanitised PATH.
sed -i '' 's/ARCHS="x86_64 arm64e" VALID_ARCHS="x86_64 arm64e"/ARCHS="x86_64 arm64e arm64" VALID_ARCHS="x86_64 arm64e arm64"/' build.sh
python3 - <<'PY'
p = 'build.sh'
s = open(p).read()

def sub(old, new):
    global s
    assert old in s, 'dxb/build.sh layout changed; update this hook: %r' % old[:80]
    s = s.replace(old, new)

sub('''    export PATH="${XCODE_TOOLCHAIN}:${XCODE_USR_BIN}:${SYSTEM_PATHS}${HOMEBREW_PATHS}"\n''',
    '''    export PATH="${XCODE_TOOLCHAIN}:${XCODE_USR_BIN}:${SYSTEM_PATHS}${HOMEBREW_PATHS}"\n'''
    '''    if [ -n "${LOCAL_TOOL_BIN:-}" ]; then export PATH="${PATH}:${LOCAL_TOOL_BIN}"; fi\n''')

needle = '                warning "Skipping patch ${PATCH} (already upstream, previously applied, or malformed): ${APPLY_CHECK}"\n'
sub(needle, needle + '                case "$(basename "${PATCH}")" in [0-9]*|sweet-*) error "our patch does not apply: ${PATCH}"; exit 1 ;; esac\n')

inc = '''    sed -i '' 's|^\\(INCFLAGS_SDK[[:space:]]*=\\) -I$(SDKROOT)/usr/local/include/\\(kernel\\)\\{0,1\\}|\\1 -I$(FAKEROOT_DIR)/usr/local/include/kernel|' "${WORK_DIR}/xnu/makedefs/MakeInc.def"\n'''
sub(inc, inc + '''    # Xcode 27 SDK no longer ships Kernel.framework PrivateHeaders: use libplatform's copy in the fakeroot\n'''
    '''    sed -i '' 's|^INCFLAGS_PLATFORM = -I$(SDKROOT)/$(KPINCDIR)/platform|INCFLAGS_PLATFORM = -I$(FAKEROOT_DIR)/System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders/platform|' "${WORK_DIR}/xnu/makedefs/MakeInc.def"\n''')

lp = '''        ditto "${SRCROOT}/private" "${DSTROOT}/usr/local/include"\n'''
sub(lp, lp + '''        mkdir -p "${DSTROOT}/System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders"\n'''
    '''        ditto "${SRCROOT}/private/platform" "${DSTROOT}/System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders/platform"\n''')
open(p, 'w').write(s)

# restore_files.sh: no-op for tags a shallow clone does not have (TrustCache is staged above).
rp = 'patches/15.0/restore_files.sh'
rs = open(rp).read()
needle = '\tlocal TAG="${1}"\n\tlocal DIR="${2}"\n'
assert needle in rs, 'dxb restore_files.sh layout changed'
rs = rs.replace(needle, needle + '\tgit rev-parse -q --verify "refs/tags/${TAG}" >/dev/null 2>&1 || return 0\n')
open(rp, 'w').write(rs)
PY

# Staged third-party sources (libpthread, BearSSL, HFS): reuse the local cache so builds do not
# depend on github.com/artifacts each time; the cache is filled below after the first build.
# Set XNU_REFRESH_STAGES=1 to fetch them again.
STAGE_CACHE="$W/stage-cache"
if [ "${XNU_REFRESH_STAGES:-0}" != 1 ] && [ -d "$STAGE_CACHE/bsd/sweet_hfs" ]; then
    for rel in bsd/pthread/sweet_libpthread libkern/crypto/sweet_bearssl bsd/sweet_hfs; do
        [ -d "$STAGE_CACHE/$rel" ] || continue
        mkdir -p "xnu/$(dirname "$rel")"
        cp -R "$STAGE_CACHE/$rel" "xnu/$rel"
    done
    [ -d "$STAGE_CACHE/bsd/pthread/sweet_libpthread" ] && printf '#!/bin/sh\nexit 0\n' > patches/15.0/sweet-0019-stage-libpthread.sh
    [ -d "$STAGE_CACHE/libkern/crypto/sweet_bearssl" ] && printf '#!/bin/sh\nexit 0\n' > patches/15.0/sweet-0020-stage-bearssl.sh
    if [ -d "$STAGE_CACHE/bsd/sweet_hfs" ]; then
        printf '#!/bin/sh\nexit 0\n' > patches/15.0/sweet-0026-stage-hfs.sh
        # 0026-sweet-builtin-hfs.patch adds these two itself; the cache may hold them from a
        # previous post-patch snapshot, so remove them before the patch is applied.
        rm -f xnu/bsd/sweet_hfs/sweet_hfs_compat.h xnu/bsd/sweet_hfs/sweet_hfs_iokit.c
    fi
fi

# Repack/link object for the Wi-Fi stack (needs Linux 7.0.14 + FreeBSD 15.1 sources).
mkdir -p "$ROOT/xnu-deps/host/bin"
printf '#!/bin/sh\nexec "%s" "$@"\n' "$(xcrun -f ld)" > "$ROOT/xnu-deps/host/bin/ld64"
printf '#!/bin/sh\nexec "%s" "$@"\n' "$(xcrun -f nm)" > "$ROOT/xnu-deps/host/bin/nm"
chmod +x "$ROOT/xnu-deps/host/bin/ld64" "$ROOT/xnu-deps/host/bin/nm"
mkdir -p "$W/theos/sdks"
ln -sfn "$(xcrun -sdk macosx --show-sdk-path)" "$W/theos/sdks/iPhoneOS16.5.sdk"
echo "== Building ath10k.o for arm64-apple-macos15.2"
( cd "$ROOT" && ATH10K_TARGET=arm64-apple-macos15.2 THEOS="$W/theos" python3 tools/mk-ath10k.py )
[ -f "$KERNEL_EXTRA_OBJECTS" ] || { echo "ath10k object missing: $KERNEL_EXTRA_OBJECTS" >&2; exit 1; }

# No KDK needed: SWEET links open-source asm/pmap and uses libplatform headers from fakeroot.
mkdir -p "$W/no-kdk"
export KDKROOT="${KDKROOT:-$W/no-kdk}"
export MACOS_VERSION KERNEL_CONFIG MACHINE_CONFIG=SWEET
export MAKEFLAGS="${MAKEFLAGS:--k}"
# Full rebuild: drop the old kernel and xnu headers so new sources/patch edits are picked up,
# while keeping dxb host tools (mig/ctf) and the ccache.
rm -f "build/xnu.obj/kernel.$KERNEL_TYPE" "build/xnu.obj/kernel.$KERNEL_TYPE.unstripped"
rm -f fakeroot/.xnu_headers_installed fakeroot/usr/local/include/_simple.h
rm -rf fakeroot/System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders
rm -rf build/xnu.obj build/xnu.sym

echo "== Running dxb/build.sh (log: $W/build.log)"
set +e
bash build.sh > "$W/build.log" 2>&1
rc=$?
set -e
grep -aE "error:|our patch does not apply|Staged|Applying patch|Skipping patch|fatal error" "$W/build.log" \
    | grep -v "warning" | head -120 || true
if [ "$rc" != 0 ]; then
    tail -60 "$W/build.log" || true
    echo "build failed (rc=$rc), full log: $W/build.log" >&2
    exit "$rc"
fi
echo "== Built kernels:"
ls -lh fakeroot/System/Library/Kernels/
shasum -a 256 fakeroot/System/Library/Kernels/kernel.* 2>/dev/null | grep -v '\.dSYM' || true
# Keep the staged third-party sources for the next local build (does not touch the git tree).
# Only the two providers no later patch modifies inside; bsd/sweet_hfs is modified by patches
# (0026/0031/0041/0155), so its cache must stay the clean pre-patch staged tree.
for rel in bsd/pthread/sweet_libpthread libkern/crypto/sweet_bearssl; do
    if [ -d "xnu/$rel" ]; then
        rm -rf "$STAGE_CACHE/$rel"
        mkdir -p "$STAGE_CACHE/$rel"
        cp -R "xnu/$rel/." "$STAGE_CACHE/$rel/"
    fi
done