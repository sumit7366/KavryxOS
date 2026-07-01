; ============================================================
; KAVRYX OS — KavCore Boot Entry (x86_64)
; boot.asm — Multiboot2 + long mode setup
; Assembler: NASM
; ============================================================

BITS 32
section .multiboot2
align 8

; ── Multiboot2 header ────────────────────────────────────────
MB2_MAGIC       equ 0xE85250D6
MB2_ARCH        equ 0           ; i386 protected mode
MB2_HDR_LEN     equ (mb2_end - mb2_start)
MB2_CHECKSUM    equ -(MB2_MAGIC + MB2_ARCH + MB2_HDR_LEN)

mb2_start:
    dd MB2_MAGIC
    dd MB2_ARCH
    dd MB2_HDR_LEN
    dd MB2_CHECKSUM
    ; end tag
    dw 0
    dw 0
    dd 8
mb2_end:

; ── Kernel stack (bootstrap) ─────────────────────────────────
section .bss
align 16
bootstrap_stack_bottom:
    resb 32768              ; 32 KB bootstrap stack
bootstrap_stack_top:

; ── Page tables (identity + higher-half mapping) ─────────────
align 4096
pml4_table:
    resb 4096
pdpt_low:
    resb 4096
pdpt_high:
    resb 4096
pd_table:
    resb 4096

; ── GDT ──────────────────────────────────────────────────────
section .data
align 8
gdt64:
    dq 0                    ; null descriptor
.code: equ $ - gdt64
    dq (1<<44)|(1<<47)|(1<<41)|(1<<43)|(1<<53)   ; 64-bit code
.data: equ $ - gdt64
    dq (1<<44)|(1<<47)|(1<<41)                   ; data
gdt64_end:

gdt64_ptr:
    dw gdt64_end - gdt64 - 1
    dq gdt64

; ── 32-bit entry from bootloader ─────────────────────────────
section .text
global _start
_start:
    ; Save multiboot info pointer (passed in ebx by GRUB)
    mov edi, ebx

    ; Set up bootstrap stack
    mov esp, bootstrap_stack_top

    ; Disable interrupts
    cli

    ; Check CPUID support
    call check_cpuid
    ; Check long mode support
    call check_long_mode

    ; Set up page tables
    call setup_page_tables

    ; Enable PAE
    mov eax, cr4
    or  eax, (1 << 5)       ; PAE bit
    mov cr4, eax

    ; Load PML4
    mov eax, pml4_table
    mov cr3, eax

    ; Enable long mode in EFER
    mov ecx, 0xC0000080     ; EFER MSR
    rdmsr
    or  eax, (1 << 8)       ; LME bit
    wrmsr

    ; Enable paging + protection
    mov eax, cr0
    or  eax, (1 << 31) | (1 << 0)
    mov cr0, eax

    ; Load 64-bit GDT
    lgdt [gdt64_ptr]

    ; Far jump to 64-bit code segment
    jmp gdt64.code:long_mode_start

; ── CPUID check ──────────────────────────────────────────────
check_cpuid:
    pushfd
    pop  eax
    mov  ecx, eax
    xor  eax, (1 << 21)
    push eax
    popfd
    pushfd
    pop  eax
    push ecx
    popfd
    cmp  eax, ecx
    je   .no_cpuid
    ret
.no_cpuid:
    mov  al, 'C'
    call boot_putchar
    hlt

; ── Long mode check ───────────────────────────────────────────
check_long_mode:
    mov  eax, 0x80000000
    cpuid
    cmp  eax, 0x80000001
    jb   .no_lm
    mov  eax, 0x80000001
    cpuid
    test edx, (1 << 29)
    jz   .no_lm
    ret
.no_lm:
    mov  al, 'L'
    call boot_putchar
    hlt

; ── Page table setup ─────────────────────────────────────────
setup_page_tables:
    ; PML4[0] → PDPT_LOW (identity map first 1GB)
    mov  eax, pdpt_low
    or   eax, 0x03          ; present + writable
    mov  [pml4_table], eax

    ; PML4[511] → PDPT_HIGH (kernel at -2GB)
    mov  eax, pdpt_high
    or   eax, 0x03
    mov  [pml4_table + 511 * 8], eax

    ; PDPT_LOW[0] → PD_TABLE
    mov  eax, pd_table
    or   eax, 0x03
    mov  [pdpt_low], eax

    ; PDPT_HIGH[510] → PD_TABLE (mirrors low)
    mov  [pdpt_high + 510 * 8], eax

    ; PD_TABLE: map first 512 × 2MB = 1GB using huge pages
    mov  ecx, 0
.map_2mb:
    mov  eax, ecx
    shl  eax, 21            ; × 2MB
    or   eax, 0x83          ; present + writable + huge
    mov  [pd_table + ecx * 8], eax
    inc  ecx
    cmp  ecx, 512
    jne  .map_2mb
    ret

; ── Minimal VGA putchar (boot errors) ─────────────────────────
boot_putchar:
    mov  ah, 0x0F
    mov  bx, 0xB8000
    mov  [bx], ax
    ret

; ── 64-bit long mode ──────────────────────────────────────────
BITS 64
section .text
extern kernel_main
long_mode_start:
    ; Reload segment registers
    mov ax, gdt64.data
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Remap stack to higher half
    mov rsp, bootstrap_stack_top + 0xFFFFFFFF80000000

    ; Zero BSS
    extern _bss_start
    extern _bss_end
    mov  rdi, _bss_start
    xor  eax, eax
    mov  rcx, _bss_end
    sub  rcx, rdi
    rep  stosb

    ; Call kernel_main(multiboot_info*)
    ; RDI already has multiboot pointer from 32-bit entry
    call kernel_main

    ; Should never return
.halt:
    cli
    hlt
    jmp .halt
