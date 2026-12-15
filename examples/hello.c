/* SPDX-License-Identifier: MIT */
/* Load CKSUM.DLL, pass it a string, and print out the resulting checksum.
 * See "Calling functions" in README. */
#include <stdio.h>
#include "nehost.h"

/* SHOW(char *s, unsigned n) is imported by CKSUM.DLL from module HOST. This
 * is that routine. Parameters are pushed left-to-right, so the last one
 * comes first here, i.e. a[0] is n, a[1] the offset of s, and a[2] its
 * selector. */
static ne_u32 show(void *mod, ne_u16 *a)
{
    char s[40];

    (void)mod;
    ne_str((ne_u32)a[2] << 16 | a[1], s, sizeof s);
    printf("DLL: %s %u bytes\n", s, a[0]);
    return 0;
}

/* Import table. There are 3 words of parameters to SHOW: 2 words for the
 * far ptr to the string, plus 1 for n. */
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

    /* Read CKSUM.DLL into memory */
    f = fopen("CKSUM.DLL", "rb");
    if (f) {
        len = (ne_u32)fread(file, 1, sizeof file, f);
        fclose(f);
    }

    /* Step 1: initialize the library */
    if (ne_init() != NE_OK)
        return fail();

    /* Step 2: load the DLL, and in particular set up its imports to point to
     * our table. */
    m = ne_load(file, len, tabs);
    if (m == NULL)
        return fail();

    /* Step 3: call the DLL initialization routine. None in this case. */
    if (ne_start(m, 0, &r) != NE_OK)
        return fail();

    /* Step 4: call FLETCHER(char *p, unsigned n) in the DLL. Since the DLL
     * can't refer directly to any of our data, we allocate a selector for the
     * string to be checksummed, and pass it as selector and offset. */
    args[0] = ne_sel(text, sizeof text - 1);
    args[1] = 0;
    args[2] = sizeof text - 1;
    if (ne_call(m, ne_proc(m, "FLETCHER"), args, 3, &r) != NE_OK)
        printf("nehost: %s\n", ne_error(NULL));
    else
        printf("Fletcher-16 of \"%s\" is %04lX\n", text, r & 0xFFFF);
    ne_unsel(args[0]);

    /* Step 5: unload the DLL */
    ne_free(m);
    return 0;
}
