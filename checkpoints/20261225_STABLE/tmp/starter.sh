#!/system/bin/sh
# starter.sh - run from a Shizuku shell (Termux + rish, uid 2000) via `root`.
# Live helper this boot (marker + socket + probe): attach to the root shell.
# Otherwise run one bring-up attempt; if it succeeds, enter the root shell.
B=/data/local/tmp/y75_full
L=/data/local/tmp
BOOT=$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)

helper_live() {
  [ -n "$BOOT" ] || return 1
  [ -S "$L/rootd.sock" ] || return 1
  grep -qx "boot_id=$BOOT" "$L/root_ok" 2>/dev/null || return 1
  out=$("$B" su -c 'printf ROOTD_PROBE' 2>/dev/null)
  [ "$out" = "ROOTD_PROBE" ]
}

if [ -n "$BOOT" ] && helper_live; then
  exec "$B" rootshell
fi
sh $L/rootme.sh
rc=$?
if [ "$rc" = "0" ] && [ -x "$B" ]; then
  exec "$B" rootshell
fi
exit $rc
