/* SPDX-License-Identifier: MIT */
/* NE loader, stubs, calls into 16-bit code.
 *
 * A module's 64 KB stack and its segments share one block; each segment
 * gets one 16-bit selector. Relocations are applied before code
 * descriptors are switched to code. Supported: internal references (fixed
 * and movable), imports by ordinal and by name, address types selector,
 * far pointer and offset, additive and chained records. Not supported:
 * iterated segments, OS fixups, non-resident names.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <setjmp.h>
#include "neint.h"

typedef struct seg {
    ne_u8 *mem;
    ne_u32 size;
    ne_u16 sel;
} seg;

struct ne_mod {
    void *raw;                  /* stack, then the segments */
    ne_u8 *stack;
    ne_u8 *names;               /* exports: length, name, far ptr; 0-ended */
    ne_u32 start;               /* LibEntry */
    unsigned missing;
    ne_u16 ssel, heap;
    char module[16];
    int autods, nseg;
    seg seg[1];                 /* 1..nseg */
};

/* The stub segment: nethunk.asm's 16-bit code, NE_NSTUB stubs from pool,
 * then the host's code (ne_code). */
static struct {
    ne_fn fn;                   /* NULL: free */
    void *user;
    ne_mod *owner;
    const void *key;            /* the import a stub stands for */
} stubs[NE_NSTUB];
static ne_u8 *code;
static ne_u16 codesel, pool, codelen;

static void (*entry_hook)(void);
static int errcode;
static jmp_buf jb;
static int in_call;
#if NE_TEXT
void (*ne_logf)(const char *fmt, ...);
static char err[96];
#endif

static int set_err(int code, const char *s)
{
    errcode = code;
#if NE_TEXT
    if (s && s != err)
        strncpy(err, s, sizeof err - 1);
#else
    (void)s;
#endif
    return code;
}

const char *ne_error(int *code)
{
    if (code)
        *code = errcode;
#if NE_TEXT
    return err;
#else
    return "";
#endif
}

/* 1 if the n bytes at a are the string b, ignoring case. */
static int eq(const ne_u8 *a, unsigned n, const char *b)
{
    for (; n && *b; n--)
        if (toupper(*a++) != toupper((unsigned char)*b++))
            return 0;
    return n == 0 && *b == 0;
}

/* ---- stubs ------------------------------------------------------------ */

static ne_u32 stub_far(int i)
{
    return (ne_u32)codesel << 16 | (ne_u16)(pool + i * NE_STUBLEN);
}

static ne_u32 stub_new(ne_fn fn, void *user, int words, ne_mod *owner,
                       const void *key)
{
    static const ne_u8 pas[NE_STUBLEN] = {
        0x55,                   /* push bp */
        0x8B, 0xEC,             /* mov bp, sp */
        0x1E,                   /* push ds */
        0x06,                   /* push es */
        0xB8, 0, 0,             /* mov ax, id */
        0x8D, 0x5E, 0x06,       /* lea bx, [bp + 6]: the arguments */
        0xE8, 0, 0,             /* call pascal16 */
        0x07,                   /* pop es */
        0x1F,                   /* pop ds */
        0x5D,                   /* pop bp */
        0xCA, 0, 0              /* retf 2 * words */
    };
    static const ne_u8 regs[NE_STUBLEN] = {
        0x1E,                   /* push ds */
        0x06,                   /* push es */
        0x60,                   /* pusha */
        0x8B, 0xEC,             /* mov bp, sp */
        0xB8, 0, 0,             /* mov ax, id */
        0x8B, 0xDD,             /* mov bx, bp: the frame */
        0xE8, 0, 0,             /* call common16 */
        0xD1, 0xE8,             /* shr ax, 1: CF from bit 0 */
        0x61,                   /* popa */
        0x07,                   /* pop es */
        0x1F,                   /* pop ds */
        0xCB,                   /* retf */
        0x90
    };
    ne_u8 *c;
    ne_u16 off;
    int i;

    for (i = 0; i < NE_NSTUB && stubs[i].fn; i++)
        ;
    if (i == NE_NSTUB)
        return 0;
    stubs[i].fn = fn;
    stubs[i].user = user;
    stubs[i].owner = owner;
    stubs[i].key = key;
    off = (ne_u16)(pool + i * NE_STUBLEN);
    c = code + off;
    if (words == NE_REGS) {
        memcpy(c, regs, NE_STUBLEN);
        NE_WR16(c + 11, ne_common16_off[1] - (off + 13));
    } else {
        memcpy(c, pas, NE_STUBLEN);
        NE_WR16(c + 12, ne_common16_off[0] - (off + 14));
        NE_WR16(c + 18, words == NE_CDECL ? 0 : 2 * words);
    }
    NE_WR16(c + 6, i);
    return stub_far(i);
}

