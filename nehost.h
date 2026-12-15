/* SPDX-License-Identifier: MIT */
/* nehost: call exports of a 16-bit Windows DLL (NE) from a 32-bit DOS
 * program. Open Watcom, DPMI 0.9 (DOS/32A, CauseWay). See README.md. */
#ifndef NEHOST_H
#define NEHOST_H

typedef unsigned char  ne_u8;
typedef unsigned short ne_u16;
typedef unsigned long  ne_u32;

typedef struct ne_mod ne_mod;

/* Import or callback. args: the argument words on the 16-bit stack, last
 * argument first (pascal); within an argument low word first, so a far
 * pointer is offset, selector. For NE_REGS the register frame. user: the
 * module for an import, ne_stub's user for a callback. Returns DX:AX. */
typedef ne_u32 (*ne_fn)(void *user, ne_u16 *args);

#define NE_CDECL    0xFF        /* words: the caller pops */
#define NE_REGS     0xFE        /* words: registers in and out */

/* Frame of an NE_REGS import (DOS3CALL). Bit 0 of the result sets CF. */
typedef struct ne_regs16 {
    ne_u16 di, si, bp, sp, bx, dx, cx, ax, es, ds;
} ne_regs16;

/* A table ends with an entry whose module is NULL. */
typedef struct ne_import {
    const char *module;         /* "KERNEL" */
    const char *name;           /* for imports by name; NULL if none */
    ne_u16 ordinal;
    ne_u8  words;               /* argument words the callee pops */
    ne_u8  is_const;            /* value is patched in, nothing is called */
    ne_u16 value;
    ne_fn  fn;                  /* NULL: traps when called */
} ne_import;

#define NE_OK        0
#define NE_EFORMAT  (-1)        /* not an NE DLL, or a part we don't load */
#define NE_ENOMEM   (-2)        /* malloc failed, or all stubs in use */
#define NE_EDPMI    (-3)        /* no descriptor, or DPMI refused */
#define NE_EARG     (-4)        /* NULL module or proc, too many args */
#define NE_EBUSY    (-5)        /* a call into 16-bit code is running */
#define NE_EABORT   (-6)        /* ne_abort or a trap stopped the call */

int     ne_init(void);
/* log: printf-like, NULL for none. entry: runs on every entry from 16-bit
 * code, before the import or callback. */
void    ne_hooks(void (*log)(const char *fmt, ...), void (*entry)(void));

/* tabs: import tables, NULL-ended; the first match wins. file is copied:
 * free it when this returns. NULL on failure. */
ne_mod *ne_load(const void *file, ne_u32 len, const ne_import *const *tabs);
void    ne_free(ne_mod *m);                 /* with its stubs */
const char *ne_error(int *code);            /* last error */
/* Module name from the file; *missing: imports found in no table. */
const char *ne_name(ne_mod *m, unsigned *missing);
/* Segment n (1-based; 0 = DGROUP): flat memory, selector, size. */
void   *ne_seg(ne_mod *m, int n, ne_u16 *sel, ne_u32 *size);

ne_u32  ne_proc(ne_mod *m, const char *name);       /* 0 if absent */
/* LibEntry: DS = DI = DGROUP, CX = heap size, ES:SI = cmdline. No
 * LibEntry: *dxax = 1. Calls set *dxax on NE_OK only. */
int     ne_start(ne_mod *m, ne_u32 cmdline, ne_u32 *dxax);
/* args: n words (16 at most) in declaration order, high word first, so a
 * far pointer is selector, offset. DS = ES = DGROUP. proc may also be
 * host code from ne_code. */
int     ne_call(ne_mod *m, ne_u32 proc, const ne_u16 *args, int n,
                ne_u32 *dxax);
/* From inside an import or callback: the pending call returns
 * NE_EABORT. */
void    ne_abort(const char *why);

/* Far pointer the DLL can call (far pascal; words: as in ne_import);
 * freed with m (may be NULL); 0 if no stub is free. */
ne_u32  ne_stub(ne_mod *m, ne_fn fn, void *user, int words);
/* Copies position-independent 16-bit code into the stub segment, where a
 * near jump reaches any stub. Far pointer to it, 0 on failure. Not while
 * a call runs. */
ne_u32  ne_code(const void *code, unsigned size);

/* Far pointers are selector << 16 | offset. */
void   *ne_ptr(ne_u32 farp, ne_u32 len);            /* NULL if not ours */
int     ne_str(ne_u32 farp, char *out, unsigned size);  /* length or < 0 */
/* Lends p to the DLL as sel:0000; 0 if none. size <= 64 KB. */
ne_u16  ne_sel(void *p, ne_u32 size);
void    ne_unsel(ne_u16 sel);

/* nekernel.c, optional: KERNEL and USER imports. Call after ne_init.
 * _lopen fails until the host gives ne_kernel_files. */
const ne_import *ne_kernel(void);
void    ne_kernel_files(int (*open)(const char *path),
                        long (*read)(int h, void *buf, unsigned n),
                        void (*close)(int h));
void    ne_kernel_reset(void);          /* closes files, frees blocks */

#endif
