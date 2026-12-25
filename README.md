# Y75 V2117 Stable Temporary Root

[![Device](https://img.shields.io/badge/device-V2117%20PD2150F--EX-blue)](docs/DEVICE_AND_TARGET.md)
[![Kernel](https://img.shields.io/badge/kernel-4.14.186--gc22a764f2--dirty-green)](docs/DEVICE_AND_TARGET.md)
[![Build](https://img.shields.io/badge/build-PD2150F__EX__A__38.21.9-orange)](docs/FIRMWARE_RETRIEVAL_GUIDE.md)
[![Checkpoint](https://img.shields.io/badge/checkpoint-2026--12--25--stable-brightgreen)](docs/STABLE_CHECKPOINT_20261225.md)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE)

**Status:** <kbd>Tested</kbd> — V2117 / PD2150F_EX · PD2150F_EX_A_38.21.9 · 4.14.186-gc22a764f2-dirty · uid=0 root shell, SELinux Enforcing (4 targeted permissive types), RAM-only.

Stable, RAM-only root for the vivo Y75 4G via CVE-2026-43499 (GhostLock, futex PI UAF). Firmware provenance: exact-build official full OTA retrieved from vivo's global update server. A manual reboot restores stock.

## Disclaimer

Authorized-device security research and education only. Do not run on hardware you do not own or lack permission to test; exploitation may panic, reboot, erase data, void warranty or carry legal risk. No liability is assumed. Never share IMEIs or serial numbers in reports.

## AI-assisted adaptation

Adaptation, helper-lifetime fix, verification scripts and documentation were **AI-assisted (OpenCode)**, not a human line-by-line audited production tool. Review source, offsets and hashes before running. All results here were measured on the owner's V2117 and backed by hashes and logs.

## Build

Patched source, target definitions, zlib and prebuilt `payload/y75_full` are included. Reproduce bit-for-bit with `aarch64-linux-gnu-gcc`:

```sh
./tools/build.sh            # asserts sha256 01f287e5…
./tools/verify_hashes.sh    # checks all tracked files
```

| Artifact | SHA-256 |
| :--- | :--- |
| `payload/y75_full` | `01f287e591744389c317f64392743ed090a34035cd849ff2fb58e15541c49e42` |
| `packages/y75_rootkit_20261225_stable.zip` | `ea10e3e7a2055fd4a35497fe472a707b62097c655db58b68fd00944a4d52eca7` |

## Run (Termux + Shizuku)

Requires `shizuku_server` running and `rish` installed in Termux (`$PREFIX/bin/rish`, "Use Shizuku in terminal apps" enabled).

```sh
unzip y75_rootkit_20261225_stable.zip
cd y75_rootkit
sh install.sh          # inside Termux, not adb
root                   # attach to live helper, or one bring-up attempt
root-status            # non-root status + live socket probe
su -c id               # uid=0(root) ... context=u:r:kernel:s0
```

**One root attempt per boot**: a miss may reboot; start Shizuku and run `root` once on the fresh boot. Do not kill `y75_full permmap` or `y75_full credswap` processes during a live session.

## Stable checkpoint 2026-12-25

Earlier build lost the root helper when Termux exited because `rootd_serve()` had no `setsid()` and ignored only `SIGPIPE`; session-teardown SIGHUP killed it and left a stale socket. Fix: `setsid()` + `SIG_IGN` for SIGHUP/SIGTERM/SIGINT/SIGQUIT/SIGPIPE before `bind()`, plus a never-exit supervisor loop on the anchor.

Verified on boot `8860e919…`: anchor PID `10276` uid 0, own session, `SigIgn=0000002000005007`, survived `am force-stop com.termux`; `su -c id` from Termux uid `10228` → `uid=0(root)`; `Enforcing=1` with AVC proof of targeted permissive; root `dmesg` 0 panic/oops/BUG lines; pstore unchanged. 2-hour read-only soak **passed 24/24 samples** (15:13–17:13 IST: no reboot, panic, enforce change or helper death).

## Documentation

| Document | Contents |
| :--- | :--- |
| [Firmware retrieval guide](docs/FIRMWARE_RETRIEVAL_GUIDE.md) | Official vivo OTA URL, hashes, 3 deltas, `retcode 210` diagnosis |
| [Device and target](docs/DEVICE_AND_TARGET.md) | Fingerprint, kconfig, `target.h` constants, A/B/C safety categories |
| [Stable checkpoint](docs/STABLE_CHECKPOINT_20261225.md) | Exact diff, hashes, live evidence, soak criteria |
| [Stability research](docs/STABILITY_RESEARCH.md) | Local stability rules and dangling kernel state |
| [Termux / Shizuku](docs/TERMUX_SHIZUKU_SETUP.md) | Install and daily commands |
| [Research timeline](docs/RESEARCH_TIMELINE.md) | Dated milestones from OTA retrieval to stable checkpoint |
| [Manifest](checkpoints/20261225_STABLE/MANIFEST.txt) | SHA-256 of all tracked files and verified boot state |

## Layout

```
src/                          Patched source
targets/y75_389/              Device-specific target constants
third_party/zlib/             Cross-built static zlib
payload/y75_full              Prebuilt payload (01f287e5…)
packages/*.zip                Official install zip
checkpoints/20261225_STABLE/  Installer, scripts, Termux clients, payload
docs/                         Documentation
tools/                        Reproducible build and hash checks
```

## License

Apache-2.0 ([LICENSE](LICENSE)); attributions and AI disclosure in [NOTICE](NOTICE). Upstream CVE-2026-43499 / GhostLock research acknowledged.

</content>