/* SPDX-License-Identifier: MIT */
/* KERNEL and USER imports for DLLs that mostly compute: global memory,
 * files, version, DOS3CALL, wsprintf, the fatal exits. Arguments are
 * pascal (last first); far pointers are offset, then selector.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <i86.h>
#include "neint.h"

#define A32(a, n)   ((ne_u32)(a)[n] | (ne_u32)(a)[(n) + 1] << 16)

/* ---- global memory: one selector per block, handle = selector -------- */
#define MAXG 8
static struct { ne_u16 sel; void *raw; ne_u32 size; } gblk[MAXG];

static int g_find(ne_u16 h)
{
    int i;
    for (i = 0; i < MAXG; i++)
        if (gblk[i].sel && gblk[i].sel == h)
            return i;
    return -1;
}

static void g_free(int i)
{
    ne_unsel(gblk[i].sel);
    free(gblk[i].raw);
    gblk[i].sel = 0;
    gblk[i].raw = NULL;
}

static ne_u32 k_globalalloc(void *u, ne_u16 *a)     /* (flags, dword size) */
{
    ne_u32 size = A32(a, 0);
    ne_u8 *p;
    int i;

    (void)u;
    if (size == 0)
        size = 16;
    for (i = 0; i < MAXG && gblk[i].sel; i++)
        ;
    if (size > 0x10000UL || i == MAXG ||
        (gblk[i].raw = malloc(size + 16)) == NULL) {
        NE_LOG(("nehost: GlobalAlloc %04X %lu failed\n", a[2], A32(a, 0)));
        return 0;
    }
    p = (ne_u8 *)NE_ALIGN16(gblk[i].raw);
    memset(p, 0, size);             /* Windows zero-fills when asked */
    gblk[i].sel = ne_sel_alloc(p, size, NE_SEL_DATA);
    if (!gblk[i].sel) {
        free(gblk[i].raw);
        gblk[i].raw = NULL;
        return 0;
    }
    gblk[i].size = size;
    NE_LOG(("nehost: GlobalAlloc %04X %lu -> %04X\n", a[2], A32(a, 0),
            gblk[i].sel));
    return gblk[i].sel;
}

static ne_u32 k_globalrealloc(void *u, ne_u16 *a)   /* (h, size, flags) */
{
    (void)u; (void)a;
    NE_LOG(("nehost: GlobalReAlloc %04X %lu refused\n", a[3], A32(a, 1)));
    return 0;
}

static ne_u32 k_globalfree(void *u, ne_u16 *a)
{
    int i = g_find(a[0]);

    (void)u;
    if (i < 0)
        return a[0];
    g_free(i);
    return 0;
}

static ne_u32 k_globallock(void *u, ne_u16 *a)
{
    (void)u;
    return g_find(a[0]) >= 0 ? (ne_u32)a[0] << 16 : 0;
}

static ne_u32 k_globalsize(void *u, ne_u16 *a)
{
    int i = g_find(a[0]);

    (void)u;
    return i >= 0 ? gblk[i].size : 0;
}

/* ---- files: DLL handle = 5 + slot ------------------------------------ */
#define MAXF 6
static int fh[MAXF] = { -1, -1, -1, -1, -1, -1 };

static int (*f_open)(const char *);
static long (*f_read)(int, void *, unsigned);
static void (*f_close)(int);

void ne_kernel_files(int (*o)(const char *), long (*r)(int, void *, unsigned),
                     void (*c)(int))
{
    f_open = o;
    f_read = r;
    f_close = c;
}

static int f_slot(ne_u16 h)
{
    int i = (int)(short)h - 5;
    return (i >= 0 && i < MAXF && fh[i] >= 0) ? i : -1;
}

static ne_u32 k_lopen(void *u, ne_u16 *a)          /* (far path, mode) */
{
    char path[80];
    int i, h;

    (void)u;
    if (ne_str(A32(a, 1), path, sizeof path) < 0)
        return 0xFFFF;
    for (i = 0; i < MAXF && fh[i] >= 0; i++)
        ;
    if (i == MAXF || !f_open) {
        NE_LOG(("nehost: _lopen %s: no file hook or too many files\n", path));
        return 0xFFFF;
    }
    h = f_open(path);
    NE_LOG(("nehost: _lopen %s -> %d\n", path, h));
    if (h < 0)
        return 0xFFFF;
    fh[i] = h;
    return 5 + i;
}

static ne_u32 k_lread(void *u, ne_u16 *a)          /* (h, far buf, count) */
{
    int k = f_slot(a[3]);
    void *buf = ne_ptr(A32(a, 1), a[0]);
    long got;

    (void)u;
    if (k < 0 || !buf)
        return 0xFFFF;
    got = f_read(fh[k], buf, a[0]);
    return got < 0 ? 0xFFFF : (ne_u32)got;
}

