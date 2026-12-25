/* Y75 38.21.9: use generated target, no PD2156 constants. */
#ifndef Y75_OFFSET_H
#define Y75_OFFSET_H
#include "../targets/y75_389/target.h"
/* Static asserts: prove Y75 values came from offsets_389.json (not PD2156). */
_Static_assert(KIMAGE_TEXT_BASE == 0xffffff8008080000ULL, "Y75 text base");
_Static_assert(INIT_TASK_OFF == 0x23bbdc0ULL, "INIT_TASK_OFF from offsets_389.json");
_Static_assert(INIT_MM_OFF == 0x2433d68ULL, "INIT_MM_OFF from offsets_389.json");
_Static_assert(SELINUX_STATE_OFF == 0x1918318ULL, "SELINUX_STATE_OFF from offsets_389.json");
_Static_assert(SELINUX_ENFORCING_OFF == 0x1918319ULL, "Y75 enforcing 0x1918319, not PD2156 0x1c82af9");
_Static_assert(MM_PGD_OFF == 0x48ULL, "mm.pgd from offsets_389.json");
_Static_assert(SECURITY_HOOK_CAPABLE_HEAD_OFF == 0x19177b0ULL, "Y75 capable hook head from ELF disasm");
_Static_assert(INIT_UTS_NS_OFF == 0x23baf38ULL, "Y75 init_uts_ns from ELF nm");
_Static_assert(UTS_NODENAME_OFF == 0x45ULL, "Y75 new_utsname.nodename offset from ELF bytes");
_Static_assert(RT_MUTEX_WAITER_SIZE == 0x50ULL, "waiter size proven by frame math");
_Static_assert(FAKE_TASK_CRED_OFF == 0x640ULL, "task.cred from offsets_389.json");
_Static_assert(FOPS_UNLOCKED_IOCTL_OFF == 0x48, "fops.unlocked_ioctl from offsets_389.json");
_Static_assert(MISCDEVICE_FOPS_OFF == 0x10, "miscdevice.fops from .rela.dyn proof");
#endif
