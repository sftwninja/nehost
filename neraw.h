/* SPDX-License-Identifier: MIT */
/* nehost: calls into 16-bit code that is not in an NE file (neraw.c).
 * For tests of the thunk; a host that only loads DLLs does not need it. */
#ifndef NERAW_H
#define NERAW_H

#include "nehost.h"

/* proc (from ne_code) with DS = ES = ds, on a stack of its own. */
int ne_callds(ne_u32 proc, ne_u16 ds, const ne_u16 *args, int n,
              ne_u32 *dxax);

#endif
