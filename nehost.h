/* SPDX-License-Identifier: MIT */
/* Call functions exported by an NE file, i.e. 16-bit Windows DLL,
 * from a 32-bit DOS program. Requires Open Watcom and DPMI 0.9, e.g.
 * DOS/32A or CauseWay. Further information in README.md. */
#ifndef NEHOST_H
#define NEHOST_H

typedef unsigned char  ne_u8;
typedef unsigned short ne_u16;
typedef unsigned long  ne_u32;

typedef struct ne_mod ne_mod;

/* Type of an imported function or a callback. args gives the individual
 * words on the 16-bit stack, last argument first, i.e. Pascal convention,
 * with low word first. Thus a far pointer is given as offset then selector.
 * For NE_REGS imports, this is a pointer to an ne_regs16 structure. user
 * is the module for an imported function, and the user value passed to
 * ne_stub for a callback. Returns result in DX:AX. */
typedef ne_u32 (*ne_fn)(void *user, ne_u16 *args);

#define NE_CDECL    0xFF        /* as words: caller pops the arguments */
#define NE_REGS     0xFE        /* as words: registers at entry and exit */

/* Register frame of an NE_REGS import, e.g. DOS3CALL. Bit 0 of the
 * function's result indicates whether to set or clear the carry flag. */
typedef struct ne_regs16 {
    ne_u16 di, si, bp, sp, bx, dx, cx, ax, es, ds;
} ne_regs16;

/* Terminate table with an entry with NULL as module name. */
typedef struct ne_import {
    const char *module;         /* e.g. "KERNEL" */
    const char *name;           /* if imported by name; NULL otherwise */
    ne_u16 ordinal;
    ne_u8  words;               /* number of words to pop off stack */
    ne_u8  is_const;            /* if non-zero, patch value in, don't call */
    ne_u16 value;
    ne_fn  fn;                  /* function to call; NULL to cause a trap */
} ne_import;

#define NE_OK        0
#define NE_EFORMAT  (-1)        /* invalid NE file, or unsupported feature */
#define NE_ENOMEM   (-2)        /* insufficient memory, or no free stub */
#define NE_EDPMI    (-3)        /* no free descriptor, or DPMI call failed */
#define NE_EARG     (-4)        /* NULL module or function, too many args */
#define NE_EBUSY    (-5)        /* another call to 16-bit code outstanding */
#define NE_EABORT   (-6)        /* aborted by ne_abort or trap */

int     ne_init(void);
/* log, if non-NULL, is a function taking printf-style arguments. It will be
 * called with each log message. entry, if non-NULL, will be called on every
 * entry from 16-bit code, before the imported function or callback. */
void    ne_hooks(void (*log)(const char *fmt, ...), void (*entry)(void));

/* tabs is a NULL-terminated array of pointers to tables of imported
 * functions. The first entry matching an import will be used. The file is
 * copied, so its buffer may be freed on return. NULL on failure. */
ne_mod *ne_load(const void *file, ne_u32 len, const ne_import *const *tabs);
void    ne_free(ne_mod *m);
const char *ne_error(int *code);    /* message and code for last error */
/* Name of module as given in file; *missing is the number of imports not
 * found in tables */
const char *ne_name(ne_mod *m, unsigned *missing);
/* For segment n (1-origin, 0 means DGROUP) give base address, selector and
 * length. */
void   *ne_seg(ne_mod *m, int n, ne_u16 *sel, ne_u32 *size);

ne_u32  ne_proc(ne_mod *m, const char *name);   /* far pointer, or 0 */
/* Call LibEntry, with DS and DI pointing to DGROUP, CX giving size of heap
 * to allocate, and ES:SI pointing to command line. LibEntry should leave
 * AX set to 1 on successful exit. If there is no LibEntry, *dxax is set
 * to 1. *dxax is set only if NE_OK is returned. */
int     ne_start(ne_mod *m, ne_u32 cmdline, ne_u32 *dxax);
/* Up to 16 words of arguments may be passed, in order of declaration, most
 * significant first. Thus a far pointer would be selector then offset. DS
 * and ES point to DGROUP. The function called may of course be one supplied
 * via ne_code. *dxax is set only if NE_OK is returned. */
int     ne_call(ne_mod *m, ne_u32 proc, const ne_u16 *args, int n,
                ne_u32 *dxax);
/* If called from within an imported function or callback, cause the
 * outstanding call to return NE_EABORT. */
void    ne_abort(const char *why);

/* Return far pointer to a far pascal procedure which can be called from
 * the DLL, with words as for ne_import. It is freed along with m, which
 * may be NULL. Return 0 if no more stubs available. */
ne_u32  ne_stub(ne_mod *m, ne_fn fn, void *user, int words);
/* Copy position-independent 16-bit code into the stub segment. All stubs
 * can then be reached with a single near jump. Return far pointer to start
 * of code, or 0. Don't call if a call to 16-bit code is outstanding. */
ne_u32  ne_code(const void *code, unsigned size);

/* All far pointers are in the form selector << 16 | offset. */
void   *ne_ptr(ne_u32 farp, ne_u32 len);    /* NULL if not allocated by us */
/* Return string length, or negative. */
int     ne_str(ne_u32 farp, char *out, unsigned size);
/* Allocate a selector with base p, so that the DLL sees p as
 * selector:0000. Return selector, or 0. Maximum size 64 KB. */
ne_u16  ne_sel(void *p, ne_u32 size);
void    ne_unsel(ne_u16 sel);

/* The following functions are defined in nekernel.c, and provide some of
 * the standard KERNEL and USER functions. They should be called after
 * ne_init. None of the file I/O functions will work until ne_kernel_files
 * has been called. */
const ne_import *ne_kernel(void);
void    ne_kernel_files(int (*open)(const char *path),
                        long (*read)(int h, void *buf, unsigned n),
                        void (*close)(int h));
void    ne_kernel_reset(void);  /* close open files, free allocated memory */

#endif
