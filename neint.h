/* SPDX-License-Identifier: MIT */
/* nehost internals, shared by the library's files. */
#ifndef NEINT_H
#define NEINT_H

#include "nehost.h"

/* NE_TEXT 0: no error text and no log lines, codes only. */
#ifndef NE_TEXT
#define NE_TEXT 1
#endif

/* x86 only: little-endian, unaligned access is fine */
#define NE_RD16(p)      (*(const ne_u16 *)(p))
#define NE_RD32(p)      (*(const ne_u32 *)(p))
#define NE_WR16(p, v)   (*(ne_u16 *)(p) = (ne_u16)(v))
#define NE_ALIGN16(x) (((ne_u32)(x) + 15) & ~15UL)

#if NE_TEXT
extern void (*ne_logf)(const char *fmt, ...);
#define NE_LOG(a)   do { if (ne_logf) ne_logf a; } while (0)
#define NE_T(s)     s
#else
#define NE_LOG(a)   ((void)0)
#define NE_T(s)     NULL
#endif

/* ---- nethunk.asm --------------------------------------------------- */
#define NE_MAXARGS  16
#define NE_NSTUB    64          /* stubs */
#define NE_STUBLEN  20
#define NE_STACKTOP 0xFFF0U     /* SP of the 16-bit stack before a call */
#define NE_STACKLOW 0xFFFFUL    /* stub id: SP below 1000h at an entry */

/* One 32-to-16 call; args pushed in array order. */
typedef struct ne_regs {
    ne_u16 tgt_off, tgt_sel;    /* +0  */
    ne_u16 ds, es;              /* +4  */
    ne_u16 cx, si, di, bx;      /* +8  */
    ne_u16 nargs, pad_;         /* +16 */
    ne_u16 args[NE_MAXARGS];    /* +20 */
} ne_regs;

/* Layout fixed in nethunk.asm. */
typedef struct ne_ctx {
    ne_u32 flat_esp;            /* +0  */
    ne_u16 flat_ss, pad0;       /* +4  */
    ne_u32 cb_esp;              /* +8  16-bit SS:ESP at an entry */
    ne_u16 cb_ss, pad1;         /* +12 */
    ne_u16 stack16, pad2;       /* +16 */
    ne_u32 stack16_top;         /* +20 */
    ne_u32 stack16_flat;        /* +24 */
    ne_u16 ret_off, ret_sel;    /* +28 16-bit return stub */
    ne_u32 dispatch;            /* +32 ne_u32 __cdecl (*)(ne_u32, ne_u8 *) */
    ne_u32 depth;               /* +36 1 while 16-bit code runs */
} ne_ctx;

extern ne_ctx ne_context;
extern ne_u8 ne_blob[], ne_blob_end[];      /* copied to the stub segment */
extern ne_u16 ne_retstub_off, ne_common16_off[2];   /* pascal, regs */

ne_u32 __cdecl ne_call16(const ne_regs *r);
void __cdecl ne_asm_init(void);

/* ---- ne.c ---------------------------------------------------------- */
/* r on the 16-bit stack ssel (flat: stack); setjmp for ne_abort. */
int ne_run(ne_u16 ssel, ne_u8 *stack, ne_regs *r, ne_u32 *dxax);

/* ---- nesel.c ------------------------------------------------------- */
#define NE_SEL_CODE 1
#define NE_SEL_DATA 2

int     ne_sel_init(void);
ne_u16  ne_sel_alloc(void *p, ne_u32 size, int kind);
int     ne_sel_set(ne_u16 sel, void *p, ne_u32 size, int kind);
ne_u16  ne_sel_incr(void);

#endif
