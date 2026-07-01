; ============================================================
; KAVRYX OS — isr_stubs.asm  (Interrupt Service Routine stubs)
; x86_64 NASM — saves all regs, calls C dispatcher
; ============================================================

BITS 64
section .text

; ── Macro: ISR without error code ────────────────────────────
%macro ISR_NO_ERR 1
global isr%1
isr%1:
    push    qword 0         ; dummy error code
    push    qword %1        ; vector number
    jmp     isr_common_stub
%endmacro

; ── Macro: ISR with error code ───────────────────────────────
%macro ISR_ERR 1
global isr%1
isr%1:
    push    qword %1        ; vector number (error code already on stack)
    jmp     isr_common_stub
%endmacro

; ── Macro: Hardware IRQ ───────────────────────────────────────
%macro IRQ_STUB 2
global irq%1
irq%1:
    push    qword 0
    push    qword %2        ; IRQ vector
    jmp     irq_common_stub
%endmacro

; ── CPU Exception stubs ───────────────────────────────────────
ISR_NO_ERR  0   ; Divide by zero
ISR_NO_ERR  1   ; Debug
ISR_NO_ERR  2   ; NMI
ISR_NO_ERR  3   ; Breakpoint
ISR_NO_ERR  4   ; Overflow
ISR_NO_ERR  5   ; Bound Range
ISR_NO_ERR  6   ; Invalid Opcode
ISR_NO_ERR  7   ; Device Not Available
ISR_ERR     8   ; Double Fault (has error code)
ISR_ERR     13  ; General Protection Fault
ISR_ERR     14  ; Page Fault

; ── Hardware IRQ stubs ────────────────────────────────────────
IRQ_STUB  0, 32     ; Timer (IRQ 0 → vector 32)
IRQ_STUB  1, 33     ; Keyboard (IRQ 1 → vector 33)

global irq_spurious
irq_spurious:
    iretq

; ── Common ISR handler (saves full state, calls C) ────────────
extern exception_handler

isr_common_stub:
    ; Save all general-purpose registers
    push    rax
    push    rcx
    push    rdx
    push    rbx
    push    rbp
    push    rsi
    push    rdi
    push    r8
    push    r9
    push    r10
    push    r11
    push    r12
    push    r13
    push    r14
    push    r15

    ; Stack layout at this point:
    ;   [rsp+0]  = r15 ... [rsp+112] = rax
    ;   [rsp+120] = vector number
    ;   [rsp+128] = error code
    ;   [rsp+136] = rip (pushed by CPU)
    ;   [rsp+144] = cs
    ;   [rsp+152] = rflags
    ;   [rsp+160] = rsp (user/kernel)
    ;   [rsp+168] = ss

    mov     rdi, [rsp + 120]    ; arg1: vector
    mov     rsi, [rsp + 128]    ; arg2: error code
    mov     rdx, [rsp + 136]    ; arg3: rip
    mov     rcx, [rsp + 160]    ; arg4: rsp
    mov     r8,  [rsp + 152]    ; arg5: rflags

    ; Check stack canary before calling C (simplified)
    ; TODO: call check_stack_canary(current_thread)

    call    exception_handler

    ; Restore all registers
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     r11
    pop     r10
    pop     r9
    pop     r8
    pop     rdi
    pop     rsi
    pop     rbp
    pop     rbx
    pop     rdx
    pop     rcx
    pop     rax

    ; Clean up vector + error code from stack
    add     rsp, 16

    iretq

; ── Common IRQ handler ────────────────────────────────────────
extern irq_dispatch

irq_common_stub:
    push    rax
    push    rcx
    push    rdx
    push    rbx
    push    rbp
    push    rsi
    push    rdi
    push    r8
    push    r9
    push    r10
    push    r11
    push    r12
    push    r13
    push    r14
    push    r15

    mov     rdi, [rsp + 120]    ; arg1: IRQ vector
    call    irq_dispatch

    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     r11
    pop     r10
    pop     r9
    pop     r8
    pop     rdi
    pop     rsi
    pop     rbp
    pop     rbx
    pop     rdx
    pop     rcx
    pop     rax
    add     rsp, 16
    iretq

; ── Syscall entry (INT 0x80) ──────────────────────────────────
extern syscall_handler

global syscall_entry
syscall_entry:
    ; Save caller-saved registers
    push    rax
    push    rcx
    push    rdx
    push    rsi
    push    rdi
    push    r8
    push    r9
    push    r10
    push    r11

    ; syscall ABI: rax=number, rdi=arg1, rsi=arg2, rdx=arg3
    ;              r10=arg4, r8=arg5, r9=arg6
    mov     rdi, rax        ; syscall number
    ; other args already in correct registers

    call    syscall_handler

    ; Return value in rax
    pop     r11
    pop     r10
    pop     r9
    pop     r8
    pop     rdi
    pop     rsi
    pop     rdx
    pop     rcx
    add     rsp, 8          ; discard saved rax (use return value)

    iretq

; ── Context switch (saves old, restores new) ──────────────────
global __context_switch
__context_switch:
    ; rdi = old cpu_context_t*, rsi = new cpu_context_t*

    ; Save old context
    mov     [rdi + 0*8],  r15
    mov     [rdi + 1*8],  r14
    mov     [rdi + 2*8],  r13
    mov     [rdi + 3*8],  r12
    mov     [rdi + 4*8],  rbp
    mov     [rdi + 5*8],  rbx
    mov     [rdi + 6*8],  r11
    mov     [rdi + 7*8],  r10
    mov     [rdi + 8*8],  r9
    mov     [rdi + 9*8],  r8
    mov     [rdi + 10*8], rax
    mov     [rdi + 11*8], rcx
    mov     [rdi + 12*8], rdx
    mov     [rdi + 13*8], rsi
    ; Save RIP (return address of this call)
    mov     rax, [rsp]
    mov     [rdi + 15*8], rax   ; rip
    mov     [rdi + 19*8], rsp   ; rsp

    ; Restore new context
    mov     r15, [rsi + 0*8]
    mov     r14, [rsi + 1*8]
    mov     r13, [rsi + 2*8]
    mov     r12, [rsi + 3*8]
    mov     rbp, [rsi + 4*8]
    mov     rbx, [rsi + 5*8]
    mov     r11, [rsi + 6*8]
    mov     r10, [rsi + 7*8]
    mov     r9,  [rsi + 8*8]
    mov     r8,  [rsi + 9*8]
    mov     rax, [rsi + 10*8]
    mov     rcx, [rsi + 11*8]
    mov     rdx, [rsi + 12*8]
    ; Restore stack
    mov     rsp, [rsi + 19*8]
    ; Jump to new RIP
    jmp     qword [rsi + 15*8]
