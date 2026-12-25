# Device fingerprint, kernel configuration and target constants

Authorized device: vivo Y75 4G (`V2117`), India retail unit, locked bootloader.
Firmware provenance: official full OTA package for `PD2150F_EX_A_38.21.9`
obtained read-only from vivo's global update service — see
[OEM_OTA_FIRMWARE_HANDOFF.md](OEM_OTA_FIRMWARE_HANDOFF.md).

## Live device identity

| Item | Value |
| :--- | :--- |
| Model / SoC | `V2117` / `PD2150F_EX` / `mt6781` (Helio G96, 6+2) |
| OEM model / hw | `PD2150CF_EX` / `PD2150F_EXMA` |
| Build | `PD2150F_EX_A_38.21.9` (`PD2150CF_EX_A_38.21.9`) |
| Version field | `PD2150F_EX_IN_PD2150F_EXMA_38.21.9` |
| Kernel | `4.14.186-gc22a764f2-dirty` (`#1 SMP PREEMPT Tue Sep 1 19:59:24 CST 2026`) |
| Android | 13 (SDK 33), Funtouch OS 13 Global |
| Region / language | `IN` / `en_US`, `ro.vgc.cust.name=NULL` |
| Security patch | `2024-11-01` |
| Bootloader | Locked; no unlock path used |

## Kernel configuration (from `/proc/config.gz`, read-only)

| Config | Value | Relevance |
| :--- | :--- | :--- |
| `CONFIG_FUTEX_PI` | `y` | PI futex required by CVE-2026-43499 path |
| `CONFIG_RT_MUTEXES` | `y` | `rt_mutex_waiter` / `f_pi_chain` objects |
| `CONFIG_PREEMPT` | `y` | preemptible kernel, waiter-stack reuse window |
| `CONFIG_UCLAMP_TASK` | `y` | compiled in, but PerfMTK `UCLAMP_TOP_APP` reports unsupported here |
| `CONFIG_KALLSYMS` / `CONFIG_KALLSYMS_ALL` | `y` / `y` | symbol extraction from `vmlinux` |
| `CONFIG_KPROBES` | `y` | kernel research capability |
| `CONFIG_MODULES` / `CONFIG_MODVERSIONS` | `y` / `y` | module load present but no KernelSU LKM is loaded |
| `CONFIG_SECURITY_SELINUX` | `y` | targeted permissive map used instead of global `enforce=0` |
| `CONFIG_STRICT_KERNEL_RWX` | `y` | kernel text read-only; data writes only |
| `CONFIG_THERMAL` | `y` | stock thermal framework remains enabled |

## Canonical target constants

From `targets/y75_389/target.h`, generated from `symbols/offsets_389.json`
against `symbols/vmlinux_389.elf` for `PD2150F_EX_A_38.21.9` (large ELF and
symbol dumps are kept off GitHub):

```c
#define BUILD_VARIANT_LABEL      "vivo_Y75_V2117_mt6781_4.14.186_38.21.9"
#define GUARD_KERNEL_RELEASE     "4.14.186-gc22a764f2-dirty"
#define GUARD_BUILD_SUBSTR       "19:59:24 CST 2026"

#define KIMAGE_TEXT_BASE         0xffffff8008080000ULL
#define MEMSTART_ADDR_OFF        0x19170c0ULL
#define SECURITY_HOOK_HEADS_OFF  0x1917730ULL
#define SECURITY_HOOK_CAPABLE_HEAD_OFF 0x19177b0ULL
#define INIT_UTS_NS_OFF          0x23baf38ULL
#define UTS_NODENAME_OFF         0x45ULL
#define P0_PAGE_OFFSET           0xffffffc000000000ULL
#define P0_PHYS_OFFSET           0x40000000ULL
#define P0_KERNEL_PHYS_LOAD      0x40080000ULL
#define PSELECT_WAITER_WORD_SHIFT 6

#define INIT_TASK_OFF            0x23bbdc0ULL
#define INIT_CRED_OFF            0x23cc3b0ULL
#define INIT_MM_OFF              0x2433d68ULL
#define SELINUX_STATE_OFF        0x1918318ULL
#define MODPROBE_PATH_OFF        0x23cc9a0ULL
#define SYS_CALL_TABLE_OFF       0x1212000ULL
#define KMALLOC_CACHES_OFF       0x1917200ULL
#define FUTEX_LOCK_PI_OFF        0x1102a4ULL
#define FAIR_SCHED_CLASS_OFF     0x121dce0ULL
```

Struct facts verified for this kernel:
- `task_struct.cred` at `+0x640`, `task_struct.real_cred` at `+0x808`
  (`offsets_389.json`; `commit_creds` compares `[task+0x640]` and loads
  `[task+0x808]`).
- `sizeof(struct mm_struct) = 0x370`, mm slab order 3, 8 thread collisions
  (measured live at startup).
- KASLR slide is re-leaked each boot via `perf` samples (e.g. runtime slide
  `0x174ca00000` on boot `9566ad5c…`, `0x8458000000` on boot `8860e919…`);
  no hardcoded slide is used.

## Safety categories (same convention as other device-specific temp-root repos)

| Category | Description | Example |
| :--- | :--- | :--- |
| **A — read-only** | No CVE trigger, no kernel write | `adb getprop`, `/proc/config.gz`, `dmesg`, HTTP `Range` reads of the official OTA ZIP, `perfmtk -s` |
| **B — host-only algorithm check** | Pure computation on the PC | hash verification, ELF/symbol parsing, unit tests |
| **C — active exploit** | Triggers CVE-2026-43499 and writes kernel memory | `y75_full credswap`, `y75_full permmap`; authorized device only, one attempt per boot |

`rootme.sh` / `starter.sh` in `checkpoints/20261225_STABLE/` are Category C
launchers; `payload/y75_full` is the prebuilt Category C payload, reproducible
with `tools/build.sh`. See
[STABLE_CHECKPOINT_20261225.md](STABLE_CHECKPOINT_20261225.md) for hashes.
