# vivo Y75 V2117 — Stable Temporary Root (RAM-only, CVE-2026-43499)

[![Device](https://img.shields.io/badge/device-V2117%20MT6781-blue)](https://github.com/DeveshTone/vivo-y75-v2117-ghostlock)
[![Kernel](https://img.shields.io/badge/kernel-4.14.186--gc22a764f2--dirty-green)](https://github.com/DeveshTone/vivo-y75-v2117-ghostlock)
[![Build](https://img.shields.io/badge/build-PD2150F__EX__A__38.21.9-orange)](https://github.com/DeveshTone/vivo-y75-v2117-ghostlock)
[![CVE](https://img.shields.io/badge/CVE-2026--43499-red)](docs/STABLE_CHECKPOINT_20261225.md)
[![Checkpoint](https://img.shields.io/badge/checkpoint-2026--12--25--stable-brightgreen)](docs/STABLE_CHECKPOINT_20261225.md)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE)

> **Authorized-device research only.** Everything here targets the owner's own
> vivo Y75 V2117 with a locked bootloader. The root is **RAM-only**: no boot /
> system / persist flash, no bootloader unlock, no partition write. A manual
> reboot restores stock. The prebuilt exploit payload is **not** published in
> this repository; only documentation, scripts, Termux clients, manifests and
> SHA-256 hashes are kept here.

Companion research repo: [vivo-y75-v2117-ghostlock](https://github.com/DeveshTone/vivo-y75-v2117-ghostlock)
(early read-only gates, offsets, closed futex-overlay road, Mali lead). **That
repo describes the pre-root research phase and is not the working root kit** —
its "closed" status applies to the older `38.21.2` futex-overlay path, not to
the final root achieved on `38.21.9`. This repo is the **device-specific
daily-use temporary root kit, stable checkpoint, firmware provenance and
stability record**.

## Table of Contents

- [TL;DR](#tldr)
- [Device](#device)
- [Official firmware provenance (OTA handoff)](#official-firmware-provenance-ota-handoff)
- [Kernel configuration and target constants](#kernel-configuration-and-target-constants)
- [How the root works](#how-the-root-works)
- [Stable checkpoint 2026-12-25 (helper detach fix)](#stable-checkpoint-2026-12-25-helper-detach-fix)
- [Install and daily use](#install-and-daily-use)
- [Selective SELinux Enforcing](#selective-selinux-enforcing)
- [Paired PerfMTK daily/gaming setup](#paired-perfmtk-dailygaming-setup)
- [Safety categories, limits and honest caveats](#safety-categories-limits-and-honest-caveats)
- [Research timeline](#research-timeline)
- [Repository layout](#repository-layout)
- [Credits and License](#credits-and-license)

## TL;DR

| Item | Status | Detail |
| :--- | :--- | :--- |
| Temporary root | ✅ | `uid=0(root)`, `context=u:r:kernel:s0`, `CapEff=0000003fffffffff` |
| SELinux | ✅ | `getenforce=Enforcing`, `enforce=1`, only 4 targeted types permissive |
| Termux `su` | ✅ | Bionic `rootclient` over `/data/local/tmp/rootd.sock`; Termux uid allowlisted |
| Stability fix | ✅ | `rootd_serve()` calls `setsid()` + ignores SIGHUP/TERM/INT/QUIT/PIPE |
| Verified persistence | ✅ | Survived `am force-stop com.termux`; 2-hour read-only soak gate |
| Cold-boot success | 🟡 | Probabilistic race; one attempt per boot, reboot and retry on a miss |
| Exploit binary | ⛔ | Intentionally omitted here; pin by SHA-256 before use |

## Device

Fingerprinted live (authorized USB debugging / Shizuku shell):

| Item | Value |
| :--- | :--- |
| Model / SoC | vivo Y75 4G `V2117` / `mt6781` (Helio G96, 6+2 cores) |
| Build | `PD2150F_EX_A_38.21.9` |
| Kernel | `4.14.186-gc22a764f2-dirty` |
| Android | 13 (SDK 33) |
| Bootloader | Locked; no unlock path used |
| Root lifetime | RAM-only; cleared by manual reboot |

## Official firmware provenance (OTA handoff)

No public mirror hosted `PD2150F_EX_A_38.21.9` (mirrors stopped at `38.21.2`).
The official full block OTA ZIP was therefore retrieved **read-only** from
vivo's own global update service (`sysupgrade-api.vivoglobal.com`,
`vgc/v2/getVgcAndPatch.do?` with AES `jvq_param=` and `/pk/redirPost.do`),
using `isFull=0` from baseline `38.13.6`:

- CDN: `https://in-sysup-ltdl.vivoglobal.com/upgrade/upload/UpdateFiles/20260902180439c9ac2d76eb9e3f83706375fe2d4078a0.zip`
- Size: `4888240015` bytes (~4.55 GiB); SHA-256:
  `2ff7a29574d738e1842fdef196d8c5462d1c51e5bd1d4af4992986e4e4965f93`
- MD5 / CDN ETag: `bb52c31211736bb8487fab3d8d4f3102`
- ZIP metadata verified over HTTP `Range` reads: `package-type=full`,
  `ota-type=BLOCK`, `post-version=PD2150F_EX_A_38.21.9`,
  `post-build=vivo/2116/2116:13/TP1A.220624.014/compiler09011945:user/release-keys`,
  `post-security_patch=2024-11-01`.
- Three incremental patches to `38.21.9` (from `38.21.2`, `38.19.5`,
  `38.17.2`) and the complete `retcode 210` ("no update") diagnosis are
  recorded in [OEM_OTA_FIRMWARE_HANDOFF.md](docs/OEM_OTA_FIRMWARE_HANDOFF.md).
- Device `/oem/etc/domains/com.bbk.updater` confirms
  `Updater_ServerAddressEx_key=sysupgrade-api.vivoglobal.com` (the China host
  `sysupgrade.vivo.com.cn` returns `210`). IMEI/SN placeholders were accepted
  by the server when `swVer` matched a valid upgrade path. No flashing was
  performed.

## Kernel configuration and target constants

Kernel `4.14.186-gc22a764f2-dirty` has `CONFIG_FUTEX_PI=y`,
`CONFIG_RT_MUTEXES=y`, `CONFIG_PREEMPT=y`, `CONFIG_KALLSYMS_ALL=y`,
`CONFIG_SECURITY_SELINUX=y`, `CONFIG_STRICT_KERNEL_RWX=y`,
`CONFIG_UCLAMP_TASK=y` (though PerfMTK uclamp reports unsupported on this
build). Canonical symbols are derived from `symbols/vmlinux_389.elf` and
`symbols/offsets_389.json` (kept off GitHub):

- `KIMAGE_TEXT_BASE = 0xffffff8008080000`
- `INIT_TASK_OFF = 0x23bbdc0`, `INIT_CRED_OFF = 0x23cc3b0`,
  `INIT_MM_OFF = 0x2433d68`
- `SELINUX_STATE_OFF = 0x1918318`, `MODPROBE_PATH_OFF = 0x23cc9a0`
- `task_struct.cred = +0x640`, `task_struct.real_cred = +0x808`
- `sizeof(mm_struct) = 0x370`, mm slab order 3, `PSELECT_WAITER_WORD_SHIFT = 6`
- KASLR slide is re-leaked each boot via `perf`; nothing is hardcoded.

Full table and Category A/B/C safety boundaries:
[DEVICE_AND_TARGET.md](docs/DEVICE_AND_TARGET.md).

## How the root works

1. **Entry** — Termux `root` calls `rish -c '... /data/local/tmp/starter.sh'`
   through Shizuku (uid 2000). Static glibc exploit binaries cannot run inside
   the Termux app's seccomp filter, so the Termux side uses a small Bionic
   `rootclient`.
2. **Stage 1 (targeted SELinux map)** — `rootme.sh` runs two `permmap` stages
   with `Y75_PERM_TARGETED=1`, pinning a fake ebitmap node so only the needed
   SELinux types are permissive while `sys/fs/selinux/enforce` stays `1`.
3. **Stage 2 (credential graft)** — `y75_full credswap` uses the futex/PI
   waiter-stack write primitive to graft a clean root credential into a
   separate sleeping child (the **anchor**), keeping the coordinator's creds
   intact. `Y75_GRAFT_INIT=1` and `Y75_KEEP_ENFORCING=1` are used.
4. **Root helper** — the anchor becomes `rootd_serve()`, binds
   `/data/local/tmp/rootd.sock` (0666 + `SO_PEERCRED` uid allowlist), writes
   `/data/local/tmp/root_ok` with current `boot_id`, and forks a root child per
   request. Termux `su` speaks the framed protocol via Bionic `rootclient`.
5. **Retention** — `Y75_LINGER=1` parks the coordinator forever so the CVE's
   dangling `pi_blocked_on` stack pointers stay valid until reboot; two
   `permmap` holder processes pin the fake SELinux node. None of these
   processes may be killed during the session.

## Stable checkpoint 2026-12-25 (helper detach fix)

**Earlier symptom:** one `root` attempt succeeded, then after exiting Termux
`su -c id` printed `su: root helper gone - reboot the phone before trying root
again`. A stale root-owned `/data/local/tmp/rootd.sock` remained while
`/proc/net/unix` had no live `rootd` listener.

**Root cause:** `rootd_serve()` redirected stdio to `/dev/null` and ignored
only `SIGPIPE`. It never called `setsid()` and never ignored `SIGHUP`, so it
stayed in the launching rish/Shizuku session. Session teardown killed the
helper. The coordinator's `Y75_LINGER` block already detached properly, which
is why the coordinator survived. This matches the project's own earlier
stability record (`GATE5_STATUS.md:40`, `RESUME_HERE.md:1317-1318,
1524-1527`: keeper SIGHUP on adb shell exit; fix = `setsid()` + ignore
SIGHUP/TERM/INT/PIPE + `/dev/null`).

**Minimal patch** on the proven Dec 23 source (`25260419…`); everything else
byte-identical:

```diff
--- a/src/rootchain.c
+++ b/src/rootchain.c
@@ -773,6 +773,14 @@
 static void rootd_serve(void) {
+  setsid();
+  signal(SIGHUP,  SIG_IGN);
+  signal(SIGTERM, SIG_IGN);
+  signal(SIGINT,  SIG_IGN);
+  signal(SIGQUIT, SIG_IGN);
+  signal(SIGPIPE, SIG_IGN);
   int dn = open("/dev/null", O_RDWR);
@@ -1104,8 +1112,12 @@
-    rootd_serve();
+    for (;;) {
+      rootd_serve();
+      sleep(1);
+    }
```

**Artifacts (checkpoint `20261225_STABLE/`):**

| File | SHA-256 |
| :--- | :--- |
| `payload/y75_full` (deployed build, **not in this repo**) | `01f287e591744389c317f64392743ed090a34035cd849ff2fb58e15541c49e42` |
| Full stable zip (kept on the device, not in this repo) | `ea10e3e7a2055fd4a35497fe472a707b62097c655db58b68fd00944a4d52eca7` |
| `tmp/rootme.sh` | `6ebe95398d9367f2f042a6583fb2991df1de05560746956aecdb519ee89f1ac7` |
| `tmp/starter.sh` | `3718928ab9bca875c5e996117d65c3319cbe26bf220b29541750981841093715` |
| Base proven build (Dec 23) | `2526041964337617c721eae337a39c58d04c16a4b57a09fe108c039b5c46bed5` |

**Live verification on boot `8860e919-6b0d-40d3-9b60-cb8dc3db2433`:**
- Anchor PID `10276`: uid `0`, own session `sid=10276`,
  `SigIgn=0000002000005007` (SIGHUP/SIGINT/SIGQUIT/SIGPIPE/SIGTERM ignored).
- Survived `am force-stop com.termux` and reopening Termux; same PID alive;
  `su -c id` from Termux uid `10228` → `uid=0(root)`; `root-status` → `LIVE`.
- Root `dmesg`: 0 panic / oops / BUG / soft-lockup / RCU-stall lines;
  pstore crash record unchanged from before this boot.
- 2-hour read-only soak (24 samples × 5 min) checks boot_id, anchor + signal
  mask, 2 permmap keepers, socket, `root_ok`, `Enforcing`, live `id`, crash
  count and pstore mtime. Full record:
  [STABLE_CHECKPOINT_20261225.md](docs/STABLE_CHECKPOINT_20261225.md).

## Install and daily use

Requirements: Shizuku running (`shizuku_server`, uid 2000) and `rish` copied
into Termux (`$PREFIX/bin/rish`), Shizuku option "Use Shizuku in terminal apps"
enabled. USB debugging is not needed for the daily flow.

Because the exploit binary is intentionally excluded from this repository,
build it locally from the patched source and place it at `payload/y75_full`
with SHA-256 `01f287e5…` before running `install.sh`.

```sh
unzip y75_rootkit_20261225_stable.zip
cd y75_rootkit
sh install.sh          # inside Termux, with Shizuku/rish
```

```sh
root                   # attach if helper is live; else one bring-up attempt
root-status            # non-root status (boot_id, marker, socket, live probe)
su -c id               # uid=0(root) ... context=u:r:kernel:s0
root-policy            # su allowlist helper
```

**One root attempt per boot.** A missed exploit race may reboot the phone;
start Shizuku and run `root` once on the fresh boot. Never retry inside the
same boot (in-boot retries corrupted kernel state and rebooted the device
during earlier development).

Names that must not change on the device: `/data/local/tmp/y75_full`, the
`rootsu` symlink, `rootd.sock`, `root_ok`, `rootme_bootid`, `allowed_uids`,
`rootme.sh`, `starter.sh`.

## Selective SELinux Enforcing

`Y75_KEEP_ENFORCING=1` keeps `/sys/fs/selinux/enforce=1` (`getenforce` →
`Enforcing`). `Y75_PERM_TARGETED=1` sets only 4 SELinux type indices permissive
in the fake ebitmap node: `{816, 1406, 1438, 1441}` (kernel, shell,
untrusted_app variants). All other domains remain enforcing. Kernel audit log
proof from the stable boot:

```
gmscore_app ... avc: denied ... permissive=0
rootsu      ... avc: denied ... permissive=1
y75_full    ... avc: denied ... permissive=1
```

The fake map stays pinned by the `permmap` holder processes until reboot;
there is no persistent SELinux modification and no partition write.

## Paired PerfMTK daily/gaming setup

PerfMTK v17.3 runs as a detached root daemon (`perfmtkd`) with 9 drivers,
`balanced` default, `powersave+` screen-off, 15 sanitized app-profile rules,
and `@perfmtkd_ctrl` LocalSocket IPC. Its Manager app can switch profiles
without `su` (`APPLY <profile>` over IPC) because the daemon is already root.
Unsafe `;thermal=off` and `;charge_bypass=on` directives were stripped, and
thermal/charge bypass flags remain `false`. Verified effective `balanced`
sysfs values: `schedutil`, 2000/2050 MHz max, 500/774 kHz min, swappiness 60,
vfs_cache_pressure 80, watermark_scale_factor 45, `ppm is enabled`.

Daily: `balanced`. Focused 1–2 h gaming: `performance` (or the per-game
auto-switch). Encore Tweaks was researched as a comparison but **not**
installed: it requires a Magisk/KernelSU/APatch boot module and forces
`performance` governor plus unlocks PPM/thermal/GPU/DDR limits, which is a
poorer fit for a RAM-only root on Helio G96. Details:
[PERFMTK_DAILY_PROFILES.md](docs/PERFMTK_DAILY_PROFILES.md).

## Safety categories, limits and honest caveats

Following the convention of other device-specific temp-root repos:

| Category | Description | Examples in this project |
| :--- | :--- | :--- |
| **A — read-only** | No CVE trigger, no kernel write | `adb getprop`, `/proc/config.gz`, `dmesg`, HTTP `Range` reads of the official OTA ZIP, `perfmtk -s` |
| **B — host-only check** | Pure computation on PC | SHA-256 verification, ELF/kallsyms parsing, disassembly |
| **C — active exploit** | Triggers CVE-2026-43499 and writes kernel memory | `y75_full permmap`, `y75_full credswap`, `rootme.sh` / `starter.sh` |



- Do not kill `y75_full permmap` or `y75_full credswap` processes; they pin
  the fake permissive map and dangling PI waiter stacks until reboot.
- Do not re-enable thermal or charge-bypass directives; do not flash anything.
- Root access is gated by `SO_PEERCRED` uid allowlist (`allowed_uids`).
- Cold-boot root acquisition is probabilistic (one attempt per boot). Once
  root is up, the documented session-teardown failure is fixed and all
  documented post-root invariants pass; a mathematical guarantee for
  arbitrary future time is not claimed (2–4 h soak remains the local gate).
- Kernel 4.14 limits some PerfMTK knobs to no-ops: uclamp, rate-limit sysfs,
  `compaction_proactiveness`, PowerHook (Android 14+ AIDL only),
  `proc_connector`, DRAM frequency, >60 Hz display.

## Research timeline

Dec 18 gates 6a/6b (read primitive, keeper SIGHUP fix) and Gate 7 NO-GO → Dec 19
first stable confined uid-0 → Dec 20–21 Termux/Shizuku Phase A → Dec 22 direct
`init_cred` graft + `Y75_LINGER` + targeted permissive map → Dec 23 root with
`Enforcing` and Termux `su` (build `25260419…`) → Dec 25 helper detach fix,
device cleanup, official OTA handoff and this documented checkpoint. Full table:
[RESEARCH_TIMELINE.md](docs/RESEARCH_TIMELINE.md).

## Repository layout

```
README.md                                  # this map
LICENSE                                    # Apache-2.0
CONTRIBUTING.md                            # authorized-device policy
docs/
  OEM_OTA_FIRMWARE_HANDOFF.md              # official vivo OTA retrieval + 210 diagnosis
  DEVICE_AND_TARGET.md                     # fingerprint, kconfig, target constants, A/B/C
  STABLE_CHECKPOINT_20261225.md            # checkpoint, patch, evidence, soak
  STABILITY_RESEARCH.md                    # local stability rules and history
  TERMUX_SHIZUKU_SETUP.md                  # Termux + rish/Shizuku daily flow
  PERFMTK_DAILY_PROFILES.md                # profile values, IPC, Encore compare
  RESEARCH_TIMELINE.md                     # dated milestones
checkpoints/20261225_STABLE/
  MANIFEST.txt                             # hashes and verified boot state
  VERSION
  install.sh
  termux/                                  # root, su, rootclient, root-status, root-help
  tmp/                                     # rootme.sh, starter.sh, root_policy.sh
```
`payload/y75_full` and `*.zip` are gitignored on purpose.

## Credits and License

- Vulnerability: CVE-2026-43499 (GhostLock futex/PI-waiter family); upstream
  GhostLock research and the device-specific Y75 port are acknowledged in the
  companion [research repo](https://github.com/DeveshTone/vivo-y75-v2117-ghostlock).
- PerfMTK v17.3 by JUANIMAN; Encore Tweaks by Rem01Gaming (comparison only).
- Apache-2.0. See [LICENSE](LICENSE).
