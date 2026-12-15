/* SPDX-License-Identifier: MIT */
/* CKSUM.DLL is the 16-bit Windows DLL that hello.c loads.
 *
 * It is built without the C run-time and has no LibEntry, so the file
 * holds nothing but the code below. It imports one function, SHOW, from
 * a module named HOST. No such Windows module exists: the host program
 * supplies it through its import table. */

#define FP  __far __pascal

extern void FP SHOW(const char __far *s, unsigned n);

/* Returns the Fletcher-16 checksum of the n bytes at p. */
unsigned FP __export FLETCHER(const unsigned char __far *p, unsigned n)
{
    unsigned a = 0, b = 0;

    SHOW("summing", n);
    while (n--) {
        a = (a + *p++) % 255;
        b = (b + a) % 255;
    }
    return b << 8 | a;
}