ne_u32 ne_stub(ne_mod *m, ne_fn fn, void *user, int words)
{
    if (!codesel || !fn || words < 0 || words > 0xFF)
        return 0;
    return stub_new(fn, user, words, m, NULL);
}

/* An import nobody supplied. user: its name, "MODULE.NAME" or
 * "MODULE.7". */
static ne_u32 trap(void *name, ne_u16 *a)
{
#if NE_TEXT
    char s[64];

    sprintf(s, "import %.40s called, not supplied", (char *)name);
    ne_abort(s);
#else
    (void)name;
    ne_abort(NULL);
#endif
    (void)a;
    return 0;
}

/* Entries from 16-bit code. */
static ne_u32 __cdecl dispatch(ne_u32 id, ne_u8 *frame)
{
    if (ne_context.cb_ss != ne_context.stack16) {
        ne_abort(NE_T("entry from a foreign stack"));
        return 0;
    }
    if (entry_hook)
        entry_hook();
    if (id == NE_STACKLOW)
        ne_abort(NE_T("stack overflow at an import or callback"));
    else if (id >= NE_NSTUB || !stubs[id].fn)
        ne_abort(NE_T("call to a free stub"));
    else
        return stubs[id].fn(stubs[id].user, (ne_u16 *)frame);
    return 0;
}

/* ---- set-up ------------------------------------------------------------ */

int ne_init(void)
{
    ne_u16 n = (ne_u16)(ne_blob_end - ne_blob);

    if (codesel)
        return NE_OK;
    if (ne_sel_init() != NE_OK)
        return set_err(NE_EDPMI, NE_T("DPMI descriptor services missing"));
    ne_asm_init();
    ne_context.dispatch = (ne_u32)dispatch;
    pool = n;
    codelen = n + NE_NSTUB * NE_STUBLEN;
    code = (ne_u8 *)calloc(codelen, 1);
    if (code) {
        memcpy(code, ne_blob, n);
        codesel = ne_sel_alloc(code, codelen, NE_SEL_CODE);
    }
    if (!codesel)
        return set_err(NE_EDPMI, NE_T("no descriptor for the stubs"));
    ne_context.ret_off = ne_retstub_off;
    ne_context.ret_sel = codesel;
    return NE_OK;
}

void ne_hooks(void (*log)(const char *fmt, ...), void (*entry)(void))
{
#if NE_TEXT
    ne_logf = log;
#else
    (void)log;
#endif
    entry_hook = entry;
}

ne_u32 ne_code(const void *p, unsigned size)
{
    ne_u16 at = codelen;
    ne_u8 *c;

    if (!codesel || in_call || (ne_u32)codelen + size > 0x10000UL ||
        (c = (ne_u8 *)realloc(code, codelen + size)) == NULL)
        return 0;
    code = c;
    memcpy(code + at, p, size);
    codelen += (ne_u16)size;
    if (ne_sel_set(codesel, code, codelen, NE_SEL_CODE) != NE_OK)
        return 0;
    return (ne_u32)codesel << 16 | at;
}

/* ---- loader ------------------------------------------------------------ */

#define W(o)  NE_RD16(file + ne + (o))      /* NE header word */

void ne_free(ne_mod *m)
{
    int i;

    if (!m)
        return;
    for (i = 0; i < NE_NSTUB; i++) {
        if (stubs[i].owner != m)
            continue;
        if (stubs[i].fn == trap)
            free(stubs[i].user);
        memset(&stubs[i], 0, sizeof stubs[i]);
    }
    for (i = 1; i <= m->nseg; i++)
        if (m->seg[i].sel)
            ne_unsel(m->seg[i].sel);
    if (m->ssel)
        ne_unsel(m->ssel);
    free(m->raw);
    free(m->names);
    free(m);
}

