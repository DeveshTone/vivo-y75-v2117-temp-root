/* Shared framed one-shot protocol helpers for rootd clients/servers.
 * Frame stream: [u32 big-endian len][len bytes]... [u32 0][i32 status]. */
#ifndef ROOTD_PROTO_H
#define ROOTD_PROTO_H
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static inline void rp_put32(unsigned char *b, uint32_t v) {
  b[0] = (unsigned char)(v >> 24);
  b[1] = (unsigned char)(v >> 16);
  b[2] = (unsigned char)(v >> 8);
  b[3] = (unsigned char)v;
}

static inline uint32_t rp_get32(const unsigned char *b) {
  return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
         ((uint32_t)b[2] << 8) | (uint32_t)b[3];
}

static inline int rp_write_all(int fd, const void *buf, size_t n) {
  const unsigned char *p = (const unsigned char *)buf;
  while (n > 0) {
    ssize_t w = write(fd, p, n);
    if (w < 0) {
      if (errno == EINTR) continue;
      return -1;
    }
    if (w == 0) return -1;
    p += (size_t)w;
    n -= (size_t)w;
  }
  return 0;
}

static inline int rp_read_full(int fd, void *buf, size_t n) {
  unsigned char *p = (unsigned char *)buf;
  while (n > 0) {
    ssize_t r = read(fd, p, n);
    if (r < 0) {
      if (errno == EINTR) continue;
      return -1;
    }
    if (r == 0) return -1;
    p += (size_t)r;
    n -= (size_t)r;
  }
  return 0;
}

static inline int rp_send_frame(int fd, const void *data, uint32_t len) {
  unsigned char h[4];
  rp_put32(h, len);
  if (rp_write_all(fd, h, sizeof h) != 0) return -1;
  return len ? rp_write_all(fd, data, len) : 0;
}

static inline int rp_send_status(int fd, int32_t code) {
  unsigned char b[8];
  rp_put32(b, 0);
  rp_put32(b + 4, (uint32_t)code);
  return rp_write_all(fd, b, sizeof b);
}

static inline int rp_recv_header(int fd, uint32_t *len) {
  unsigned char h[4];
  if (rp_read_full(fd, h, sizeof h) != 0) return -1;
  *len = rp_get32(h);
  return 0;
}

static inline int rp_read_small(const char *path, char *buf, size_t sz) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return -1;
  ssize_t n = read(fd, buf, sz - 1);
  close(fd);
  if (n <= 0) return -1;
  buf[n] = 0;
  return (int)n;
}

/* 1 = a root bring-up was already attempted this boot (rootme_bootid matches
 * the current boot_id), so a missing helper means "reboot before retry". */
static inline int rp_attempt_used_this_boot(void) {
  char cur[64], prev[64];
  int n1 = rp_read_small("/proc/sys/kernel/random/boot_id", cur, sizeof cur);
  int n2 = rp_read_small("/data/local/tmp/rootme_bootid", prev, sizeof prev);
  if (n1 <= 0 || n2 <= 0) return 0;
  while (n1 > 0 && (cur[n1 - 1] == '\n' || cur[n1 - 1] == '\r' || cur[n1 - 1] == ' '))
    cur[--n1] = 0;
  while (n2 > 0 && (prev[n2 - 1] == '\n' || prev[n2 - 1] == '\r' || prev[n2 - 1] == ' '))
    prev[--n2] = 0;
  return n1 > 0 && strcmp(cur, prev) == 0;
}

/* Access policy for the root helper. File lines: "<uid> allow|deny";
 * anything else ("default ...", comments, junk) is ignored, so the default
 * is deny. uid 0 and 2000 are always allowed. Returns 1 allow, 0 deny,
 * -1 when the policy file does not exist (caller may use a legacy list). */
static inline int rp_policy_check(const char *path, uid_t uid) {
  if (uid == 0 || uid == 2000) return 1;
  FILE *f = fopen(path, "r");
  if (!f) return -1;
  char line[128];
  int found = 0, allow = 0;
  while (fgets(line, sizeof line, f)) {
    char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '#' || *p == '\n' || *p == 0) continue;
    char *end = NULL;
    unsigned long u = strtoul(p, &end, 10);
    if (end == p) continue;
    char act[16];
    if (sscanf(end, "%15s", act) != 1) continue;
    if ((uid_t)u == uid) { found = 1; allow = strcmp(act, "allow") == 0; }
  }
  fclose(f);
  return found ? allow : 0;
}

#endif /* ROOTD_PROTO_H */
