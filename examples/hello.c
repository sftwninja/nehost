/* SPDX-License-Identifier: MIT */
/* HELLO.EXE loads CKSUM.DLL (see cksum.c), lends it a string and prints
 * the checksum the DLL computes. See "Usage" in the README. */
#include <stdio.h>
#include "nehost.h"

/* The DLL imports SHOW(s, n) from a module called HOST, and this is it.
 * The arguments arrive last one first: a[0] is n, a[1] is the offset of
 * s and a[2] is its selector. */
static ne_u32 show(void *mod, ne_u16 *a)
{
    char s[40];

    (void)mod;
    ne_str((ne_u32)a[2] << 16 | a[1], s, sizeof s);
    printf("DLL: %s %u bytes\n", s, a[0]);
    return 0;
}

/* The import table. SHOW takes 3 argument words: a far pointer is two
 * words and n is one. */
static const ne_import host[] = {
    { "HOST", "SHOW", 0, 3, 0, 0, show },
    { NULL }
};
static const ne_import *const tabs[] = { host, NULL };

static int fail(void)
{
    printf("nehost: %s\n", ne_error(NULL));
    return 1;
}

int main(void)
{
    static char file[4096];
    static char text[] = "Hello from 32-bit DOS";
    FILE *f;
    ne_u32 len = 0;
    ne_u32 r;
    ne_u16 args[3];
    ne_mod *m;

    /* Read the DLL into memory. */
    f = fopen("CKSUM.DLL", "rb");
    if (f) {
        len = (ne_u32)fread(file, 1, sizeof file, f);
        fclose(f);
    }

    /* 1. Set up the library. */
    if (ne_init() != NE_OK)
        return fail();

    /* 2. Load the DLL with our import table. */
    m = ne_load(file, len, tabs);
    if (m == NULL)
        return fail();

    /* 3. Run the DLL's start-up code. This DLL has none, so it's a no-op. */
    if (ne_start(m, 0, &r) != NE_OK)
        return fail();

    /* 4. Call FLETCHER(p, n). The DLL can't see our memory, so lend it
     * the string through a selector. The far pointer p is passed as
     * selector, then offset. */
    args[0] = ne_sel(text, sizeof text - 1);
    args[1] = 0;
    args[2] = sizeof text - 1;
    if (ne_call(m, ne_proc(m, "FLETCHER"), args, 3, &r) != NE_OK)
        printf("nehost: %s\n", ne_error(NULL));
    else
        printf("Fletcher-16 of \"%s\": %04lX\n", text, r & 0xFFFF);
    ne_unsel(args[0]);

    /* 5. Unload the DLL. */
    ne_free(m);
    return 0;
}
