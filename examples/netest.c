/* SPDX-License-Identifier: MIT */
/* NETEST.EXE: loads NETESTD.DLL (netestd.c) from the current directory and
 * calls each of its exports. Prints one line per check; exit code 0 if
 * all pass. */
#include <stdio.h>
#include <stdlib.h>
#include "nehost.h"

static int fails;

static void check(const char *what, int ok)
{
    printf("%-44s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok)
        fails++;
}

/* HOSTADD(a, b), pascal: b is first in args */
static ne_u32 hostadd(void *u, ne_u16 *a)
{
    (void)u;
    return (ne_u32)(long)((short)a[1] + (short)a[0]);
}

static ne_u32 hostadd_abort(void *u, ne_u16 *a)
{
    (void)u; (void)a;
    ne_abort("stopped by the host");
    return 0;
}

/* HOSTSUM(n, ...), cdecl: n is first in args */
static ne_u32 hostsum(void *u, ne_u16 *a)
{
    int i, s = 0;

    (void)u;
    for (i = 0; i < (short)a[0]; i++)
        s += (short)a[1 + i];
    return (ne_u16)s;
}

static ne_import imp[] = {
    { "HOST", "HOSTADD", 0, 2, 0, 0, hostadd },
    { "HOST", NULL, 7, NE_CDECL, 0, 0, hostsum },
    { "HOST", NULL, 9, 0, 1, 0x1234, NULL },
    { NULL }
};
static const ne_import *tabs[] = { imp, NULL, NULL };   /* ne_kernel() */

/* f(a, b, c), pascal: c is first in args, then b low and high */
static ne_u32 callback3(void *u, ne_u16 *a)
{
    (void)u;
    return a[3] + ((ne_u32)a[2] << 16 | a[1]) + a[0];
}

/* mov ax, 4321h; xor dx, dx; retf */
static const ne_u8 code16[] = { 0xB8, 0x21, 0x43, 0x31, 0xD2, 0xCB };

static ne_u32 call(ne_mod *m, const char *name, const ne_u16 *args, int n,
                   int *rc)
{
    ne_u32 r = 0;

    *rc = ne_call(m, ne_proc(m, name), args, n, &r);
    return r;
}

int main(void)
{
    static ne_u16 buf[4] = { 10, 20, 30, 0 };
    char *file;
    long len;
    FILE *f;
    ne_mod *m;
    ne_u16 args[3], sel;
    unsigned missing;
    ne_u32 r;
    int rc, i;

    f = fopen("NETESTD.DLL", "rb");
    if (!f || fseek(f, 0, SEEK_END) || (len = ftell(f)) <= 0 ||
        (file = malloc(len)) == NULL || fseek(f, 0, SEEK_SET) ||
        fread(file, 1, len, f) != (size_t)len) {
        printf("cannot read NETESTD.DLL\n");
        return 1;
    }
    fclose(f);
    if (ne_init() != NE_OK) {
        printf("ne_init: %s\n", ne_error(NULL));
        return 1;
    }
    tabs[1] = ne_kernel();

    m = ne_load(file, len, tabs);
    check("load", m != NULL);
    if (!m)
        return 1;
    ne_name(m, &missing);
    check("one import missing (HOSTMISSING)", missing == 1);
    check("LibEntry returns 1", ne_start(m, 0, &r) == NE_OK && r == 1);

    args[0] = 6;
    args[1] = 7;
    r = call(m, "MULADD", args, 2, &rc);
    check("MULADD(6, 7) = 43, import by name", rc == NE_OK && r == 43);

    args[0] = 1;
    args[1] = 2;
    args[2] = 3;
    r = call(m, "SUM3", args, 3, &rc);
    check("SUM3(1, 2, 3) = 6, cdecl import", rc == NE_OK && (ne_u16)r == 6);

    r = call(m, "CONSTVAL", NULL, 0, &rc);
    check("constant import", rc == NE_OK && (ne_u16)r == 0x1234);

    sel = ne_sel(buf, sizeof buf);
    args[0] = sel;
    args[1] = 0;
    args[2] = 3;
    r = call(m, "SUMBUF", args, 3, &rc);
    check("far pointer both ways", rc == NE_OK && (ne_u16)r == 60 &&
          buf[3] == 60 && ne_ptr((ne_u32)sel << 16 | 6, 2) == &buf[3]);
    ne_unsel(sel);

    r = call(m, "GLOBALS", NULL, 0, &rc);
    check("KERNEL block, freed while in ES", rc == NE_OK && r == 77);

    r = ne_stub(m, callback3, NULL, 4);
    args[0] = (ne_u16)(r >> 16);
    args[1] = (ne_u16)r;
    r = call(m, "CALLBACK3", args, 2, &rc);
    check("callback f(1, 0x20000, 3) (ne_stub)", rc == NE_OK && r == 0x20004UL);

    r = call(m, "MISSING", NULL, 0, &rc);
    check("missing import: NE_EABORT", rc == NE_EABORT);
    r = call(m, "CALLS", NULL, 0, &rc);
    check("calls after the trap", rc == NE_OK && (ne_u16)r == 3);
    check("unknown export", ne_proc(m, "NOSUCH") == 0);
    check("host code (ne_code)", ne_call(m, ne_code(code16, sizeof code16),
                                         NULL, 0, &r) == NE_OK && r == 0x4321);
    ne_free(m);

    imp[0].fn = hostadd_abort;
    m = ne_load(file, len, tabs);
    args[0] = 6;
    args[1] = 7;
    if (m)
        ne_start(m, 0, &r);
    r = call(m, "MULADD", args, 2, &rc);
    check("import stops the guest: NE_EABORT", m && rc == NE_EABORT);
    ne_free(m);
    imp[0].fn = hostadd;

    /* selectors and stubs come back: more loads than either table holds */
    for (i = 0; i < 100; i++) {
        m = ne_load(file, len, tabs);
        if (!m || ne_start(m, 0, &r) != NE_OK)
            break;
        ne_free(m);
    }
    check("100 loads and frees", i == 100);

    printf("%s\n", fails ? "FAIL" : "PASS");
    return fails ? 2 : 0;
}
