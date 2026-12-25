# Local stability research and rules

Excerpts and conclusions from the authorized-device local research record
(`GATE5_STATUS.md`, `RESUME_HERE.md`, `PLAN_IMPROVEMENTS.md`, `TERMUX.md`).
These are the rules that govern this daily-use checkpoint.

## Session teardown (the bug fixed in 2026-12-25)

- `GATE5_STATUS.md:40`: "Device rebooted AFTER verdict, likely keeper SIGHUP on
  adb shell exit; `g6b_keep_pipe_open` now setsid + ignores SIGHUP/TERM/INT/PIPE
  + /dev/null."
- `RESUME_HERE.md:1317-1318`: read-agent "killed on shell exit → pipe read ends
  close → ... Fix: read-agent child now calls setsid() and redirects stdio to
  /dev/null."
- `RESUME_HERE.md:1524-1527`: "adb shell exit SIGHUP kills keeper processes ...
  or keepers must ignore SIGHUP."
- `setsid(2)` / `signal(7)`: session leader / controlling process teardown
  sends `SIGHUP` to the foreground process group; default action of SIGHUP,
  SIGTERM, SIGINT is terminate; ignored signals survive `execve`.

The Dec 23 root helper had only `SIGPIPE` ignored and no `setsid()`. The
2026-12-25 checkpoint applies the pattern above in `rootd_serve()`, plus a
never-exit supervisor loop on the anchor. See
[STABLE_CHECKPOINT_20261225.md](STABLE_CHECKPOINT_20261225.md).

## Dangling kernel state that must stay pinned until manual reboot

- `Y75_LINGER=1` parks the coordinator forever so the CVE's dangling
  `pi_blocked_on` stack pointers stay valid (`RESUME_HERE.md:1862-1864`).
- The fake SELinux `permissive_map` pointer points into a userspace skb page
  pinned by 2 `permmap` holder processes; killing them or letting the page be
  reclaimed can crash the kernel (`RESUME_HERE.md:1863-1864, 1888`,
  `TERMUX.md:93`: "The two permmap holder processes must stay alive until
  reboot; do not kill `y75_full permmap`").
- The anchor holds a grafted root credential copied from `init_cred` without an
  incremented usage count (`PLAN_IMPROVEMENTS.md:274`, I-04); it is supervised
  to never exit and OOM-protected by `rootd_protect()`.

## One attempt per boot

`rootme.sh` records `boot_id` in `/data/local/tmp/rootme_bootid` and refuses a
second attempt in the same boot. In-boot retries corrupted kernel state and
rebooted the phone during development. A cold-boot miss (or a panic/reboot
from the intermittent rt_mutex placement race) costs one reboot cycle: start
Shizuku and run `root` once on the fresh boot.

## Soak gate and honest limits

- `RESUME_HERE.md:1862`: "Open: soak test until manual reboot (goal),
  independent readback of permissive_map, dangling pi_blocked_on from the
  exited coordinator's waiter stacks (keep-alive linger would remove it)."
- `PLAN_IMPROVEMENTS.md:274, 523`: I-04 "Multi-hour use unproven; helper creds
  from `init_cred` without refcount bump ... risk cred UAF/free; process could
  be OOM-killed" → gate "2-4h soak: periodic `su -c id`, `uptime`,
  `getenforce`, helper still alive".
- `logs/soak1.log` (older Permissive build, Dec 22): 8 samples passed from
  41 min to 1:16 uptime, then `RESULT: REBOOTED (soak failed)` at sample 9.
  This is why the 2-hour soak on the new stable build is treated as the final
  local gate rather than claiming an unconditional guarantee.

## Access control and no persistence

- `rootd_serve()` checks `SO_PEERCRED` against uid 0, uid 2000 and
  `/data/local/tmp/allowed_uids` (Termux uid `10228` added by `install.sh`).
- Symlink `/data/local/tmp/rootsu -> /data/local/tmp/y75_full` is required:
  a literal file named `su` under `/data/local/tmp` gets `EPERM` on this ROM.
- Static glibc binaries (including `y75_full`) get `SIGSYS` inside the Termux
  app seccomp filter, so Termux `su` uses the small NDK/Bionic `rootclient`.
- Everything is RAM-only; no `boot`, `system`, `persist` or `vendor` write,
  no bootloader unlock, no KernelSU/LKM loaded on this checkpoint.