/* Far pointer of entry ord (1-based), 0 if none. */
static ne_u32 entry(ne_mod *m, const ne_u8 *file, ne_u32 len, ne_u32 ne,
                    unsigned ord)
{
    ne_u32 p = ne + W(0x04), end = p + W(0x06);
    unsigned cnt, ind, size, s = 0;
    ne_u16 off = 0;

    if (end > len || ord == 0)
        return 0;
    while (p + 2 <= end && (cnt = file[p]) != 0) {
        ind = file[p + 1];
        size = ind == 0 ? 0 : ind == 0xFF ? 6 : 3;
        p += 2;
        if (ord <= cnt) {
            p += (ord - 1) * size;
            if (ind == 0 || p + size > end)
                return 0;
            if (ind == 0xFF) {          /* movable: flags, int 3fh, seg, off */
                s = file[p + 3];
                off = NE_RD16(file + p + 4);
            } else {                    /* fixed: flags, offset */
                s = ind;
                off = NE_RD16(file + p + 1);
            }
            break;
        }
        ord -= cnt;
        p += cnt * size;
    }
    if (s < 1 || s > (unsigned)m->nseg)
        return 0;
    return (ne_u32)m->seg[s].sel << 16 | off;
}

/* The names of the names table at p, without its first entry (module name
 * or description), to out as length, name, far pointer. Returns the
 * bytes; out NULL only counts. */
static ne_u32 names(ne_mod *m, const ne_u8 *file, ne_u32 len, ne_u32 ne,
                    ne_u32 p, ne_u8 *out)
{
    ne_u32 n = 0, fp;
    unsigned k;

    if (p >= len || !file[p])
        return 0;
    for (p += 3 + file[p]; p < len && (k = file[p]) != 0 && p + 3 + k <= len;
         p += 3 + k) {
        if (out) {
            out[n] = (ne_u8)k;
            memcpy(out + n + 1, file + p + 1, k);
            fp = entry(m, file, len, ne, NE_RD16(file + p + 1 + k));
            NE_WR16(out + n + 1 + k, fp);
            NE_WR16(out + n + 3 + k, fp >> 16);
        }
        n += 5 + k;
    }
    return n;
}

ne_u32 ne_proc(ne_mod *m, const char *name)
{
    const ne_u8 *p;

    for (p = m ? m->names : (const ne_u8 *)""; *p; p += 5 + *p)
        if (eq(p + 1, *p, name))
            return NE_RD32(p + 1 + *p);
    return 0;
}

static const ne_import *find(const ne_import *const *tabs, const ne_u8 *mod,
                             unsigned nmod, const ne_u8 *nm, unsigned nnm,
                             ne_u16 ord)
{
    const ne_import *e;

    for (; tabs && *tabs; tabs++)
        for (e = *tabs; e->module; e++)
            if (eq(mod, nmod, e->module) &&
                (nm ? e->name && eq(nm, nnm, e->name) : e->ordinal == ord))
                return e;
    return NULL;
}

/* Target of an import (module a, ordinal or name b): a far pointer to a
 * stub, or a constant in both words. */
