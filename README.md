<!-- SPDX-License-Identifier: MIT -->
# nehost

`nehost` loads a 16-bit Windows DLL (NE format) into a 32-bit DOS program
and calls its exports without the need for Windows. This is useful for
DLLs that are mostly compute.

The DLL's imports come from tables you supply.

## Building

Requirements:

- Open Watcom C, with `$WATCOM` set (default `/opt/watcom`)
- NASM
- A DPMI 0.9 host at run time. DOS/32A and CauseWay both work, and both
  ship with Open Watcom.
- DOSBox-X, only for `make check`

To build:

    make [O=build] [EXTENDER=causeway]

This writes `nehost.lib`, the example (`HELLO.EXE` and `CKSUM.DLL`) and
the test (`NETEST.EXE` and `NETESTD.DLL`). Run either EXE next to its
DLL.

`make check` runs both EXEs in DOSBox-X, headless and with no sound.

### Building a DLL and a host by hand

`examples/cksum.c` is a complete DLL with no C run-time and no LibEntry.
`examples/hello.c` is a complete host for it.

    wcc -bt=windows -ms -zu -s -zl -os -zq -fo=cksum.obj cksum.c
    wlink format windows dll name CKSUM.DLL option quiet,nocaseexact \
          import SHOW HOST.SHOW file cksum.obj
    wcc386 -bt=dos -os -s -zq -i=path/to/nehost -fo=hello.obj hello.c
    wlink name HELLO.EXE system dos32a option quiet,stack=64k \
          file hello.obj library nehost.lib

Notes on those commands:

- `-zu` is needed because the DLL runs on its own stack (SS != DS).
- `-zl` omits the C library.
- Exports are declared `__far __pascal __export`.
- Each import needs a wlink `import` line.
- wlink searches for DOS/32A and CauseWay stubs in `$WATCOM/binw`,
  which must be on the `PATH`.
- `-DNE_TEXT=0` disables error and log text.

## Usage

In this order:

1. `ne_init`
2. `ne_load`, with the DLL's bytes and a NULL-ended list of import
   tables. You can free the file buffer afterwards.
3. `ne_start`, which runs LibEntry if the DLL has one.
4. `ne_proc` to find an export, then `ne_call` to call it.
5. `ne_free`.

Calls return `NE_OK` or a negative `NE_E*` code. (See `nehost.h`)

`ne_load` returns NULL on failure.

`ne_error` returns both the last error code and relevant error message.

### Arguments

Arguments are passed as 16-bit words. For example: 
`void FAR PASCAL f(int a, long b, char FAR *p)`

- `ne_call` takes the words in declaration order, with the high word of
  each argument first: `{ a, b >> 16, b & 0xFFFF, sel, off }`.
- An import or `ne_stub` callback gets them as they lie on the stack,
  which is last argument first and low word first: `a[0]` = off,
  `a[1]` = sel, `a[2]` = low word of b, `a[3]` = high word of b,
  `a[4]` = a.

`words` in the import table is how many words the callee pops (5 here).
Use `NE_CDECL` for a cdecl import.

A result comes back as DX:AX in one `ne_u32`.

### Pointers and shared memory

As an `ne_u32`, a far pointer is `sel << 16 | off`.

- `ne_sel(p, size)` lends your memory to the DLL as `sel:0000` until
  you call `ne_unsel`.
- `ne_ptr` and `ne_str` turn the DLL's far pointers back into yours.

A struct you share needs the DLL's packing. `#pragma pack(2)` matches
`wcc`'s default.

### Imports

Imports are `ne_fn` callbacks in a table. Calling `ne_abort` from
inside a callback makes the pending `ne_call` return `NE_EABORT`.

`ne_kernel()` returns a table with:

- GetVersion, LocalInit, LockSegment, GetModuleUsage
- GlobalAlloc, GlobalFree, GlobalLock, GlobalUnlock, GlobalSize
  (GlobalReAlloc is present but refuses)
- `_lopen`, `_lread`, `_lclose`, through the hooks you set with
  `ne_kernel_files`
- DOS3CALL, `__AHSHIFT`, `__AHINCR`, `__WINFLAGS`
- FatalExit, FatalAppExit
- `wsprintf` from USER

Put your own table first in the list to add or replace entries.

`neraw.h` is for tests.

## Limits

- Only one call into 16-bit code at a time. Imports must never call back
  into the DLL.
- Max 16 argument words per `ne_call`.
- Max 64 stubs. Each module uses a stub for every supplied import it
  references, a stub for every missing import, and a stub for each
  `ne_stub` callback.
- Max 64 selectors. These cover the stub segment, each module's segments
  and stack, `ne_sel` blocks, and `ne_kernel` blocks. `ne_kernel` allows up to 8
  blocks and 6 open files.
- Segments up to 64 KB. DGROUP gets 64 KB for the local heap.
- No iterated segments. Address types are selector,
  far pointer, and offset only.
- `ne_proc` finds resident names only.
- One 64 KB stack per module.

## License

MIT, see `LICENSE`.
