# Research timeline (authorized V2117 device)

Ordered by the dated project files in `/home/loq/y75_diag/` (`MASTER_HANDOFF.md`,
`RESUME_HERE.md`, `GATE5_STATUS.md`, `logs/`, `checkpoints/`). **Official
firmware retrieval was the first step**, before any exploit or root work.

| Date | Milestone | Project evidence |
| :--- | :--- | :--- |
| 2026-12-16 | **Official firmware retrieval (first step).** Protocol analysis of stock `com.bbk.updater` `v3.1.6.8_eu`; global host `sysupgrade-api.vivoglobal.com`, AES `jvq_param=`, `/pk/redirPost.do`. Retrieved full block OTA for `PD2150F_EX_A_38.21.9` (`4,888,240,015` B, SHA-256 `2ff7a295…`), 3 delta packages, and diagnosed `retcode 210` | `ota_vgc_global.py`, `get_ota_links.py`, `updparams.txt`, `http_full.txt`, `dex_search_out.txt`, `docs/OEM_OTA_FIRMWARE_HANDOFF.md` |
| 2026-12-17..18 | Master plan v1 and kernel extraction from the official OTA `boot.img`; `symbols/vmlinux_389.elf` produced 12-17, `targets/y75_389/target.h` pinned from it | `MASTER_HANDOFF.md`, `symbols/vmlinux_389.elf`, `targets/y75_389/target.h` |
| 2026-12-18 | Gates 6a/6b: KASLR slide and read primitive verified; keeper processes needed `setsid()` + ignore SIGHUP/TERM/INT/PIPE + `/dev/null` after adb shell exit killed them. Gate 7 `retain` NO-GO (3 post-chain panics); fake-PGD route retired | `GATE5_STATUS.md:35,40,50-58`, `logs/gate6b_20261218_run3.txt` |
| 2026-12-19 | Direct-chain cred experiments (`credswap_full`, `credswap2_full`), AVC and `permmap` stage runs | `logs/credswap_full.log`, `logs/credswap2_full.log`, `logs/run_avc1.log`, `logs/run_permmap.log` |
| 2026-12-20 | Capability-set and confined uid-0 iteration (`capbset`, `capd`, `auto_perm`) | `logs/capbset*.log`, `logs/capd.log`, `logs/auto_perm_1.log` |
| 2026-12-21 | `symbols/offsets_389.json` finalised (07:17); Phase A designed, then deployed and device-tested: Termux + Shizuku `rish`, Bionic `rootclient`, framed/pty `su`, `root-status`, `allowed_uids`; second root attempt in one boot caused a reboot → one-attempt-per-boot rule confirmed | `symbols/offsets_389.json`, local `TERMUX.md` and `RESUME_HERE.md` 17:30 UTC checkpoint |
| 2026-12-22 | Direct real-cred graft + `Y75_LINGER`; first kernel-domain root helper (`u:r:kernel:s0`); targeted SELinux permissive map implemented with libsepol type IDs from this device's policy | `RESUME_HERE.md` Dec 22 checkpoints |
| 2026-12-23 | `Y75_KEEP_ENFORCING=1` + `Y75_PERM_TARGETED=1`: root with `getenforce=Enforcing`; type `1441` added for Termux `su`; proven build `25260419…` packaged as `build/y75_rootkit_20261223.zip` | `checkpoints/20261223_252604196433/`, `RESUME_HERE.md` Dec 23 checkpoints |
| 2026-12-24 | Multiple experimental builds and checkpoints; `20261224_ROOT_ACHIEVED_25260419/MANIFEST.txt` confirms `25260419…` remains last known working deployed build; `98b36241…` adds chain-park / validated-node / permmap retry | `checkpoints/20261224_*/MANIFEST.txt` |
| 2026-12-25 ~06:55 | Dec 23 zip root succeeded on boot `9566ad5c…`; after Termux exited the helper died (`root helper gone`, stale socket, uid-0 zombie `27006` exit 0) | live `/proc` observation, `logs/` |
| 2026-12-25 ~14:56 | **Stable checkpoint:** minimal `rootd_serve()` detach patch built as `01f287e5…`, installed via Termux `install.sh`, root once on boot `8860e919…`; anchor `10276` survived `am force-stop com.termux`; selective Enforcing verified; 2-hour read-only soak **passed 24/24** (15:13–17:13 IST) | `docs/STABLE_CHECKPOINT_20261225.md`, local `logs/postroot_soak_20261225.log` |
| 2026-12-25 ~16:09 | Device `/data/local/tmp` cleaned to only the official stable build; offline documentation and this public repository published; older incorrect research repo made private | local `DAILY_ROOT_ZIP_OFFICIAL.md`, `STABLE_FIX_20261225.md`, `RESUME_HERE.md` |

## Key lessons carried into the stable checkpoint

1. Official firmware provenance first: exact-build kernel/platform verification
   came from vivo's own OTA server, not third-party mirrors.
2. A root helper must be a proper daemon (`setsid()`, signal ignores, `/dev/null`
   stdio) or Termux/adb session teardown kills it and leaves a stale socket.
3. The CVE's dangling waiter stacks require `Y75_LINGER` to park the
   coordinator forever; two `permmap` keepers pin the fake SELinux node.
4. Targeted per-domain permissive keeps `Enforcing=1` while allowing the
   kernel/shell/Termux domains; global permissive is not needed.
5. One root attempt per boot; in-boot retries risk kernel panics/reboots.
6. Keep RAM-only: no flashing, no LKM, no partition writes; a manual reboot
   restores stock cleanly.
