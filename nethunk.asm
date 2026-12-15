; SPDX-License-Identifier: MIT
; nethunk.asm - calls between 32-bit code and 16-bit code
;
; ne_call16 - call from 32 to 16-bit code. Save EBX, ESI, EDI, EBP and
;   segment registers, and current SS:ESP, set up SS:SP for 16-bit code,
;   push arguments and far return address, and far return to desired
;   routine. On return, restore DS and far jump to back32, which restores
;   remaining registers and SS:ESP. Return value in DX:AX, combined in EAX.
;
; Stubs - called from 16 to 32-bit code. Each is written out by code in ne.c,
;   immediately following this code. All push BP, DS and ES, load AX with
;   an ID identifying the stub, and BX with offset of arguments, and
;   near call to common16 (or pascal16, if arguments to be passed on stack).
;   common16 sets up DS and ES for 32-bit code, and far calls entry32. This
;   in turn sets up SS:ESP pointing just below frame set up by ne_call16, and
;   calls C dispatcher, via pointer set up by ne_init (a direct call to an
;   extern was resolved by wlink relative to data area). On return it
;   restores SS:SP and far returns. Stub then pops correct number of words
;   off stack and returns far.
;
; On return to the DLL from a stub, DX:AX contain return value, and high
; words of EAX and EDX, and all of EBX and ECX, contain original values of
; these registers. ESI, EDI and EBP unchanged.
;
; Only one level of call from 16 to 32-bit code allowed, i.e. 16-bit code may
; call 32-bit, but this must not call any further 16-bit code (see
; ne_context.depth).
;
; Code from _ne_blob to _ne_blob_end is copied to beginning of
; stub segment by ne_init, and executed with CS set appropriately. All
; jumps therefore relative, and any words giving offsets are relative to
; _ne_blob.
;
; No cli instructions anywhere in this code. So an interrupt occurring while
; executing 16-bit code would use current SS:SP, i.e. 16-bit stack if CPL 0,
; or a stack provided by the DPMI host, if CPL 3. High word of
; ESP is 0 while on 16-bit stack.

bits 32

segment _TEXT public align=16 class=CODE use32 flat
segment _DATA public align=16 class=DATA use32 flat
segment _BSS  public align=16 class=BSS  use32 flat
group DGROUP _DATA _BSS

global _ne_context, _ne_call16, _ne_asm_init
global _ne_blob, _ne_blob_end, _ne_retstub_off, _ne_common16_off

%define B(x) ((x) - _ne_blob)

; If SP less than this value when any stub called, pass STUB_STACKLOW as stub
; ID instead. This means 16-bit stack is close to overflow, and an actual
; fault on it would hang both extenders.
STACK_LOW       equ 1000h
STUB_STACKLOW   equ 0FFFFh

; ---------------------------------------------------------------------------
segment _DATA
        align 4
_ne_context:
ctx_flat_esp:   dd 0            ; +0
ctx_flat_ss:    dw 0, 0         ; +4
ctx_cb_esp:     dd 0            ; +8
ctx_cb_ss:      dw 0, 0         ; +12
ctx_stack16:    dw 0, 0         ; +16
ctx_stack_top:  dd 0            ; +20
ctx_stack_flat: dd 0            ; +24
ctx_ret_off:    dw 0            ; +28
ctx_ret_sel:    dw 0            ; +30
ctx_dispatch:   dd 0            ; +32
ctx_depth:      dd 0            ; +36
cb_eax:         dd 0            ; register values on entry from DLL
cb_ebx:         dd 0
cb_ecx:         dd 0
cb_edx:         dd 0

; ---------------------------------------------------------------------------
        align 16
_ne_blob:
        bits 16

; Far return lands here from 16-bit routine, with DX:AX as return value
retstub:
        mov ds, [cs:B(v_flat_ds)]
        db 66h, 2Eh, 0FFh, 2Eh          ; jmp far dword [cs:v_back32]
        dw B(v_back32)

; Stubs with arguments on stack call here. DS and ES to restore are at [BP-2]
; and [BP-4]. If either selector has been freed in meantime, it is set to 0,
; as restoring it would cause an exception.
pascal16:
        call common16
        verr [bp - 4]
        jz .es
        and word [bp - 4], byte 0
.es:    verr [bp - 2]
        jz .ds
        and word [bp - 2], byte 0
.ds:    ret

