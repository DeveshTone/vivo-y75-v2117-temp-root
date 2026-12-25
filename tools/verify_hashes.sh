#!/usr/bin/env bash
# Verify every tracked file against checkpoints/20261225_STABLE/MANIFEST.txt
# (excluding .git and the manifest itself).
set -euo pipefail
cd "$(dirname "$0")/.."
M=checkpoints/20261225_STABLE/MANIFEST.txt
FAIL=0
while read -r want path; do
  [ -f "$path" ] || { echo "MISSING $path"; FAIL=1; continue; }
  got=$(sha256sum "$path" | cut -d' ' -f1)
  if [ "$got" != "$want" ]; then
    echo "MISMATCH $path: want $want got $got"
    FAIL=1
  fi
done < <(sed -n '/^== Files in this checkpoint/,$p' "$M" | tail -n +3 | awk '$1 ~ /^[0-9a-f]{64}$/ {print $1, $2}' | sed 's|^\./||')
[ "$FAIL" = 0 ] && echo "ALL HASHES OK" || { echo "VERIFY FAILED"; exit 1; }
