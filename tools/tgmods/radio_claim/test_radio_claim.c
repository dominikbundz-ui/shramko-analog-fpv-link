/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Host test of radio_claim.h: cc -std=c11 -Wall -Wextra -Werror test_radio_claim.c && ./a.out */
#define _GNU_SOURCE
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "radio_claim.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char root[128], boot[192], reg[192];

static void put(const char *path, const char *s)
{
    FILE *f = fopen(path, "w");
    fputs(s, f);
    fclose(f);
}

static void owner_dir(char *out, size_t n, const char *name)
{
    snprintf(out, n, "%s/%s", root, name);
    mkdir(out, 0755);
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/rc_test_XXXXXX");
    if (!mkdtemp(root)) return 2;
    snprintf(boot, sizeof boot, "%s/boot_id", root);
    put(boot, "1111-this-boot\n");
    rc_boot_id_path = boot;

    char analog[160], visor[160], ofdm[160], missing[160];
    owner_dir(analog, sizeof analog, "analog");
    owner_dir(visor, sizeof visor, "visor");
    owner_dir(ofdm, sizeof ofdm, "open_ofdm");
    snprintf(missing, sizeof missing, "%s/not_installed", root);

    /* registry: comments, a bad relative line and an escaping leave name are skipped */
    snprintf(reg, sizeof reg, "%s/radio-owners", root);
    char text[1024];
    snprintf(text, sizeof text, "# owners\n%s analog-leave\n%s leave\nrelative/dir x\n%s ../../etc\n%s open_ofdm-leave\n%s\n",
             analog, visor, ofdm, ofdm, missing);
    put(reg, text);
    rc_owner_t o[RC_MAX_OWNERS];
    const int n = rc_registry(reg, o, RC_MAX_OWNERS);
    CHECK(n == 4);
    CHECK(!strcmp(o[0].leave, "analog-leave") && !strcmp(o[2].dir, ofdm) && o[3].leave[0] == 0);
    CHECK(rc_registry("/nonexistent/registry", o, RC_MAX_OWNERS) == -1);

    /* nobody: free; an owner that is not installed is free */
    CHECK(rc_state(analog) == RC_FREE && rc_state(missing) == RC_FREE);
    CHECK(rc_other_holder(o, n, ofdm) == -1);

    /* OpenOFDM takes it: mark written with this boot, lock held */
    int fd = rc_take(o, n, ofdm);
    CHECK(fd >= 0);
    char mark[200];
    snprintf(mark, sizeof mark, "%s/radio", ofdm);
    char buf[64] = "";
    FILE *f = fopen(mark, "r");
    CHECK(f && fgets(buf, sizeof buf, f) && !strcmp(buf, "1111-this-boot\n"));
    if (f) fclose(f);

    /* another process sees it held; a second take by anyone fails with EBUSY */
    pid_t p = fork();
    if (p == 0) {
        int bad = 0;
        if (rc_state(ofdm) != RC_HELD) bad |= 1;
        if (rc_other_holder(o, n, visor) != 2) bad |= 2;
        errno = 0;
        if (rc_take(o, n, visor) != -1 || errno != EBUSY) bad |= 4;
        if (rc_take(o, n, ofdm) != -1 || errno != EBUSY) bad |= 8;
        _exit(bad);
    }
    int st = 0;
    waitpid(p, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);

    /* the visor side asks OpenOFDM to leave */
    CHECK(rc_ask_leave(&o[2]) == 0);
    char leave[200];
    snprintf(leave, sizeof leave, "%s/open_ofdm-leave", ofdm);
    CHECK(access(leave, F_OK) == 0);
    CHECK(rc_ask_leave(&o[3]) == -1 && errno == ENOTSUP);

    /* given back: free again, and the visor side can take it */
    rc_give_back(fd, ofdm);
    CHECK(rc_state(ofdm) == RC_FREE && access(mark, F_OK) != 0);
    fd = rc_take(o, n, visor);
    CHECK(fd >= 0);
    rc_give_back(fd, visor);

    /* a crash in this boot (lock gone, mark stays): held until restart; a mark from another boot: free */
    p = fork();
    if (p == 0) {
        rc_take(o, n, analog);
        _exit(0);                         /* dies without rc_give_back */
    }
    waitpid(p, &st, 0);
    CHECK(rc_state(analog) == RC_HELD);
    CHECK(rc_take(o, n, ofdm) == -1 && errno == EBUSY);
    put(boot, "2222-next-boot\n");
    CHECK(rc_state(analog) == RC_FREE);
    fd = rc_take(o, n, ofdm);
    CHECK(fd >= 0);
    rc_give_back(fd, ofdm);

    /* an unreadable boot ID: cannot tell, so not free */
    rc_boot_id_path = "/nonexistent/boot_id";
    CHECK(rc_state(analog) == RC_UNKNOWN);

    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    if (system(cmd) != 0) fails++;
    if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
    puts("radio_claim: all checks passed");
    return 0;
}
