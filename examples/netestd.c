/* SPDX-License-Identifier: MIT */
/* NETESTD.DLL is the 16-bit DLL loaded by NETEST.EXE. It imports various
 * functions from HOST, a fictitious module supplied by the host program,
 * and from KERNEL, via ne_kernel. */

#define FP  __far __pascal

/* imported by name */
extern long FP HOSTADD(int a, int b);
/* imported by ordinal, called with C convention */
extern int __far __cdecl HOSTSUM(int n, ...);
/* imported by name, but not supplied */
extern int FP HOSTMISSING(void);
/* imported by ordinal, constant */
extern char __far HOSTCONST;
extern unsigned FP GLOBALALLOC(unsigned flags, unsigned long size);
extern char __far * FP GLOBALLOCK(unsigned h);
extern unsigned FP GLOBALFREE(unsigned h);

void load_es(unsigned sel);
#pragma aux load_es = "mov es, ax" parm [ax];

static int calls;                               /* counter in DGROUP */

int FP LIBENTRY(void)
{
    calls = 0;
    return 1;
}

/* multiply a and b and add 1, using HOSTADD */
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

/* add together the first n words at p, leave result in p[n] */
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

/* allocate a KERNEL block, free it with ES pointing to it, and check no
 * fault occurs restoring ES from the stack. Return value written and
 * read back. */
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

/* call f with 3 arguments, f being a function supplied by the host */
long FP __export CALLBACK3(long (FP *f)(int a, long b, int c))
{
    return f(1, 0x20000L, 3);
}