static int import(ne_mod *m, const ne_u8 *file, ne_u32 len, ne_u32 ne,
                  int byname, ne_u16 a, ne_u16 b,
                  const ne_import *const *tabs, ne_u32 *out)
{
    ne_u32 imptab = ne + W(0x2A), o;
    const ne_u8 *mod, *nm = NULL;
    unsigned nmod, nnm = 0;
    const ne_import *e;
    char what[64], *s;
    int i;

    if (a < 1 || a > W(0x1E))
        return NE_EFORMAT;
    o = imptab + NE_RD16(file + ne + W(0x28) + 2 * (a - 1));
    if (o >= len || (nmod = file[o]) > 15 || o + 1 + nmod > len)
        return NE_EFORMAT;
    mod = file + o + 1;
    if (byname) {
        o = imptab + b;
        if (o >= len || (nnm = file[o]) > 40 || o + 1 + nnm > len)
            return NE_EFORMAT;
        nm = file + o + 1;
    }
    e = find(tabs, mod, nmod, nm, nnm, b);
    if (e && e->is_const) {
        *out = (ne_u32)e->value << 16 | e->value;
        return NE_OK;
    }
    if (e && e->fn) {                   /* one stub per table entry */
        for (i = 0; i < NE_NSTUB; i++)
            if (stubs[i].owner == m && stubs[i].key == e)
                break;
        *out = i < NE_NSTUB ? stub_far(i)
                            : stub_new(e->fn, m, e->words, m, e);
        return *out ? NE_OK : NE_ENOMEM;
    }
    /* a trap, one per name */
    memcpy(what, mod, nmod);
    what[nmod] = '.';
    if (nm) {
        memcpy(what + nmod + 1, nm, nnm);
        what[nmod + 1 + nnm] = 0;
    } else {
        utoa(b, what + nmod + 1, 10);
    }
    for (i = 0; i < NE_NSTUB; i++)
        if (stubs[i].owner == m && stubs[i].fn == trap &&
            strcmp((char *)stubs[i].user, what) == 0)
            break;
    if (i < NE_NSTUB) {
        *out = stub_far(i);
        return NE_OK;
    }
    if (!e) {
        NE_LOG(("nehost: import %s not supplied, trap stub\n", what));
        m->missing++;
    }
    s = (char *)malloc(strlen(what) + 1);
    *out = s ? stub_new(trap, strcpy(s, what), 0, m, NULL) : 0;
    if (!*out) {
        free(s);
        return NE_ENOMEM;
    }
    return NE_OK;
}

static ne_mod *fail(ne_mod *m, int code, const char *why)
{
    set_err(code, why);
    ne_free(m);
    return NULL;
}