; All stubs call here with AX = ID, BX = offset of arguments
common16:
        mov es, [cs:B(v_flat_ds)]
        mov ds, [cs:B(v_flat_ds)]
        db 66h, 2Eh, 0FFh, 1Eh          ; call far dword [cs:v_entry32]
        dw B(v_entry32)
        ret

        align 4
v_flat_ds:  dw 0, 0
v_back32:   dd ne_back32
            dw 0, 0
v_entry32:  dd ne_entry32
            dw 0, 0

        bits 32
_ne_blob_end:

        align 4
_ne_retstub_off:
        dw B(retstub), 0
; for stubs with arguments on stack, and for NE_REGS
_ne_common16_off:
        dw B(pascal16), B(common16)

; ---------------------------------------------------------------------------
segment _TEXT

; Set up DS and CS in 16-bit code's far pointers. Called by ne_init,
; before it copies the code.
_ne_asm_init:
        mov [v_flat_ds], ds
        mov [v_back32 + 4], cs
        mov [v_entry32 + 4], cs
        ret

; ne_u32 ne_call16(ne_regs *)
; ne_regs: +0 offset, +2 segment, +4 DS, +6 ES, +8 CX, +10 SI, +12 DI,
; +14 BX, +16 no of args, +20 args... (each arg 1 word)
_ne_call16:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        push ds
        push es
        push fs
        push gs
        mov edx, [ebp + 8]
        mov [ctx_flat_esp], esp
        mov [ctx_flat_ss], ss
        mov dword [ctx_depth], 1
        ; Set up appropriate words on stack, via 32-bit alias
        mov esi, [ctx_stack_flat]
        mov eax, [ctx_stack_top]
        movzx ecx, word [edx + 16]
        lea ebx, [edx + 20]
        jecxz .noargs
.arg:
        sub eax, 2
        mov di, [ebx]
        mov [esi + eax], di
        add ebx, 2
        dec ecx
        jnz .arg
.noargs:
        sub eax, 4
        ; return stub: offset + (segment << 16)
        mov ebx, [ctx_ret_off]
        mov [esi + eax], ebx
        sub eax, 4
        ; routine to call: offset + (segment << 16)
        mov ebx, [edx]
        mov [esi + eax], ebx
        movzx ecx, word [edx + 8]
        movzx esi, word [edx + 10]
        movzx edi, word [edx + 12]
        movzx ebx, word [edx + 14]
        xor ebp, ebp
        mov es, [edx + 6]
        ; i.e. no interrupts until after next instruction
        mov ss, [ctx_stack16]
        mov esp, eax
        ; i.e. read via 32-bit DS, so must come last
        mov ds, [edx + 4]
        xor eax, eax
        xor edx, edx
        ; 16-bit far return, i.e. jump to routine
        o16 retf

; From retstub, i.e. DS 32-bit, AX, DX return values, SS 16-bit stack
ne_back32:
        lss esp, [ctx_flat_esp]
        movzx eax, ax
        shl edx, 16
        or eax, edx
        mov dword [ctx_depth], 0
        pop gs
        pop fs
        pop es
        pop ds
        pop edi
        pop esi
        pop ebx
        pop ebp
        cld
        ret

; From common16, by far call, i.e. DS and ES 32-bit, SS 16-bit stack,
; AX = ID, BX = offset of arguments, or of whole frame if NE_REGS
ne_entry32:
        mov [ctx_cb_esp], esp
        mov [ctx_cb_ss], ss
        mov [cb_eax], eax
        mov [cb_ebx], ebx
        mov [cb_ecx], ecx
        mov [cb_edx], edx
        movzx eax, ax
        cmp dword [ctx_cb_esp], STACK_LOW
        jae .stack_ok
        mov eax, STUB_STACKLOW
.stack_ok:
        movzx ebx, bx
        add ebx, [ctx_stack_flat]
        ; i.e. just below frame set up by ne_call16
        lss esp, [ctx_flat_esp]
        cld
        push ebx
        push eax
        ; ne_u32 dispatch(ne_u32 id, ne_u8 *frame)
        call [ctx_dispatch]
        add esp, 8
        ; i.e. DX, AX return values, high words of EAX and EDX, EBX and ECX
        ; as on entry
        mov ecx, eax
        shr ecx, 16
        mov edx, [cb_edx]
        mov dx, cx
        mov ecx, [cb_eax]
        mov cx, ax
        mov eax, ecx
        mov ebx, [cb_ebx]
        mov ecx, [cb_ecx]
        lss esp, [ctx_cb_esp]
        retf                            ; 32-bit far return to common16
