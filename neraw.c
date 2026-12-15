/* SPDX-License-Identifier: MIT */
/* ne_callds (neraw.h): a call without a module. */
#include <stdlib.h>
#include <string.h>
#include "neraw.h"
#include "neint.h"

int ne_callds(ne_u32 proc, ne_u16 ds, const ne_u16 *args, int n,
              ne_u32 *dxax)
{
    static ne_u8 *stack;
    static ne_u16 ssel;
    ne_regs r;

    if (!proc || n < 0 || n > NE_MAXARGS)
        return NE_EARG;
    if (!ssel) {
        if (!stack && (stack = (ne_u8 *)malloc(0x10000UL + 16)) == NULL)
            return NE_ENOMEM;
        stack = (ne_u8 *)NE_ALIGN16(stack);
        if ((ssel = ne_sel_alloc(stack, 0x10000UL, NE_SEL_DATA)) == 0)
            return NE_EDPMI;
    }
    memset(&r, 0, sizeof r);
    r.tgt_off = (ne_u16)proc;
    r.tgt_sel = (ne_u16)(proc >> 16);
    r.ds = r.es = ds;
    r.nargs = (ne_u16)n;
    memcpy(r.args, args, n * 2);
    return ne_run(ssel, stack, &r, dxax);
}
