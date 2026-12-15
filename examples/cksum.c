/* SPDX-License-Identifier: MIT */
/* CKSUM.DLL is loaded by HELLO.EXE (see hello.c).
 *
 * It contains no C run-time library code, and hence no LibEntry routine. So
 * all that is in the .DLL file is the code below. One routine, SHOW, is
 * imported from HOST. There is no HOST module in Windows; it is provided by
 * HELLO.EXE, via an entry in its import table. */

#define FP  __far __pascal

extern void FP SHOW(const char __far *s, unsigned n);

/* Calculate Fletcher-16 checksum over n bytes starting at p */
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
