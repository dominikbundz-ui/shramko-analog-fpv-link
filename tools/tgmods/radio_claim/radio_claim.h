/* SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * radio_claim.h — who has the goggles' Sparrow2 (O4) radio right now, for several programs that each restart it
 * with their own firmware (an analog receiver, an OFDM/HDZero-format receiver, a spectrum scope).
 *
 * It is the protocol the tinkerglass Analog mod already uses (tinkerglass-mod-analog view/service.c, 0.9.0) and that
 * OpenOFDM checks before it takes the radio (fpvdangy/dji-goggles-3-dangy-ofdm analog.h, 0.2.3), written down once so
 * that any number of owners, open or closed, can join it without knowing each other's code:
 *
 *   <dir>/service.lock   an exclusive flock() held for as long as the owner runs (the kernel drops it if it dies)
 *   <dir>/radio          the boot ID (/proc/sys/kernel/random/boot_id) of the boot in which the owner took the
 *                        radio: written before the radio is touched, removed once DJI's firmware is back on it.
 *                        Left behind by a crash, it says "awaiting recovery" until the goggles restart.
 *   <dir>/<leave>        a file another program writes to ask the owner to give the radio back (Analog: analog-leave)
 *
 * Owners are listed one per line in a registry file, "<dir> <leave-file-name>", so that a new owner joins by adding
 * a line, not by a change in everyone else's code. Nothing here touches the radio.
 *
 * Header-only, C11, POSIX. Host-tested: tools/tgmods/radio_claim/test_radio_claim.c.
 */
#ifndef RADIO_CLAIM_H
#define RADIO_CLAIM_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

#define RC_LOCK  "service.lock"
#define RC_MARK  "radio"
#define RC_BOOT_ID "/proc/sys/kernel/random/boot_id"
#define RC_PATH 256
#define RC_MAX_OWNERS 16

enum { RC_FREE = 0, RC_HELD = 1, RC_UNKNOWN = -1 };

typedef struct {
    char dir[RC_PATH];
    char leave[64];
} rc_owner_t;

/* the boot ID file; tests point it elsewhere */
static const char *rc_boot_id_path = RC_BOOT_ID;

static inline ssize_t rc_read_small(int dirfd, const char *name, char *buf, size_t n)
{
    const int fd = dirfd >= 0 ? openat(dirfd, name, O_RDONLY | O_CLOEXEC) : open(name, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    const ssize_t k = read(fd, buf, n);
    close(fd);
    return k;
}

/* RC_FREE, RC_HELD (running, or crashed in this boot before DJI's firmware was back), RC_UNKNOWN (cannot tell:
 * treat as held). A missing directory is an owner that is not installed: free. */
static inline int rc_state(const char *dir)
{
    const int d = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d < 0) return errno == ENOENT ? RC_FREE : RC_UNKNOWN;
    int state = RC_FREE;
    const int fd = openat(d, RC_LOCK, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        if (errno != ENOENT) state = RC_UNKNOWN;
    } else {
        if (flock(fd, LOCK_SH | LOCK_NB) < 0) state = errno == EWOULDBLOCK ? RC_HELD : RC_UNKNOWN;
        close(fd);                       /* closing drops our shared lock at once */
    }
    if (state == RC_FREE) {
        char mark[64], boot[64];
        const ssize_t n = rc_read_small(d, RC_MARK, mark, sizeof mark);
        if (n < 0) {
            if (errno != ENOENT) state = RC_UNKNOWN;
        } else {
            const ssize_t k = rc_read_small(-1, rc_boot_id_path, boot, sizeof boot);
            if (k <= 0 || n <= 0) state = RC_UNKNOWN;
            else if (n == k && !memcmp(mark, boot, (size_t)n)) state = RC_HELD;   /* this boot: not given back */
        }
    }
    close(d);
    return state;
}

/* The registry: "<dir> <leave>" per line, '#' comments. Returns the number read, -1 if the file cannot be read. */
static inline int rc_registry(const char *path, rc_owner_t *out, int max)
{
    FILE *f = fopen(path, "re");
    if (!f) return -1;
    char line[RC_PATH + 80];
    int n = 0;
    while (n < max && fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || !*p) continue;
        rc_owner_t o = { "", "" };
        if (sscanf(p, "%255s %63s", o.dir, o.leave) < 1) continue;
        if (o.dir[0] != '/' || strstr(o.dir, "..") || strchr(o.leave, '/')) continue;   /* absolute, no escapes */
        out[n++] = o;
    }
    fclose(f);
    return n;
}

/* The first owner other than `self` (a directory, or NULL) that holds the radio or cannot be read: its index,
 * or -1 when every other owner is free. */
static inline int rc_other_holder(const rc_owner_t *owners, int n, const char *self)
{
    for (int i = 0; i < n; i++) {
        if (self && !strcmp(owners[i].dir, self)) continue;
        if (rc_state(owners[i].dir) != RC_FREE) return i;
    }
    return -1;
}

/* Ask owner i to give the radio back: write its leave file. 0 on success. */
static inline int rc_ask_leave(const rc_owner_t *o)
{
    if (!o->leave[0]) { errno = ENOTSUP; return -1; }
    char path[RC_PATH + 72];
    snprintf(path, sizeof path, "%s/%s", o->dir, o->leave);
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    const int ok = write(fd, "1\n", 2) == 2;
    close(fd);
    return ok ? 0 : -1;
}

/* Take the radio for `self`: the lock first, then the boot mark, and only if no other owner holds it. Returns the
 * lock's descriptor (keep it open while the radio is ours) or -1: errno EBUSY when someone else has it. The caller
 * loads its firmware only after a descriptor came back. */
static inline int rc_take(const rc_owner_t *owners, int n, const char *self)
{
    char path[RC_PATH + 16];
    snprintf(path, sizeof path, "%s/%s", self, RC_LOCK);
    const int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) { close(fd); errno = EBUSY; return -1; }
    if (rc_other_holder(owners, n, self) >= 0) { close(fd); errno = EBUSY; return -1; }
    char boot[64];
    const ssize_t k = rc_read_small(-1, rc_boot_id_path, boot, sizeof boot);
    snprintf(path, sizeof path, "%s/%s", self, RC_MARK);
    const int m = k > 0 ? open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644) : -1;
    const int ok = m >= 0 && write(m, boot, (size_t)k) == k && fsync(m) == 0;
    if (m >= 0) close(m);
    if (!ok) { close(fd); return -1; }
    return fd;
}

/* DJI's firmware is back on the radio: remove the mark, then drop the lock. */
static inline void rc_give_back(int fd, const char *self)
{
    char path[RC_PATH + 16];
    snprintf(path, sizeof path, "%s/%s", self, RC_MARK);
    unlink(path);
    if (fd >= 0) close(fd);
}

#endif
