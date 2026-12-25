#!/data/data/com.termux/files/usr/bin/sh
# Y75 root kit installer - run inside Termux:  sh install.sh
# Wires the Termux clients and pushes the exploit files to /data/local/tmp
# through Shizuku (rish). Shizuku must already be running.
set -u
D=$(cd "$(dirname "$0")" && pwd)
PREFIX=${PREFIX:-/data/data/com.termux/files/usr}
L=/data/local/tmp
B=$L/y75_full
BOOT=$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)
say() { echo "[*] $*"; }
die() { echo "[!] $*"; exit 1; }

[ "$(id -u)" = "0" ] && die "run this in Termux, not in a root shell"
[ -f "$D/payload/y75_full" ] || die "package incomplete (payload/y75_full missing)"

say "installing Termux clients into $PREFIX/bin"
for f in root su root-status root-help rootclient; do
  cp -f "$D/termux/$f" "$PREFIX/bin/$f" || die "copy $f failed"
  chmod 755 "$PREFIX/bin/$f"
done

command -v rish >/dev/null 2>&1 || die "rish not found. In Shizuku: 'Use Shizuku in terminal apps' -> copy rish to $PREFIX/bin, start Shizuku, rerun."
rish -c true >/dev/null 2>&1 || die "rish cannot reach Shizuku. Start Shizuku first (e.g. via wireless debugging), rerun."

TU=$(stat -c %u /data/data/com.termux 2>/dev/null)
say "Termux uid=$TU"

put() { # put <local> <remote>
  b=$(base64 -w0 "$1") || return 1
  printf '%s' "$b" | rish -c "base64 -d > $2" || return 1
  want=$(sha256sum "$1" | cut -d' ' -f1)
  got=$(rish -c "sha256sum $2" | cut -d' ' -f1)
  [ "$want" = "$got" ] || { echo "[!] hash mismatch for $2"; return 1; }
}

say "pushing exploit files to $L via rish"
put "$D/payload/y75_full" "$L/y75_full.new" || die "push y75_full failed"
rish -c "chmod 755 $L/y75_full.new; mv -f $L/y75_full.new $L/y75_full" || die "install y75_full failed"
for f in rootme.sh starter.sh root_policy.sh; do
  put "$D/tmp/$f" "$L/$f.new" || die "push $f failed"
  rish -c "chmod 755 $L/$f.new; mv -f $L/$f.new $L/$f" || die "install $f failed"
done
rish -c "ln -sf $L/y75_full $L/rootsu; [ -n '$TU' ] && { grep -qx $TU $L/allowed_uids 2>/dev/null || echo $TU >> $L/allowed_uids; }" || die "wiring failed"

if rish -c "[ -S $L/rootd.sock ] && grep -qx \"boot_id=$BOOT\" $L/root_ok 2>/dev/null"; then
  say "root helper already live this boot - 'root' attaches to it"
else
  say "installed. Reboot is a fresh boot: run 'root' once to start root (one attempt per boot)."
fi
say "daily use: root    status: root-status    policy: root-policy"
