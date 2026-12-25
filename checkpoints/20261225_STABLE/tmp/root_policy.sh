#!/system/bin/sh
# Device-side root policy editor. Runs as root via the helper:
#   y75_full su -c /data/local/tmp/root_policy.sh allow 10123
P=/data/local/tmp/su_policy
op=$1
uid=$2
case "$op" in
  list)
    if [ -f "$P" ]; then
      echo "--- $P"
      cat "$P"
    else
      echo "--- no policy file; legacy allowed_uids:"
      cat /data/local/tmp/allowed_uids 2>/dev/null || echo "(missing)"
    fi
    ;;
  allow|deny)
    case "$uid" in
      ''|*[!0-9]*) echo "usage: root_policy.sh allow|deny UID"; exit 2 ;;
    esac
    [ -f "$P" ] || { : > "$P"; }
    chmod 600 "$P"
    chown root:root "$P"
    grep -v "^$uid " "$P" > "$P.tmp" 2>/dev/null
    grep -q "^default " "$P.tmp" 2>/dev/null || echo "default deny" >> "$P.tmp"
    echo "$uid $op" >> "$P.tmp"
    mv -f "$P.tmp" "$P"
    chmod 600 "$P"
    echo "updated:"
    cat "$P"
    ;;
  *)
    echo "usage: root_policy.sh [list|allow UID|deny UID]"
    exit 2
    ;;
esac