ne_mod *ne_load(const void *data, ne_u32 len, const ne_import *const *tabs)
{
    const ne_u8 *file = (const ne_u8 *)data, *st, *rec;
    ne_u32 ne, segtab, res, foff, flen, size, total, a;
    unsigned shift, nseg, i, k, n;
    ne_u8 *at;
    ne_mod *m;
    seg *s;
    int rc;

    if (!codesel)
        return fail(NULL, NE_EARG, NE_T("ne_init not called"));
    if (len < 0x40 || NE_RD16(file) != 0x5A4D)
        return fail(NULL, NE_EFORMAT, NE_T("not an MZ file"));
    ne = NE_RD32(file + 0x3C);
    if (ne > len - 0x40 || NE_RD16(file + ne) != 0x454E)
        return fail(NULL, NE_EFORMAT, NE_T("no NE header"));
    if (!(W(0x0C) & 0x8000))
        return fail(NULL, NE_EFORMAT, NE_T("not a library"));
    nseg = W(0x1C);
    segtab = ne + W(0x22);
    shift = W(0x32);
    res = ne + W(0x26);
    if (nseg < 1 || nseg > 255 || shift > 15 || W(0x0E) < 1 ||
        W(0x0E) > nseg || W(0x16) > nseg ||
        segtab + 8UL * nseg > len || res >= len ||
        res + 1 + file[res] > len || ne + W(0x28) + 2UL * W(0x1E) > len)
        return fail(NULL, NE_EFORMAT, NE_T("unexpected NE header values"));
    m = (ne_mod *)calloc(1, sizeof *m + nseg * sizeof m->seg[0]);
    if (!m)
        return fail(NULL, NE_ENOMEM, NE_T("out of memory"));
    m->nseg = nseg;
    m->autods = W(0x0E);
    m->heap = W(0x10);
    n = file[res] < 15 ? file[res] : 15;
    memcpy(m->module, file + res + 1, n);

    /* 1. one block for the stack and the segments; a selector each (the
       stack's first: references go forward) */
    total = 0x10000UL;
    for (i = 1; i <= nseg; i++) {
        st = file + segtab + 8 * (i - 1);
        flen = NE_RD16(st + 2) ? NE_RD16(st + 2) : 0x10000UL;
        size = NE_RD16(st + 6) ? NE_RD16(st + 6) : 0x10000UL;
        if (flen > size)
            size = flen;
        if ((int)i == m->autods || size > 0xFFF0UL)
            size = 0x10000UL;           /* DGROUP: room for the local heap */
        m->seg[i].size = NE_ALIGN16(size);
        total += m->seg[i].size;
    }
    m->raw = calloc(total + 16, 1);
    if (!m->raw)
        return fail(m, NE_ENOMEM, NE_T("out of memory"));
    at = m->stack = (ne_u8 *)NE_ALIGN16(m->raw);
    m->ssel = ne_sel_alloc(at, 0x10000UL, NE_SEL_DATA);
    if (!m->ssel)
        return fail(m, NE_EDPMI, NE_T("no free descriptor"));
    at += 0x10000UL;
    for (i = 1; i <= nseg; i++) {
        st = file + segtab + 8 * (i - 1);
        s = &m->seg[i];
        foff = (ne_u32)NE_RD16(st) << shift;
        flen = NE_RD16(st) == 0 ? 0 :   /* no data in the file: zeros */
               NE_RD16(st + 2) ? NE_RD16(st + 2) : 0x10000UL;
        if (NE_RD16(st + 4) & 0x0008)
            return fail(m, NE_EFORMAT, NE_T("iterated segment"));
        if (foff + flen > len)
            return fail(m, NE_EFORMAT, NE_T("segment outside the file"));
        s->mem = at;
        at += s->size;
        memcpy(s->mem, file + foff, flen);
        /* data first: code is switched over after the fixups */
        s->sel = ne_sel_alloc(s->mem, s->size, NE_SEL_DATA);
        if (!s->sel)
            return fail(m, NE_EDPMI, NE_T("no free descriptor"));
    }
    m->start = (ne_u32)m->seg[W(0x16)].sel << 16 | W(0x14);  /* 0:x none */

    /* 2. exports: the resident names (exports by ordinal only, or in the
       non-resident table, are not found by ne_proc) */
    a = names(m, file, len, ne, res, NULL);
    m->names = (ne_u8 *)malloc(a + 1);
    if (!m->names)
        return fail(m, NE_ENOMEM, NE_T("out of memory"));
    names(m, file, len, ne, res, m->names);
    m->names[a] = 0;

    /* 3. relocations */
    for (i = 1; i <= nseg; i++) {
        st = file + segtab + 8 * (i - 1);
        s = &m->seg[i];
        if (!(NE_RD16(st + 4) & 0x0100) || NE_RD16(st) == 0)
            continue;
        foff = ((ne_u32)NE_RD16(st) << shift) +
               (NE_RD16(st + 2) ? NE_RD16(st + 2) : 0x10000UL);
        if (foff + 2 > len)
            goto bad;
        n = NE_RD16(file + foff);
        rec = file + foff + 2;
        if (foff + 2 + 8UL * n > len)
            goto bad;
        for (k = 0; k < n; k++, rec += 8) {
            ne_u8 type = rec[0], rt = rec[1];
            ne_u16 so = NE_RD16(rec + 2), x = NE_RD16(rec + 4),
                   y = NE_RD16(rec + 6), sel, off, nxt;
            ne_u32 t = 0;
            int add = rt & 4, guard = 0;

            switch (rt & 3) {
            case 0:                     /* internal reference */
                if ((x & 0xFF) == 0xFF)
                    t = entry(m, file, len, ne, y);
                else if ((x & 0xFF) >= 1 && (x & 0xFF) <= nseg)
                    t = (ne_u32)m->seg[x & 0xFF].sel << 16 | y;
                if (!t)
                    goto bad;
                break;
            case 1:                     /* import by ordinal */
            case 2:                     /* import by name */
                rc = import(m, file, len, ne, (rt & 3) == 2, x, y, tabs, &t);
                if (rc == NE_ENOMEM)
                    return fail(m, rc, NE_T("no free stub"));
                if (rc != NE_OK)
                    goto bad;
                break;
            default:
                goto unsup;
            }
            sel = (ne_u16)(t >> 16);
            off = (ne_u16)t;
            for (;;) {
                if ((ne_u32)so + (type == 3 ? 4 : 2) > s->size ||
                    ++guard > 4096)
                    goto bad;
                nxt = NE_RD16(s->mem + so);
                switch (type) {
                case 2:                 /* selector */
                    NE_WR16(s->mem + so, add ? nxt + sel : sel);
                    break;
                case 3:                 /* far pointer */
                    NE_WR16(s->mem + so, add ? nxt + off : off);
                    NE_WR16(s->mem + so + 2, sel);
                    break;
                case 5:                 /* offset */
                    NE_WR16(s->mem + so, add ? nxt + off : off);
                    break;
                default:
                    goto unsup;
                }
                if (add || nxt == 0xFFFF)
                    break;
                so = nxt;
            }
        }
    }

    /* 4. code segments become code: 16-bit, readable, DPL = CPL */
    for (i = 1; i <= nseg; i++) {
        s = &m->seg[i];
        if (!(NE_RD16(file + segtab + 8 * (i - 1) + 4) & 0x0001) &&
            ne_sel_set(s->sel, s->mem, s->size, NE_SEL_CODE) != NE_OK)
            return fail(m, NE_EDPMI, NE_T("cannot make code descriptor"));
    }
    return m;

bad:
    return fail(m, NE_EFORMAT, NE_T("bad relocation record"));
unsup:
    return fail(m, NE_EFORMAT, NE_T("unsupported relocation"));
}

