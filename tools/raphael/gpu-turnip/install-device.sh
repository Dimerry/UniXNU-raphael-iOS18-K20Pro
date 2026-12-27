#!/bin/sh
# Install a built SweetMetal2.bundle on a running raphael iOS 18 device over SSH.
#   RAPHAEL_SSH_KEY=research/keys/raphael_ios_ed25519 install-device.sh BUNDLE_DIR [--reset-icons]
#
# Requires: the kernel booted with sweetmtl=2 (patches 0331/0332), a stock iconservicesagent kept at
# /var/root/bgmtl-backup/iconservicesagent (the renegade/bgmtl install keeps it), and ethernet 192.168.7.2.
# It never restarts backboardd/SpringBoard; reboot or restart them explicitly after installing.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
KEY=${RAPHAEL_SSH_KEY:-$here/../../../research/keys/raphael_ios_ed25519}
KEY=$(cd "$(dirname "$KEY")" && pwd)/$(basename "$KEY")
PHONE=${RAPHAEL_PHONE:-192.168.7.2}
BUNDLE=${1:?usage: install-device.sh BUNDLE_DIR [--reset-icons]}
RESET_ICONS=0
[ "${2:-}" = "--reset-icons" ] && RESET_ICONS=1
[ -f "$BUNDLE/SweetMetal2" ] && [ -f "$BUNDLE/libvulkan_freedreno.dylib" ] || {
	echo "$BUNDLE: not a SweetMetal2.bundle" >&2; exit 1; }

SSH="ssh -i $KEY -o StrictHostKeyChecking=no root@$PHONE"

tmp=$(mktemp -d -t sm2.XXXXXX)
trap 'rm -rf "$tmp"' EXIT

# 1. Tar the bundle without macOS metadata/dSYM.
tar -C "$(dirname "$BUNDLE")" --exclude '*.dSYM' --exclude '._*' --no-xattrs --no-mac-metadata \
	-czf "$tmp/sm2.tgz" "$(basename "$BUNDLE")" 2>/dev/null ||
	tar -C "$(dirname "$BUNDLE")" --exclude '*.dSYM' -czf "$tmp/sm2.tgz" "$(basename "$BUNDLE")"
$SSH 'cat > /private/var/tmp/sm2.tgz' < "$tmp/sm2.tgz"
$SSH "rm -rf /System/Library/Extensions/$(basename "$BUNDLE") && tar -xzf /private/var/tmp/sm2.tgz -C /System/Library/Extensions && \
	find /System/Library/Extensions/$(basename "$BUNDLE") -name '._*' -delete && \
	chown -R root:wheel /System/Library/Extensions/$(basename "$BUNDLE") && \
	chmod 755 /System/Library/Extensions/$(basename "$BUNDLE")/SweetMetal2 /System/Library/Extensions/$(basename "$BUNDLE")/libvulkan_freedreno.dylib"

# 2. State markers and client allow-list.
$SSH "mkdir -p /var/local && echo allow > /var/local/mtl2-bb-allow && \
	printf 'WidgetRenderer_Default\n' > /var/local/mtl2-clients && \
	: > /var/local/mtl2.log && chmod 666 /var/local/mtl2.log && \
	rm -f /System/Library/Extensions/SweetMetal2.bundle/mtl2-all"

# 2b. Core Animation Metal preferences: no deep (b3a8) framebuffer, no compression.
python3 "$here/set-ca-prefs.py" "$KEY" "$PHONE"

# 3. Re-sign iconservicesagent with the SweetAdrenoUserClient IOKit allowance (stock backup on device).
$SSH 'cat /var/root/bgmtl-backup/iconservicesagent' > "$tmp/iconservicesagent.stock" 2>/dev/null || {
	echo "missing /var/root/bgmtl-backup/iconservicesagent (stock backup) on device" >&2; exit 1; }
sh "$here/patch-iconservicesagent.sh" "$tmp/iconservicesagent.stock" "$tmp/iconservicesagent.new" >/dev/null
$SSH 'cat > /private/var/tmp/iconservicesagent.new && chmod 755 /private/var/tmp/iconservicesagent.new && \
	chown root:wheel /private/var/tmp/iconservicesagent.new && \
	mv -f /private/var/tmp/iconservicesagent.new /System/Library/CoreServices/iconservicesagent' \
	< "$tmp/iconservicesagent.new"

if [ "$RESET_ICONS" = 1 ]; then
	$SSH 'rm -rf /private/var/containers/Shared/SystemGroup/systemgroup.com.apple.lsd.iconscache/Library/Caches/com.apple.IconsCache/* /private/var/empty/Library/Caches/com.apple.iconservicesagent/* 2>/dev/null; \
		/var/jb/usr/bin/killall -9 iconservicesagent 2>/dev/null || true'
fi
$SSH 'sync'
echo "installed SweetMetal2.bundle, client markers, CA preferences, and patched iconservicesagent; reboot to load them"
