#!/usr/bin/env python3
"""Write Core Animation Metal preferences to an iOS device over SSH.

With a Metal device, backboardd builds a deep (10-bit 'b3a8' BGRA10_XR)
framebuffer unless CAEnableDeepFramebuffer is NO; Core Animation then logs
"Unexpected framebuffer format b3a8" and draws nothing.  SweetMetal2.mm sets
the keys only inside each process, too late for backboardd's framebuffer, so
they are written globally and for com.apple.backboardd here (same files as
andromeda's scripts/root-metal-prefs.sh).  Existing keys in the plists are
preserved; the files are replaced atomically with a temporary file + mv.

usage: set-ca-prefs.py SSH_KEY PHONE
"""
import plistlib
import subprocess
import sys

KEYS = (
    "CAEnableDeepFramebuffer",
    "CAEnableFramebufferCompression",
    "CAEnableIOSurfaceCompression",
)
# (path, fallback owner, fallback mode) -- existing owner/mode are preserved.
FILES = (
    ("/Library/Preferences/.GlobalPreferences.plist", "0:0", "0644"),
    ("/private/var/mobile/Library/Preferences/.GlobalPreferences.plist", "501:501", "0600"),
    ("/private/var/root/Library/Preferences/.GlobalPreferences.plist", "0:0", "0600"),
    ("/private/var/mobile/Library/Preferences/com.apple.backboardd.plist", "501:501", "0600"),
    ("/private/var/root/Library/Preferences/com.apple.backboardd.plist", "0:0", "0600"),
)


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: set-ca-prefs.py SSH_KEY PHONE")
    key, phone = sys.argv[1], sys.argv[2]
    ssh = ["ssh", "-i", key, "-o", "StrictHostKeyChecking=no", "root@" + phone]

    def remote(cmd, data=None):
        return subprocess.run(ssh + [cmd], input=data, capture_output=True, check=False)

    for path, owner, mode in FILES:
        old = remote("cat %s 2>/dev/null" % path)
        data = {}
        if old.returncode == 0 and old.stdout:
            try:
                loaded = plistlib.loads(old.stdout)
                if isinstance(loaded, dict):
                    data = loaded
            except Exception:
                data = {}
            stat = remote("stat -f '%%u:%%g %%Lp' %s 2>/dev/null" % path)
            if stat.returncode == 0 and stat.stdout.strip():
                fields = stat.stdout.decode().strip().split()
                if len(fields) == 2:
                    owner, mode = fields
        for k in KEYS:
            data[k] = False
        blob = plistlib.dumps(data, fmt=plistlib.FMT_BINARY)
        remote("mkdir -p %s" % path.rsplit("/", 1)[0])
        r = remote(
            "cat > %s.tmp && chown %s %s.tmp && chmod %s %s.tmp && mv -f %s.tmp %s"
            % (path, owner, path, mode, path, path, path),
            blob,
        )
        if r.returncode != 0:
            raise SystemExit("failed to write %s: %s" % (path, r.stderr.decode(errors="replace")))
        print("wrote %s (%d keys) with %s = false" % (path, len(data), ", ".join(KEYS)))


if __name__ == "__main__":
    main()