const char *ne_name(ne_mod *m, unsigned *missing)
{
    if (missing)
        *missing = m ? m->missing : 0;
    return m ? m->module : "";
}

void *ne_seg(ne_mod *m, int n, ne_u16 *sel, ne_u32 *size)
{
    seg *s;

    if (m && n == 0)
        n = m->autods;
    if (!m || n < 1 || n > m->nseg)
        return NULL;
    s = &m->seg[n];
    if (sel)
        *sel = s->sel;
    if (size)
        *size = s->size;
    return s->mem;
}

/* ---- calls ------------------------------------------------------------- */

int ne_run(ne_u16 ssel, ne_u8 *stack, ne_regs *r, ne_u32 *dxax)
{
    ne_u32 v;

    if (ne_context.depth || in_call)
        return set_err(NE_EBUSY, NE_T("nested call into 16-bit code"));
    ne_context.stack16 = ssel;
    ne_context.stack16_top = NE_STACKTOP;
    ne_context.stack16_flat = (ne_u32)stack;
    if (setjmp(jb)) {
        in_call = 0;
        ne_context.depth = 0;
        return NE_EABORT;
    }
    in_call = 1;
    v = ne_call16(r);
    in_call = 0;
    if (dxax)
        *dxax = v;
    return NE_OK;
}

int ne_start(ne_mod *m, ne_u32 cmdline, ne_u32 *dxax)
{
    ne_regs r;

    if (!m)
        return NE_EARG;
    if (!(m->start >> 16)) {            /* no LibEntry: as if it said 1 */
        if (dxax)
            *dxax = 1;
        return NE_OK;
    }
    memset(&r, 0, sizeof r);
    r.tgt_sel = (ne_u16)(m->start >> 16);
    r.tgt_off = (ne_u16)m->start;
    r.ds = r.di = m->seg[m->autods].sel;
    r.cx = m->heap;
    r.es = (ne_u16)(cmdline >> 16);
    r.si = (ne_u16)cmdline;
    return ne_run(m->ssel, m->stack, &r, dxax);
}

int ne_call(ne_mod *m, ne_u32 proc, const ne_u16 *args, int n, ne_u32 *dxax)
{
    ne_regs r;

    if (!m || !proc || n < 0 || n > NE_MAXARGS)
        return NE_EARG;
    memset(&r, 0, sizeof r);
    r.tgt_off = (ne_u16)proc;
    r.tgt_sel = (ne_u16)(proc >> 16);
    r.ds = r.es = m->seg[m->autods].sel;
    r.nargs = (ne_u16)n;
    memcpy(r.args, args, n * 2);
    return ne_run(m->ssel, m->stack, &r, dxax);
}

void ne_abort(const char *why)
{
    set_err(NE_EABORT, why);
    if (in_call)
        longjmp(jb, 1);
}
