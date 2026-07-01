/* ============================================================
 * KAVRYX OS — kernel.ld  (Linker Script)
 * Maps kernel to higher half: 0xFFFFFFFF80000000
 * ============================================================ */

OUTPUT_FORMAT("elf64-x86-64")
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

KERNEL_VMA = 0xFFFFFFFF80000000;
KERNEL_LMA = 0x0000000000100000;

SECTIONS {
    /* ── Multiboot2 header must be in first 32KB ── */
    .multiboot2 : {
        KEEP(*(.multiboot2))
    }

    /* ── Text segment ─────────────────────────────── */
    . = KERNEL_VMA + KERNEL_LMA;

    _kernel_start = .;

    .text ALIGN(4K) : AT(ADDR(.text) - KERNEL_VMA) {
        *(.text.boot)
        *(.text*)
    }

    /* ── Read-only data ───────────────────────────── */
    .rodata ALIGN(4K) : AT(ADDR(.rodata) - KERNEL_VMA) {
        *(.rodata*)
    }

    /* ── Initialised data ─────────────────────────── */
    .data ALIGN(4K) : AT(ADDR(.data) - KERNEL_VMA) {
        *(.data*)
    }

    /* ── BSS (zero-initialised) ───────────────────── */
    .bss ALIGN(4K) : AT(ADDR(.bss) - KERNEL_VMA) {
        _bss_start = .;
        *(.bss*)
        *(COMMON)
        _bss_end = .;
    }

    _kernel_end = .;

    /* Discard debug sections from kernel binary */
    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