static ne_u32 k_lclose(void *u, ne_u16 *a)
{
    int k = f_slot(a[0]);

    (void)u;
    if (k < 0)
        return 0xFFFF;
    f_close(fh[k]);
    fh[k] = -1;
    return 0;
}

void ne_kernel_reset(void)
{
    int i;

    for (i = 0; i < MAXF; i++) {
        if (fh[i] >= 0)
            f_close(fh[i]);
        fh[i] = -1;
    }
    for (i = 0; i < MAXG; i++)
        if (gblk[i].sel)
            g_free(i);
}

/* ---- wsprintf (%s takes a far pointer) ------------------------------- */
static int w_printf(ne_u8 *out, ne_u32 outmax, const char *fmt,
                    const ne_u8 *va, const ne_u8 *vaend)
{
    ne_u32 n = 0;
    char num[16], tmp[260];

#define PUT(c) do { if (n + 1 < outmax) out[n] = (ne_u8)(c); n++; } while (0)
    while (*fmt) {
        int left = 0, zero = 0, width = 0, prec = -1, lng = 0, neg = 0;
        const char *s = num;
        int len, i;
        ne_u32 v;

        if (*fmt != '%') {
            PUT(*fmt++);
            continue;
        }
        fmt++;
        if (*fmt == '%') {
            PUT('%');
            fmt++;
            continue;
        }
        if (*fmt == '-') { left = 1; fmt++; }
        if (*fmt == '0') { zero = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        if (*fmt == '.') {
            prec = 0;
            fmt++;
            while (*fmt >= '0' && *fmt <= '9')
                prec = prec * 10 + (*fmt++ - '0');
        }
        if (*fmt == 'l' || *fmt == 'L') { lng = 1; fmt++; }
        if (va + (lng ? 4 : 2) > vaend)
            break;
        switch (*fmt) {
        case 'd': case 'i': case 'u': case 'x': case 'X': {
            const char *dig = (*fmt == 'X') ? "0123456789ABCDEF"
                                            : "0123456789abcdef";
            unsigned base = (*fmt == 'x' || *fmt == 'X') ? 16 : 10;
            if (lng) { v = NE_RD32(va); va += 4; }
            else {
                v = NE_RD16(va); va += 2;
                if (*fmt == 'd' || *fmt == 'i') v = (ne_u32)(long)(short)v;
            }
            if ((*fmt == 'd' || *fmt == 'i') && (long)v < 0) {
                neg = 1;
                v = (ne_u32)-(long)v;
            }
            i = sizeof num;
            num[--i] = 0;
            do { num[--i] = dig[v % base]; v /= base; } while (v);
            if (neg) num[--i] = '-';
            s = num + i;
            break;
        }
        case 'c':
            num[0] = (char)NE_RD16(va);
            num[1] = 0;
            va += 2;
            s = num;
            break;
        case 's':
            if (va + 4 > vaend) { s = ""; break; }
            if (ne_str(NE_RD32(va), tmp, sizeof tmp) < 0)
                strcpy(tmp, "(bad)");
            va += 4;
            s = tmp;
            break;
        default:
            s = "";
            break;
        }
        if (*fmt)
            fmt++;
        len = (int)strlen(s);
        if (prec >= 0 && s == tmp && len > prec)
            len = prec;
        if (!left)
            for (i = len; i < width; i++) PUT(zero ? '0' : ' ');
        for (i = 0; i < len; i++) PUT(s[i]);
        if (left)
            for (i = len; i < width; i++) PUT(' ');
    }
    if (outmax)
        out[n < outmax ? n : outmax - 1] = 0;
#undef PUT
    return (int)(n < outmax ? n : outmax - 1);
}

static ne_u32 u_wsprintf(void *u, ne_u16 *a)    /* cdecl (buf, fmt, ...) */
{
    char fmt[128];
    ne_u8 *out = (ne_u8 *)ne_ptr(A32(a, 0), 1);
    ne_u32 room;

    (void)u;
    if (!out || ne_str(A32(a, 2), fmt, sizeof fmt) < 0)
        return 0;
    for (room = 1; room < 256 && ne_ptr(A32(a, 0), room + 1); room++)
        ;
    /* variable arguments: up to 64 bytes of the 16-bit stack */
    return (ne_u32)w_printf(out, room, fmt, (ne_u8 *)a + 8,
                            (ne_u8 *)a + 8 + 64);
}

/* ---- the rest -------------------------------------------------------- */

static ne_u32 k_dos3call(void *u, ne_u16 *a)
{
    ne_regs16 *f = (ne_regs16 *)a;
    union REGS r;

    (void)u;
    switch (f->ax >> 8) {
    case 0x30:                  /* DOS version */
        memset(&r, 0, sizeof r);
        r.w.ax = 0x3000;
        int386(0x21, &r, &r);
        f->ax = r.w.ax;
        f->bx = r.w.bx;
        f->cx = r.w.cx;
        return 0;
    case 0x25:                  /* set vector: refused quietly */
        NE_LOG(("nehost: DOS3CALL set vector %02X to %04X:%04X ignored\n",
                f->ax & 0xFF, f->ds, f->dx));
        return 0;
    case 0x35:                  /* get vector */
        f->es = 0;
        f->bx = 0;
        return 0;
    default:
        NE_LOG(("nehost: DOS3CALL AX=%04X not supported\n", f->ax));
        f->ax = 1;
        return 1;               /* carry */
    }
}

/* Windows 3.10 on DOS 5.0 */
static ne_u32 k_getversion(void *u, ne_u16 *a)
{
    (void)u; (void)a;
    return 0x05000A03UL;
}

static ne_u32 k_localinit(void *u, ne_u16 *a)      /* (seg, start, end) */
{
    (void)u; (void)a;
    NE_LOG(("nehost: LocalInit %04X %04X %04X\n", a[2], a[1], a[0]));
    return 1;
}

static ne_u32 k_arg0(void *u, ne_u16 *a) { (void)u; return a[0]; }
static ne_u32 k_one(void *u, ne_u16 *a) { (void)u; (void)a; return 1; }
static ne_u32 k_zero(void *u, ne_u16 *a) { (void)u; (void)a; return 0; }

static ne_u32 k_fatalexit(void *u, ne_u16 *a)
{
#if NE_TEXT
    char s[24];

    sprintf(s, "FatalExit(%d)", (short)a[0]);
    ne_abort(s);
#else
    ne_abort(NULL);
#endif
    (void)u; (void)a;
    return 0;
}

static ne_u32 k_fatalappexit(void *u, ne_u16 *a)   /* (action, far msg) */
{
#if NE_TEXT
    char s[80] = "FatalAppExit: ";

    if (ne_str(A32(a, 0), s + 14, sizeof s - 14) < 0)
        s[14] = 0;
    ne_abort(s);
#else
    ne_abort(NULL);
#endif
    (void)u; (void)a;
    return 0;
}

static ne_import tab[] = {
    { "KERNEL", "FATALEXIT",       1, 1, 0, 0, k_fatalexit },
    { "KERNEL", "GETVERSION",      3, 0, 0, 0, k_getversion },
    { "KERNEL", "LOCALINIT",       4, 3, 0, 0, k_localinit },
    { "KERNEL", "GLOBALALLOC",    15, 3, 0, 0, k_globalalloc },
    { "KERNEL", "GLOBALREALLOC",  16, 4, 0, 0, k_globalrealloc },
    { "KERNEL", "GLOBALFREE",     17, 1, 0, 0, k_globalfree },
    { "KERNEL", "GLOBALLOCK",     18, 1, 0, 0, k_globallock },
    { "KERNEL", "GLOBALUNLOCK",   19, 1, 0, 0, k_zero },
    { "KERNEL", "GLOBALSIZE",     20, 1, 0, 0, k_globalsize },
    { "KERNEL", "LOCKSEGMENT",    23, 1, 0, 0, k_arg0 },
    { "KERNEL", "GETMODULEUSAGE", 48, 1, 0, 0, k_one },
    { "KERNEL", "_LCLOSE",        81, 1, 0, 0, k_lclose },
    { "KERNEL", "_LREAD",         82, 4, 0, 0, k_lread },
    { "KERNEL", "_LOPEN",         85, 3, 0, 0, k_lopen },
    { "KERNEL", "DOS3CALL",      102, NE_REGS, 0, 0, k_dos3call },
    { "KERNEL", "__AHSHIFT",     113, 0, 1, 3, NULL },
    { "KERNEL", "__AHINCR",      114, 0, 1, 0, NULL },     /* ne_kernel */
    { "KERNEL", "FATALAPPEXIT",  137, 3, 0, 0, k_fatalappexit },
    /* protected mode, 386, enhanced mode, coprocessor: the C start-up
       then uses DOS3CALL and does not hook INT 0 */
    { "KERNEL", "__WINFLAGS",    178, 0, 1, 0x0425, NULL },
    { "USER",   "_WSPRINTF",     420, NE_CDECL, 0, 0, u_wsprintf },
    { NULL }
};

const ne_import *ne_kernel(void)
{
    tab[16].value = ne_sel_incr();
    return tab;
}
