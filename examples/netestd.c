/* SPDX-License-Identifier: MIT */
/* NETESTD.DLL: the 16-bit Windows DLL netest.c loads. No C run-time.
 * Imports from a module the host makes up, HOST, and from KERNEL
 * (ne_kernel). */

#define FP  __far __pascal

extern long FP HOSTADD(int a, int b);           /* by name */
extern int __far __cdecl HOSTSUM(int n, ...);   /* by ordinal, cdecl */
extern int FP HOSTMISSING(void);                /* by name, not supplied */
extern char __far HOSTCONST;                    /* by ordinal, constant */
extern unsigned FP GLOBALALLOC(unsigned flags, unsigned long size);
extern char __far * FP GLOBALLOCK(unsigned h);
extern unsigned FP GLOBALFREE(unsigned h);

void load_es(unsigned sel);
#pragma aux load_es = "mov es, ax" parm [ax];

static int calls;                               /* in DGROUP */

int FP LIBENTRY(void)
{
    calls = 0;
    return 1;
}

/* a * b + 1, through the host's HOSTADD */
long FP __export MULADD(int a, int b)
{
    calls++;
    return HOSTADD(a * b, 1);
}

int FP __export SUM3(int x, int y, int z)
{
    calls++;
    return HOSTSUM(3, x, y, z);
}

/* Sums n words at p and stores the sum in p[n]. */
int FP __export SUMBUF(int __far *p, int n)
{
    int i, s = 0;

    calls++;
    for (i = 0; i < n; i++)
        s += p[i];
    p[n] = s;
    return s;
}

unsigned FP __export CONSTVAL(void)
{
    return (unsigned)(unsigned long)(char __far *)&HOSTCONST;
}

int FP __export MISSING(void)
{
    return HOSTMISSING();
}

int FP __export CALLS(void)
{
    return calls;
}

/* A KERNEL block, freed while ES still holds it: the stub must not
 * fault popping ES. Returns the byte written and read back. */
int FP __export GLOBALS(void)
{
    unsigned h = GLOBALALLOC(0x42, 100);
    char __far *p = GLOBALLOCK(h);
    int c;

    if (!p)
        return -1;
    p[99] = 77;
    c = p[99];
    load_es(h);
    GLOBALFREE(h);
    return c;
}

/* Calls f, a callback of the host's, with three arguments. */
long FP __export CALLBACK3(long (FP *f)(int a, long b, int c))
{
    return f(1, 0x20000L, 3);
}
