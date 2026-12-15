; SPDX-License-Identifier: MIT
; nethunk.asm - transfers between 32-bit flat code and 16-bit code.
;
;   ne_call16    32 -> 16. Saves the flat registers and SS:ESP, switches to
;                the 16-bit stack, pushes the pascal arguments and a 16:16
;                return address (the return stub), far-returns into the
;                target. The return stub reloads the flat DS and jumps
;                (16:32) to back32, which restores SS:ESP and the saved
;                registers. DX:AX comes back as one dword.
;
;   stubs        16 -> 32. The DLL far-calls a stub (ne.c writes them
;                after this code): push bp, ds, es; ax = stub id; bx =
;                argument offset; near call to pascal16 (NE_REGS stubs:
;                common16), which loads the flat DS and ES and far-calls
;                (16:32) entry32. entry32 switches to the flat stack below
;                ne_call16's frame and calls the C dispatcher through a
;                pointer (wlink resolved a NASM extern call relative to
;                the data object), switches back and far-returns.
;                The stub pops the arguments with retf n.
;
; After an entry the DLL gets DX:AX and its own values in everything
; else (high words of EAX and EDX, EBX and ECX); ESI, EDI and EBP are
; preserved by the C side.
;
; One level: 16-bit code may call 32-bit code, which must not call 16-bit
; code again (ne.c checks ne_context.depth).
;
; The 16-bit code between _ne_blob and _ne_blob_end is copied to the
; start of the stub segment (ne_init) and runs through a 16-bit code
; selector based there: only relative jumps and (label - _ne_blob)
; offsets inside it.
;
; Nothing here disables interrupts. A hardware interrupt in 16-bit code
; runs on the 16-bit stack (CPL 0) or the host's stack (CPL 3); the ESP
; high word is zero while on the 16-bit stack.

bits 32

segment _TEXT public align=16 class=CODE use32 flat
segment _DATA public align=16 class=DATA use32 flat
segment _BSS  public align=16 class=BSS  use32 flat
group DGROUP _DATA _BSS

global _ne_context, _ne_call16, _ne_asm_init
global _ne_blob, _ne_blob_end, _ne_retstub_off, _ne_common16_off

%define B(x) ((x) - _ne_blob)

; An entry with SP below this reports stub id STUB_STACKLOW instead: a
; fault on the 16-bit stack itself (SS limit) hangs both extenders.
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
cb_eax:         dd 0            ; the DLL's registers at an entry
cb_ebx:         dd 0
cb_ecx:         dd 0
cb_edx:         dd 0

; ---------------------------------------------------------------------------
        align 16
_ne_blob:
        bits 16

; Return stub: the 16-bit routine far-returns here with DX:AX set.
retstub:
        mov ds, [cs:B(v_flat_ds)]
        db 66h, 2Eh, 0FFh, 2Eh          ; jmp far dword [cs:v_back32] (16:32)
        dw B(v_back32)

; Pascal stubs come here: [bp-2], [bp-4] hold the DS and ES they pop.
; A selector the host freed meanwhile (GlobalFree, ne_unsel) becomes 0
; there, as in Windows; popping it would fault.
pascal16:
        call common16
        verr [bp - 4]
        jz .es
        and word [bp - 4], byte 0
.es:    verr [bp - 2]
        jz .ds
        and word [bp - 2], byte 0
.ds:    ret

; Common part of every stub: AX = stub id, BX = argument offset.
common16:
        mov es, [cs:B(v_flat_ds)]
        mov ds, [cs:B(v_flat_ds)]
        db 66h, 2Eh, 0FFh, 1Eh          ; call far dword [cs:v_entry32] (16:32)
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
_ne_common16_off:                       ; pascal stubs, NE_REGS stubs
        dw B(pascal16), B(common16)

; ---------------------------------------------------------------------------
segment _TEXT

; void ne_asm_init(void): flat DS and CS into the 16-bit code's far
; pointers, before ne_init copies it.
_ne_asm_init:
        mov [v_flat_ds], ds
        mov [v_back32 + 4], cs
        mov [v_entry32 + 4], cs
        ret

; ne_u32 ne_call16(const ne_regs *r)
;   r: +0 off, +2 sel, +4 ds, +6 es, +8 cx, +10 si, +12 di, +14 bx,
;      +16 nargs, +20 args (word each, pushed in array order)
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
        ; build the 16-bit frame through the flat alias of the stack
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
        mov ebx, [ctx_ret_off]          ; off | sel << 16
        mov [esi + eax], ebx
        sub eax, 4
        mov ebx, [edx]                  ; target off | sel << 16
        mov [esi + eax], ebx
        movzx ecx, word [edx + 8]
        movzx esi, word [edx + 10]
        movzx edi, word [edx + 12]
        movzx ebx, word [edx + 14]
        xor ebp, ebp
        mov es, [edx + 6]
        mov ss, [ctx_stack16]           ; no interrupt before the next one
        mov esp, eax
        mov ds, [edx + 4]               ; operand read through the flat DS
        xor eax, eax
        xor edx, edx
        o16 retf                        ; 16-bit far return = jump to target

; From retstub: DS = flat, AX/DX = result, SS = 16-bit stack.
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

; From common16 by a 16:32 far call: DS = ES = flat, SS = 16-bit stack,
; AX = stub id, BX = argument (or frame) offset in that stack.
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
        lss esp, [ctx_flat_esp]         ; flat stack below ne_call16's frame
        cld
        push ebx
        push eax
        call [ctx_dispatch]             ; ne_u32 __cdecl dispatch(id, frame)
        add esp, 8
        ; DX:AX = result, the rest of EAX/EDX and EBX, ECX as the DLL had them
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
