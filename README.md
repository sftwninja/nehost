<!-- SPDX-License-Identifier: MIT -->
# nehost

`nehost` allows functions to be called from a 16-bit Windows DLL, in NE
format, under a 32-bit DOS program. There is no need, or possibility, of
running Windows. This may be useful if substantial amounts of
computation are performed in the DLL.

All functions imported by the DLL will be provided from tables supplied
by the calling program.

## Building

You will need:

- Open Watcom C/C++, with `$WATCOM` pointing to its root directory,
default `/opt/watcom`.
- NASM
- A DPMI 0.9 host to run the resulting program. Both DOS/32A and
CauseWay, supplied with Open Watcom, work.
- DOSBox-X, to run `make check` only.

Then:

    make [O=build] [EXTENDER=causeway]

This will produce `nehost.lib`, sample program and DLL (`HELLO.EXE`,
`CKSUM.DLL`) and test program and DLL (`NETEST.EXE`, `NETESTD.DLL`). Each EXE
should be run with the corresponding DLL in the current directory.

`make check` runs both EXEs under DOSBox-X, with no video or sound.

### Building sample DLL and program

`examples/cksum.c` is a self-contained DLL source file requiring no run-time
library functions, and no LibEntry. `examples/hello.c` calls functions in
this DLL.

    wcc -bt=windows -ms -zu -s -zl -os -zq -fo=cksum.obj cksum.c
    wlink format windows dll name CKSUM.DLL option quiet,nocaseexact \
          import SHOW HOST.SHOW file cksum.obj
    wcc386 -bt=dos -os -s -zq -i=path/to/nehost -fo=hello.obj hello.c
    wlink name HELLO.EXE system dos32a option quiet,stack=64k \
          file hello.obj library nehost.lib

Points to note:

- `-zu`, because SS will not equal DS when functions in the DLL execute.
- `-zl` prevents linking with the C library.
- Exported functions should be declared `__far __pascal __export`.
- There must be an import statement for each function to be imported.
- Stub files for both DOS/32A and CauseWay are expected to be found in
`$WATCOM/binw`, which should therefore be on `PATH`.
- Define `NE_TEXT=0` to prevent compilation of error message strings and
logging functions.

## Calling functions

1. Call `ne_init`.
2. Call `ne_load`, passing address and length of buffer containing the
DLL, and NULL-terminated array of pointers to import tables. The
buffer may then be freed.
3. Call `ne_start`. This executes LibEntry, if present.
4. Use `ne_proc` to locate desired function, then `ne_call` to invoke it.
5. Call `ne_free`.

`ne_init`, `ne_start` and `ne_call` return `NE_OK`, or a negative value
indicating an error (`NE_E*`). See `nehost.h`.

`ne_load` returns NULL if unsuccessful.

`ne_error` returns code and message describing the most recent error.

### Passing parameters

All parameters to 16-bit functions are passed as 16-bit words.
So, for:
`void FAR PASCAL f(int a, long b, char FAR *p)`

- you would pass to `ne_call`: `{a, b>>16, b, selector, offset}`, that is,
parameters in order of declaration, most significant 16 bits first.
- on entry to an imported function, or a function registered with `ne_stub`,
the parameters would be: `a[0]`=offset, `a[1]`=selector, `a[2]`=lsw of b,
`a[3]`=msw of b, `a[4]`=a. That is, parameters in reverse order of
declaration, least significant 16 bits first.

The number of words to remove from the stack on return from the called
function (5 in this case) is specified as the `words` field in the
relevant import table entry. Specify `NE_CDECL` if the function is `__cdecl`.

Results are returned in DX:AX, combined into a single `ne_u32`.

### Far pointers

A far pointer is represented as an `ne_u32` with selector in the high word.

- `ne_sel(p, nbytes)` makes nbytes starting at p available to the DLL as
selector:0000, until `ne_unsel` is called.
- `ne_ptr` converts a far pointer returned by the DLL into an equivalent
pointer in your address space. `ne_str` copies out the string at one.

Any data structures to be passed to, or returned from, the DLL should
use appropriate packing. `#pragma pack(2)` gives equivalent packing to
that used by `wcc`.

### Importing functions

These are specified as an array of `ne_import`, each holding an `ne_fn`.
Calling `ne_abort` from within one of these functions causes the current
`ne_call` to return `NE_EABORT`.

`ne_kernel` returns an import table providing some KERNEL and USER
functions:

- GetVersion, LocalInit, LockSegment, GetModuleUsage
- GlobalAlloc, GlobalFree, GlobalLock, GlobalUnlock, GlobalSize
(GlobalReAlloc returns an error)
- `_lopen`, `_lread`, `_lclose`, calling functions you supply via
`ne_kernel_files`
- DOS3CALL, `__AHSHIFT`, `__AHINCR`, `__WINFLAGS`
- FatalExit, FatalAppExit
- `wsprintf`

Add or override entries in this table by putting your own table before
it in the array.

Functions in `neraw.h` are used only by the tests.

## Restrictions

- Only one function executing in 16-bit mode at any one time. So none
of the imported functions may call any function in the DLL.
- A maximum of 16 words of parameters may be passed with `ne_call`.
- A maximum of 64 stub functions may be created. Each module requires
one for each supplied function it imports, plus one for each missing
import, plus one for each function registered with `ne_stub`.
- A maximum of 64 selectors may be allocated. These include one for the
segment containing all the stubs, one for each segment and for the
stack of each module loaded, plus any allocated by `ne_sel` or `ne_kernel`.
`ne_kernel` allocates up to 8, and allows up to 6 open files.
- No segment may exceed 64 KB. DGROUP is allocated 64 KB, to act as local
heap.
- No iterated segments. Relocation address types are selector, far
pointer and offset only.
- `ne_proc` will locate only functions in the resident names table.
- Each module is allocated one 64 KB stack.

## License

MIT - see file `LICENSE`
