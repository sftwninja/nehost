/* SPDX-License-Identifier: MIT */
/* DPMI descriptors over flat memory, and far pointer to flat pointer.
 *
 * The DLL sees sel:0000, the host a pointer to the same bytes. DOS/32A
 * gives GDT selectors at CPL 0, CauseWay LDT selectors at CPL 3: the DPL
 * comes from CS & 3 and nothing assumes a table or an order.
 */
#include <string.h>
#include <i86.h>
#include "neint.h"

#define MAXSEL 64

static struct {
    ne_u16 sel;
    ne_u8 *base;
    ne_u32 size;
} tab[MAXSEL];
static int ntab;
static ne_u16 dpl, incr;
static ne_u32 ds_base;

static unsigned short get_cs(void);
#pragma aux get_cs = "mov ax, cs" value [ax];
static unsigned short get_ds(void);
#pragma aux get_ds = "mov ax, ds" value [ax];

static union REGS r;                /* of the last INT 31h */

/* DPMI function ax; 0, or -1 if it failed. */
static int dpmi(ne_u16 ax, ne_u16 bx, ne_u16 cx, ne_u16 dx)
{
    memset(&r, 0, sizeof r);
    r.x.eax = ax;
    r.x.ebx = bx;
    r.x.ecx = cx;
    r.x.edx = dx;
    int386(0x31, &r, &r);
    return r.x.cflag ? -1 : 0;
}

static int find(ne_u16 sel)
{
    int i;

    for (i = 0; i < ntab; i++)
        if (tab[i].sel == sel)
            return i;
    return -1;
}

int ne_sel_init(void)
{
    dpl = (ne_u16)(get_cs() & 3);
    if (dpmi(0x0006, get_ds(), 0, 0))           /* DS base */
        return NE_EDPMI;
    ds_base = (r.x.ecx & 0xFFFF) << 16 | (r.x.edx & 0xFFFF);
    if (dpmi(0x0003, 0, 0, 0))                  /* selector increment */
        return NE_EDPMI;
    incr = r.w.ax;
    return NE_OK;
}

ne_u16 ne_sel_incr(void) { return incr; }

int ne_sel_set(ne_u16 sel, void *p, ne_u32 size, int kind)
{
    ne_u32 lin = ds_base + (ne_u32)p;
    int i;

    if (size == 0 || size > 0x10000UL)
        return NE_EARG;
    /* base, then rights before limit: byte-granular, 16-bit (CH = 0) */
    if (dpmi(0x0007, sel, (ne_u16)(lin >> 16), (ne_u16)lin) ||
        dpmi(0x0009, sel, (kind == NE_SEL_CODE ? 0x9A : 0x92) | dpl << 5, 0) ||
        dpmi(0x0008, sel, 0, (ne_u16)(size - 1)))
        return NE_EDPMI;
    if ((i = find(sel)) >= 0) {
        tab[i].base = (ne_u8 *)p;
        tab[i].size = size;
    }
    return NE_OK;
}

ne_u16 ne_sel_alloc(void *p, ne_u32 size, int kind)
{
    ne_u16 sel;

    if (ntab >= MAXSEL || dpmi(0x0000, 0, 1, 0)) {
        NE_LOG(("nehost: no selector (%d in use)\n", ntab));
        return 0;
    }
    sel = r.w.ax;
    tab[ntab].sel = sel;
    tab[ntab].base = (ne_u8 *)p;
    tab[ntab].size = size;
    ntab++;
    if (ne_sel_set(sel, p, size, kind) != NE_OK) {
        NE_LOG(("nehost: cannot set up selector %04X\n", sel));
        ne_unsel(sel);
        return 0;
    }
    return sel;
}

void ne_unsel(ne_u16 sel)
{
    int i = find(sel);

    if (i < 0)
        return;
    tab[i] = tab[--ntab];
    if (dpmi(0x0001, sel, 0, 0))
        NE_LOG(("nehost: DPMI 0001h failed for %04X\n", sel));
}

ne_u16 ne_sel(void *p, ne_u32 size)
{
    return ne_sel_alloc(p, size, NE_SEL_DATA);
}

void *ne_ptr(ne_u32 farp, ne_u32 len)
{
    ne_u16 off = (ne_u16)farp;
    int i = find((ne_u16)(farp >> 16));

    if (i < 0 || (ne_u32)off + len > tab[i].size)
        return NULL;
    return tab[i].base + off;
}

int ne_str(ne_u32 farp, char *out, unsigned size)
{
    ne_u16 off = (ne_u16)farp;
    unsigned n = 0;
    int i = find((ne_u16)(farp >> 16));

    if (i < 0 || size == 0)
        return NE_EARG;
    while (n + 1 < size && (ne_u32)off + n < tab[i].size &&
           tab[i].base[off + n])
        n++;
    memcpy(out, tab[i].base + off, n);
    out[n] = 0;
    return (int)n;
}
