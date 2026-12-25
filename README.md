# Y75 V2117 Stable Temporary Root (GhostLock / CVE-2026-43499)

[![Device](https://img.shields.io/badge/device-V2117%20PD2150F--EX-blue)](docs/DEVICE_AND_TARGET.md)
[![Kernel](https://img.shields.io/badge/kernel-4.14.186--gc22a764f2--dirty-green)](docs/DEVICE_AND_TARGET.md)
[![Build](https://img.shields.io/badge/build-PD2150F__EX__A__38.21.9-orange)](docs/OEM_OTA_FIRMWARE_HANDOFF.md)
[![Checkpoint](https://img.shields.io/badge/checkpoint-2026--12--25--stable-brightgreen)](docs/STABLE_CHECKPOINT_20261225.md)
[![Method](https://img.shields.io/badge/method-root%20shell%20%2B%20Termux%20su-purple)](docs/TERMUX_SHIZUKU_SETUP.md)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE)

CVE-2026-43499 (GhostLock, futex PI UAF) implemented on the **vivo Y75 4G
(V2117 / PD2150F_EX, MT6781, Android 13, kernel `4.14.186-gc22a764f2-dirty`)**
to obtain a stable, RAM-only `uid=0` root shell with selective SELinux
Enforcing. A manual reboot restores stock completely.

This repository is the **device-specific daily-use root kit and stable
checkpoint**. Early read-only research history lives in the companion
[vivo-y75-v2117-ghostlock](https://github.com/DeveshTone/vivo-y75-v2117-ghostlock)
repo; that repo's "closed" status refers to the older `38.21.2` futex-overlay
path, not to the final root on `38.21.9`.

**Status:** <kbd>Tested</kbd> — `V2117 / PD2150F_EX` · `PD2150F_EX_A_38.21.9` ·
`4.14.186-gc22a764f2-dirty` · GhostLock `CVE-2026-43499` · `uid=0` root shell
with SELinux `Enforcing` (targeted permissive), RAM-only.

## Disclaimer

For **authorized security research and educational purposes only**. Do not run
on hardware you do not own or lack explicit permission to test. Exploitation
can cause kernel panics, reboots, data loss, warranty loss or legal risk; use
at your own risk. The authors assume no liability for misuse or damage. Never
share IMEIs or serial numbers when reporting results.

## AI-assisted adaptation

This adaptation, the helper-lifetime fix, verification scripts and
documentation were **AI-assisted** (OpenCode, with local research, `/proc`
and `dmesg` evidence). This is **not** a human line-by-line
audited production security tool. Review the source, target offsets and
timing assumptions before running it; firmware-specific code can fail or
panic on a different build. Every result in this repo was measured on the
owner's V2117 unit and is backed by hashes and logs.

## Environment and result

| Item | Value |
| :--- | :--- |
| Target | vivo Y75 4G `V2117` / `PD2150F_EX`, MT6781, 6+2 cores, `PAGE_SIZE=4096` |
| Firmware | `PD2150F_EX_A_38.21.9`, Funtouch OS 13 Global, SPL `2024-11-01` |
| Kernel | `4.14.186-gc22a764f2-dirty` (`#1 SMP PREEMPT Tue Sep 1 19:59:24 CST 2026`) |
| Method | GhostLock CVE-2026-43499 futex PI UAF; Shizuku `rish` (uid 2000) entry |
| Outcome | `uid=0(root)` shell, `context=u:r:kernel:s0`, `CapEff=0000003fffffffff` |
| SELinux | `getenforce=Enforcing`, `enforce=1`; only 4 targeted types permissive |
| Access | Bionic `rootclient` in Termux over `/data/local/tmp/rootd.sock`, UID allowlist |
| Lifetime | RAM-only; no flashing, no LKM, no partition write; cleared by manual reboot |
| Stability | Helper detached (`setsid()` + signal ignores); 2-hour read-only soak |

## Quick build

The patched source (`src/`, `targets/y75_389/`, `third_party/zlib/`) and the
prebuilt `payload/y75_full` are included, matching the device-specific repo
convention (Corresponding Source + prebuilt payload). Rebuild reproducibly:

```sh
./tools/build.sh
```

Or compile directly:

```sh
aarch64-linux-gnu-gcc -O2 -Isrc -Itargets/y75_389 -Ithird_party/zlib \
  src/entry.c src/rootchain.c src/slide.c src/util.c src/ro_slide.c \
  src/policy_blob_stub.S -o payload/y75_full -static -pthread \
  -Wl,--gc-sections -Wno-unused-parameter -Wno-sign-compare \
  -Wno-unused-function third_party/zlib/libz.a
```

Pinned `payload/y75_full` SHA-256:
`01f287e591744389c317f64392743ed090a34035cd849ff2fb58e15541c49e42`
(full zip `dist/y75_rootkit_20261225_stable.zip` = `ea10e3e7…`; base Dec 23
build `25260419…`). Verify all tracked files with `./tools/verify_hashes.sh`.

## Quick run (Termux + Shizuku)

Requirements: Shizuku running (`shizuku_server`), `rish` installed in Termux
(`$PREFIX/bin/rish`), "Use Shizuku in terminal apps" enabled.

```sh
unzip y75_rootkit_20261225_stable.zip
cd y75_rootkit
sh install.sh          # inside Termux, not adb
root                   # attach to live helper, or one bring-up attempt
root-status            # non-root status + live socket probe
su -c id               # uid=0(root) ... context=u:r:kernel:s0
```

**One root attempt per boot.** A miss may reboot the phone; start Shizuku and
run `root` once on the fresh boot. Do not retry in the same boot. Do not kill
`y75_full permmap` or `y75_full credswap` processes during a live session.

## Stable checkpoint 2026-12-25

The Dec 23 build succeeded once per boot but lost the helper after Termux
exited: `rootd_serve()` had no `setsid()` and ignored only `SIGPIPE`, so
session teardown SIGHUP killed it and left a stale `rootd.sock`. The fix adds
`setsid()` plus `SIG_IGN` for SIGHUP/SIGTERM/SIGINT/SIGQUIT/SIGPIPE before
`bind()`, and supervises `rootd_serve()` in a never-exit anchor loop.

Verified on boot `8860e919…`: anchor PID `10276` uid 0, own session `10276`,
`SigIgn=0000002000005007`, survived `am force-stop com.termux`; `su -c id`
from Termux uid `10228` → `uid=0(root)`; `Enforcing=1` with AVC proof of
targeted permissive; root `dmesg` 0 panic/oops/BUG lines; pstore unchanged;
2-hour read-only soak gate. Full diff and evidence:
[STABLE_CHECKPOINT_20261225.md](docs/STABLE_CHECKPOINT_20261225.md).

## Documentation

| Document | Contents |
| :--- | :--- |
| [docs/OEM_OTA_FIRMWARE_HANDOFF.md](docs/OEM_OTA_FIRMWARE_HANDOFF.md) | Official vivo OTA retrieval, full ZIP URL/hashes, 3 deltas, `retcode 210` diagnosis |
| [docs/DEVICE_AND_TARGET.md](docs/DEVICE_AND_TARGET.md) | Fingerprint, `/proc/config.gz`, canonical `target.h` offsets, Category A/B/C boundaries |
| [docs/STABLE_CHECKPOINT_20261225.md](docs/STABLE_CHECKPOINT_20261225.md) | Failure diagnosis, exact patch, hashes, live evidence, soak |
| [docs/STABILITY_RESEARCH.md](docs/STABILITY_RESEARCH.md) | Local stability rules, dangling kernel state, one-attempt-per-boot |
| [docs/TERMUX_SHIZUKU_SETUP.md](docs/TERMUX_SHIZUKU_SETUP.md) | Termux/rish/Shizuku install and daily commands |
| [docs/RESEARCH_TIMELINE.md](docs/RESEARCH_TIMELINE.md) | Dated milestones from official OTA retrieval to stable checkpoint |
| [checkpoints/20261225_STABLE/MANIFEST.txt](checkpoints/20261225_STABLE/MANIFEST.txt) | SHA-256 manifest and verified boot state |

## Repository layout

```
README.md, LICENSE, NOTICE, CONTRIBUTING.md
src/                               # patched exploit + root helper source
targets/y75_389/                   # device-specific target.h + offsets_389.json
third_party/zlib/                  # cross-built libz.a, zlib.h, LICENSE
payload/y75_full                   # prebuilt static aarch64 payload (01f287e5…)
dist/y75_rootkit_20261225_stable.zip  # official full daily-use zip (ea10e3e7…)
checkpoints/20261225_STABLE/       # install.sh, VERSION, MANIFEST.txt, termux/, tmp/
docs/                              # device, OTA handoff, stability, setup, timeline
tools/                             # build.sh, verify_hashes.sh
```

## License and attributions

**Apache-2.0** (see [LICENSE](LICENSE)); third-party notices and the
AI-assistance statement are in [NOTICE](NOTICE). Upstream CVE-2026-43499 /
GhostLock research is acknowledged; see
[vivo-y75-v2117-ghostlock](https://github.com/DeveshTone/vivo-y75-v2117-ghostlock)
for the earlier research record.
