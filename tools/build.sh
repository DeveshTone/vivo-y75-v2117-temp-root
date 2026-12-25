#!/usr/bin/env bash
# Reproducible static aarch64 build of the patched Y75 V2117 root payload.
# Expected SHA-256: 01f287e591744389c317f64392743ed090a34035cd849ff2fb58e15541c49e42
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=payload/y75_full
mkdir -p payload
aarch64-linux-gnu-gcc -O2 -Isrc -Itargets/y75_389 -Ithird_party/zlib \
  src/entry.c src/rootchain.c src/slide.c src/util.c src/ro_slide.c \
  src/policy_blob_stub.S -o "$OUT" -static -pthread -Wl,--gc-sections \
  -Wno-unused-parameter -Wno-sign-compare -Wno-unused-function \
  third_party/zlib/libz.a
chmod 755 "$OUT"
GOT=$(sha256sum "$OUT" | cut -d' ' -f1)
echo "built $OUT sha256=$GOT"
WANT=01f287e591744389c317f64392743ed090a34035cd849ff2fb58e15541c49e42
[ "$GOT" = "$WANT" ] || { echo "HASH MISMATCH: expected $WANT" >&2; exit 1; }
