# Stable Checkpoint — 2026-12-25 (user-marked daily build)

> Authorized device: vivo Y75 V2117, MT6781, Android 13, kernel
> `4.14.186-gc22a764f2-dirty`, build `PD2150F_EX_A_38.21.9`.
> RAM-only root; a manual reboot restores stock.

This checkpoint marks the daily-use root build: the Dec 23 proven exploit
(`25260419…`) with a minimal helper-detach fix. The full zip is kept on the
device at `/sdcard/Download/y75_rootkit_20261225_stable.zip` and unpacked at
`/sdcard/Download/rootkit_dec25_stable/`; this repository publishes both the
patched source and the prebuilt payload (`payload/y75_full`), with the full zip
in `dist/y75_rootkit_20261225_stable.zip`.

## Artifacts and hashes

| Artifact | SHA-256 |
| :--- | :--- |
| `payload/y75_full` (deployed, in repo) | `01f287e591744389c317f64392743ed090a34035cd849ff2fb58e15541c49e42` |
| `y75_rootkit_20261225_stable.zip` (device copy) | `ea10e3e7a2055fd4a35497fe472a707b62097c655db58b68fd00944a4d52eca7` |
| `tmp/rootme.sh` | `6ebe95398d9367f2f042a6583fb2991df1de05560746956aecdb519ee89f1ac7` |
| `tmp/starter.sh` | `3718928ab9bca875c5e996117d65c3319cbe26bf220b29541750981841093715` |
| `termux/rootclient` | `fdaef4e764d34cdc060aa067e8d597d3f322f847fbf338b5f8893032ee9bdf27` |
| Base proven build (Dec 23) | `2526041964337617c721eae337a39c58d04c16a4b57a09fe108c039b5c46bed5` |

Reproducible build command (from this repository, `./tools/build.sh`):

```sh
aarch64-linux-gnu-gcc -O2 -Isrc -Itargets/y75_389 -Ithird_party/zlib \
  src/entry.c src/rootchain.c src/slide.c src/util.c src/ro_slide.c \
  src/policy_blob_stub.S -o payload/y75_full -static -pthread \
  -Wl,--gc-sections -Wno-unused-parameter -Wno-sign-compare \
  -Wno-unused-function third_party/zlib/libz.a
```

Verified bit-for-bit against `payload/y75_full` (SHA-256 `01f287e5…`).

## Failure diagnosed

On the Dec 23 build, root succeeded once per boot but died after Termux exited:
`su -c id` returned `su: root helper gone - reboot the phone before trying root
again`, with a stale `/data/local/tmp/rootd.sock` and no `rootd` entry in
`/proc/net/unix`. Live `/proc` showed the uid-2000 coordinator parked in its own
session with `SigIgn=0000002000005003` (HUP/INT/PIPE/TERM ignored), while the
uid-0 anchor kept only `SIGPIPE` ignored and stayed in the launching rish
session `9902`.

`rootd_serve()` (`src/rootchain.c:775`) redirected stdio to `/dev/null` and
called `rootd_protect()` (SIGPIPE only), but had no `setsid()` and no
`SIGHUP/SIGTERM/SIGINT` ignore. `setsid(2)` documents that session/controlling
process teardown sends `SIGHUP` to the foreground process group; `signal(7)`
documents the default action of SIGHUP/SIGTERM/SIGINT as terminate. The
coordinator's `Y75_LINGER` block already used the correct detach pattern, so
this was a missing piece on the helper itself. Local project history had hit
the same hazard on earlier keeper processes (`GATE5_STATUS.md:40`,
`RESUME_HERE.md:1317-1318, 1524-1527`).

## Exact diff from the Dec 23 source

```diff
--- a/src/rootchain.c
+++ b/src/rootchain.c
@@ -773,6 +773,14 @@
 static void rootd_serve(void) {
+  /* Detach from the launching rish/adb session before binding the socket;
+   * session teardown sends SIGHUP, whose default action kills the helper. */
+  setsid();
+  signal(SIGHUP, SIG_IGN);
+  signal(SIGTERM, SIG_IGN);
+  signal(SIGINT, SIG_IGN);
+  signal(SIGQUIT, SIG_IGN);
+  signal(SIGPIPE, SIG_IGN);
   /* Detach stdio first: the launching adb/rish pipe must not hang on failure. */
   int dn = open("/dev/null", O_RDWR);
@@ -1104,8 +1112,12 @@
-    /* Become the reusable root helper and never exit. */
-    rootd_serve();
+    /* Become the reusable root helper and never exit. Supervise in case
+     * rootd_serve ever returns; the anchor must stay alive until reboot. */
+    for (;;) {
+      rootd_serve();
+      sleep(1);
+    }
```

Disassembly confirmed `__setsid` followed by `__bsd_signal` for 1 (HUP), 15
(TERM), 2 (INT), 3 (QUIT), 13 (PIPE) in the anchor's `rootd_serve()` path.
Everything else — exploit path, `rootme.sh`, `starter.sh`, Termux clients — is
byte-identical to the build that already succeeded on this device.

## Verification on boot `8860e919-6b0d-40d3-9b60-cb8dc3db2433`

Fresh-boot flow: reboot → start Shizuku → Termux `sh install.sh` (payload hash
matched) → `root` once. The first automated script misread stale
`rootd.sock`/`root_ok` files as READY and force-stopped Termux while the
exploit was still finishing; the anchor nevertheless completed at ~14:56 IST.

Post-root evidence (15:03–16:09 IST, uptime 16 min → 1:21):

| Check | Observed |
| :--- | :--- |
| Anchor | PID `10276`, uid `0`, `Ss`, `sid=10276`, `SigIgn=0000002000005007` |
| Termux teardown | Survived `am force-stop com.termux` and reopen; `su -c id` → `uid=0(root)` |
| Coordinator / keepers | `16552` (`Y75_LINGER`), permmap keepers `9485` + `13062` alive |
| Socket / marker | `/proc/net/unix` has `/data/local/tmp/rootd.sock`; `root_ok` matches boot |
| SELinux | `getenforce=Enforcing`, `/sys/fs/selinux/enforce=1` |
| AVC proof | `gmscore_app permissive=0`; `rootsu`/`y75_full` `permissive=1` |
| Capabilities | `CapEff=0000003fffffffff`, `context=u:r:kernel:s0` |
| Kernel log | `dmesg` crash/oops/BUG/soft-lockup/RCU-stall count = `0` |
| pstore | Only pre-boot records (14:48), unchanged since root |
| Soak | 2-hour read-only soak, 24 samples × 5 min, all invariants checked |

The 2-hour soak checks: unchanged `boot_id`, anchor PID `10276` + `SigIgn`,
2 permmap keepers, live socket, `root_ok` boot match, `Enforcing`, live
`rootsu -c id`, unchanged `dmesg` crash count and unchanged pstore mtime; it
exits on a manual reboot or any failed invariant.

## Honest limit

The documented session-teardown failure is fixed, and all documented post-root
invariants pass. Local research (`PLAN_IMPROVEMENTS.md:274,523`,
`RESUME_HERE.md:1862`) still defines a 2–4 h soak as the final stability gate
and notes `init_cred.usage` is not incremented, so a mathematical guarantee
for arbitrary future time is not claimed. Cold-boot acquisition remains a race
(one attempt per boot).
