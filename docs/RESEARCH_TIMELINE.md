# Research timeline (authorized V2117 device)

Condensed from the local `RESUME_HERE.md`, `GATE5_STATUS.md`, checkpoint
manifests and device logs. Dates are local device dates (IST) unless noted.

| Date | Milestone | Evidence |
| :--- | :--- | :--- |
| 2026-12-18 | Gates 6a/6b: KASLR slide and KernelSnitch read primitive proven 3/3; keeper processes needed `setsid()` + ignore SIGHUP/TERM/INT/PIPE + `/dev/null` after adb shell exit killed them | `GATE5_STATUS.md:35,40`; `logs/gate6b_20261218_run3.txt` |
| 2026-12-18 | Gate 7 `retain` NO-GO: three post-chain panics at different points (prepare, write, read); fake-PGD route retired as unstable | `GATE5_STATUS.md:50-58` |
| 2026-12-19 | First stable confined uid-0 with kernel-domain cap helper (`init_cred`) | `RESUME_HERE.md:599` |
| 2026-12-20..21 | Phase A: Termux + Shizuku `rish`, Bionic `rootclient`, framed/pty su protocol, boot-id marker, `root-status`, `allowed_uids`; daily flow device-tested | `TERMUX.md`, `TERMUX_SHIZUKU_SETUP.md` |
| 2026-12-22 | Direct real-cred graft + `Y75_LINGER`; first kernel-domain root helper with `uid=0 ... context=u:r:kernel:s0`; SELinux targeted permissive map implemented (types resolved with libsepol from `precompiled_sepolicy`) | `RESUME_HERE.md` Dec 22 checkpoints |
| 2026-12-23 | `Y75_KEEP_ENFORCING=1` + `Y75_PERM_TARGETED=1`: root with `getenforce=Enforcing`; AVC proof `permissive=1` only for kernel/shell, `permissive=0` for `gmscore_app`/`system_server`; type `1441` (`untrusted_app_27`, Termux) added so `su` works from Termux under Enforcing; build `25260419…` proven | `RESUME_HERE.md` Dec 23 checkpoints; `checkpoints/20261224_ROOT_ACHIEVED_25260419/MANIFEST.txt` |
| 2026-12-24 | Checkpoint `20261224_98b36241be3c` adds chain-park / validated-node / permmap retry; `25260419` remains last known working deployed build | local checkpoint manifests |
| 2026-12-25 ~06:55 | Dec 23 zip root succeeded on boot `9566ad5c…`; after Termux exited, helper disappeared (`root helper gone`, stale socket, uid-0 zombie `27006` exit 0) | live `/proc` observation, `logs/` |
| 2026-12-25 ~14:56 | Stable checkpoint: patched `rootd_serve()` (`setsid()` + ignore HUP/TERM/INT/QUIT/PIPE + supervisor) built as `01f287e5…`, installed via Termux `install.sh`, root once on boot `8860e919…`, anchor `10276` survived `am force-stop com.termux`; selective Enforcing verified; read-only 2-hour soak started | [STABLE_CHECKPOINT_20261225.md](STABLE_CHECKPOINT_20261225.md) |
| 2026-12-25 ~16:09 | Device cleaned to only the official stable build; onboard documentation written (`DAILY_ROOT_ZIP_OFFICIAL.md`, `STABLE_FIX_20261225.md`, `RESUME_HERE.md` pointer) | local docs |
| 2026-12-25 | Official full OTA package for `PD2150F_EX_A_38.21.9` retrieved read-only from vivo's global server (`4.89 GB`, SHA-256 `2ff7a295…`), plus three deltas; `retcode 210` diagnosed | [OEM_OTA_FIRMWARE_HANDOFF.md](OEM_OTA_FIRMWARE_HANDOFF.md) |
| 2026-12-25 | New public documentation repo `vivo-y75-v2117-temp-root` created; older `vivo-y75-v2117-ghostlock` marked as early research phase only | this repository |

## Key lessons carried into the stable checkpoint

1. A root helper must be a proper daemon (`setsid()`, signal ignores, `/dev/null`
   stdio) or Termux/adb session teardown kills it and leaves a stale socket.
2. The CVE's dangling waiter stacks require `Y75_LINGER` to park the
   coordinator forever; two `permmap` keepers pin the fake SELinux node.
3. Targeted per-domain permissive (`Y75_KEEP_ENFORCING=1`) keeps `Enforcing=1`
   while allowing kernel/shell/Termux domains; global permissive is not needed.
4. One root attempt per boot; in-boot retries risk kernel panics/reboots.
5. Keep RAM-only: no flashing, no LKM, no partition writes; a manual reboot
   restores stock cleanly.
