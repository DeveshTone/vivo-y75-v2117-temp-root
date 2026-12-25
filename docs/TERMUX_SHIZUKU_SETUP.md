# Termux + Shizuku daily flow

Adapted from the local `TERMUX.md` for the 2026-12-25 stable checkpoint.

## Installed on the phone

- Termux `$PREFIX/bin/rish` + `rish_shizuku.dex`; `RISH_APPLICATION_ID=com.termux`.
- `$PREFIX/bin/root`: `exec rish -c '... /system/bin/sh /data/local/tmp/starter.sh'`.
- `$PREFIX/bin/su`: executes `$PREFIX/bin/rootclient "$@"` (NDK/Bionic client
  for `/data/local/tmp/rootd.sock`).
- `$PREFIX/bin/root-status`, `$PREFIX/bin/root-help`, `$PREFIX/bin/rootclient`.
- `/data/local/tmp/y75_full`: patched static glibc exploit + helper
  (SHA-256 `01f287e5…`; included as `payload/y75_full` in this repo).
- `/data/local/tmp/rootme.sh`, `starter.sh`, `root_policy.sh`, `rootsu` symlink,
  `allowed_uids`, `rootme_bootid`, `root_ok`, `rootd.sock`.

Shizuku 13.6.0 (`shizuku_server`, uid 2000) must be running. It must be
restarted after every reboot (Shizuku app / wireless debugging, or the local
PC-adb `app_process` direct start). USB debugging is not needed for daily use.

## Install (inside Termux)

```sh
unzip y75_rootkit_20261225_stable.zip
cd y75_rootkit
sh install.sh
```

`install.sh` copies the Termux clients, pushes `payload/y75_full` and the
`tmp/*.sh` files through `rish`, verifies every SHA-256, and wires the
`rootsu` symlink and `allowed_uids`. Run this in Termux, not in adb/root.

## Daily use

```sh
root                       # attach to live helper, or one bring-up attempt
root-status                # boot_id, attempt lock, marker, socket, live probe
su -c id                   # uid=0(root) ... context=u:r:kernel:s0
su -c 'grep Cap /proc/self/status'
su -h -c 'settings get global adb_enabled'   # shell domain via runcon
su                         # interactive root shell (pty, kernel domain)
su -h                      # interactive root shell (shell domain)
root-policy                # su allowlist helper
```

Interactive `su` gets a real pty; Ctrl-C works. Ctrl-Z/jobs do not work in
Android mksh R59 (`set -m` is a no-op); run `bash -i` inside the root shell
if job control is needed. `exit` closes the root shell; the helper stays up.

## One attempt per boot / if it reboots

`rootme.sh` refuses a second attempt in the same boot (`already tried this boot
- reboot the phone before trying root again`, exit 4). If the phone reboots:
start Shizuku again, then run `root` once on the fresh boot. Do not retry in
the same boot.

## Names that must not change

`/data/local/tmp/y75_full`, `rootsu`, `rootd.sock`, `root_ok`,
`rootme_bootid`, `allowed_uids`, `rootme.sh`, `starter.sh`. Stale root-owned
files in sticky `/data/local/tmp` are harmless: `helper_live()` checks
`root_ok` for the current `boot_id` and probes the socket; the helper unlinks
the stale socket on a successful boot.
