/* ============================================================
 * KAVRYX OS — kernel_main.c
 * Kernel entry point — initialises all subsystems in order
 * ============================================================ */

#include "../include/kernel.h"

/* Multiboot2 magic value passed by bootloader */
#define MB2_BOOTLOADER_MAGIC 0x36D76289

/* Global kernel state */
static bool g_kernel_ready = false;

/* ── Early console (VGA text mode 80×25) ─────────────────── */
#define VGA_BASE    ((volatile uint16_t *)0xFFFFFFFF800B8000ULL)
#define VGA_COLS    80
#define VGA_ROWS    25
#define VGA_COLOR   0x0F00   /* white on black */

static int  vga_col = 0, vga_row = 0;

void vga_putchar(char c) {
    if (c == '\n') {
        vga_col = 0;
        if (++vga_row >= VGA_ROWS) {
            /* scroll up */
            for (int r = 1; r < VGA_ROWS; r++)
                for (int c2 = 0; c2 < VGA_COLS; c2++)
                    VGA_BASE[(r-1)*VGA_COLS+c2] = VGA_BASE[r*VGA_COLS+c2];
            for (int c2 = 0; c2 < VGA_COLS; c2++)
                VGA_BASE[(VGA_ROWS-1)*VGA_COLS+c2] = VGA_COLOR | ' ';
            vga_row = VGA_ROWS - 1;
        }
        return;
    }
    VGA_BASE[vga_row * VGA_COLS + vga_col] = VGA_COLOR | (uint8_t)c;
    if (++vga_col >= VGA_COLS) { vga_col = 0; vga_row++; }
}

void kputs(const char *s) {
    while (*s) vga_putchar(*s++);
}

static void kprint_hex(uint64_t v) {
    char buf[18] = "0x0000000000000000";
    for (int i = 15; i >= 2; i--) {
        int n = v & 0xF;
        buf[i] = n < 10 ? '0'+n : 'a'+(n-10);
        v >>= 4;
    }
    kputs(buf);
}

void kprintf(const char *fmt, ...) {
    /* Minimal printf: %s %d %x %u %c %% */
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    while (*fmt) {
        if (*fmt != '%') { vga_putchar(*fmt++); continue; }
        fmt++;
        switch (*fmt++) {
        case 's': { const char *s = __builtin_va_arg(ap, const char*);
                    kputs(s ? s : "(null)"); break; }
        case 'd': { int v = __builtin_va_arg(ap, int);
                    if (v < 0) { vga_putchar('-'); v = -v; }
                    char tmp[12]; int i=0;
                    if (!v) { vga_putchar('0'); break; }
                    while (v) { tmp[i++]='0'+v%10; v/=10; }
                    while (i--) vga_putchar(tmp[i]); break; }
        case 'u': { unsigned v = __builtin_va_arg(ap, unsigned);
                    char tmp[12]; int i=0;
                    if (!v) { vga_putchar('0'); break; }
                    while (v) { tmp[i++]='0'+v%10; v/=10; }
                    while (i--) vga_putchar(tmp[i]); break; }
        case 'x': case 'X': {
                    uint64_t v = __builtin_va_arg(ap, uint64_t);
                    kprint_hex(v); break; }
        case 'c': { vga_putchar(__builtin_va_arg(ap, int)); break; }
        case '%': vga_putchar('%'); break;
        default:  vga_putchar('?'); break;
        }
    }
    __builtin_va_end(ap);
}

__noreturn void kpanic(const char *msg, ...) {
    kputs("\n\n[KAVCORE PANIC] ");
    kputs(msg);
    kputs("\nSystem halted.\n");
    /* Dump stack trace */
    __asm__ volatile("cli");
    for(;;) __asm__ volatile("hlt");
}

/* ── ksnprintf (kernel snprintf) ──────────────────────────── */
int ksnprintf(char *buf, size_t size, const char *fmt, ...) {
    if (!buf || !size) return 0;
    size_t pos = 0;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);

    while (*fmt && pos < size - 1) {
        if (*fmt != '%') { buf[pos++] = *fmt++; continue; }
        fmt++;
        switch (*fmt++) {
        case 's': {
            const char *s = __builtin_va_arg(ap, const char*);
            if (!s) s = "(null)";
            while (*s && pos < size - 1) buf[pos++] = *s++;
            break;
        }
        case 'd': {
            int v = __builtin_va_arg(ap, int);
            char tmp[12]; int i = 0;
            if (v < 0) { if (pos < size-1) buf[pos++] = '-'; v = -v; }
            if (!v) { if (pos < size-1) buf[pos++] = '0'; break; }
            while (v) { tmp[i++] = '0' + v % 10; v /= 10; }
            while (i-- && pos < size-1) buf[pos++] = tmp[i];
            break;
        }
        case 'u': {
            unsigned v = __builtin_va_arg(ap, unsigned);
            char tmp[12]; int i = 0;
            if (!v) { if (pos < size-1) buf[pos++] = '0'; break; }
            while (v) { tmp[i++] = '0' + v % 10; v /= 10; }
            while (i-- && pos < size-1) buf[pos++] = tmp[i];
            break;
        }
        case 'x': case 'X': {
            uint64_t v = __builtin_va_arg(ap, uint64_t);
            const char *hex = "0123456789abcdef";
            char tmp[16]; int i = 0;
            if (!v) { if (pos < size-1) buf[pos++] = '0'; break; }
            while (v) { tmp[i++] = hex[v & 0xF]; v >>= 4; }
            while (i-- && pos < size-1) buf[pos++] = tmp[i];
            break;
        }
        case 'c': { buf[pos++] = (char)__builtin_va_arg(ap, int); break; }
        case '%': buf[pos++] = '%'; break;
        default: break;
        }
    }
    buf[pos] = '\0';
    __builtin_va_end(ap);
    return (int)pos;
}

/* ── Banner ───────────────────────────────────────────────── */
static void print_banner(void) {
    kputs("\n");
    kputs("  ██╗  ██╗ █████╗ ██╗   ██╗██████╗ ██╗   ██╗██╗  ██╗      ██████╗ ███████╗\n");
    kputs("  ██║ ██╔╝██╔══██╗██║   ██║██╔══██╗╚██╗ ██╔╝╚██╗██╔╝     ██╔═══██╗██╔════╝\n");
    kputs("  █████╔╝ ███████║██║   ██║██████╔╝ ╚████╔╝  ╚███╔╝      ██║   ██║███████╗\n");
    kputs("  ██╔═██╗ ██╔══██║╚██╗ ██╔╝██╔══██╗  ╚██╔╝   ██╔██╗     ██║   ██║╚════██║\n");
    kputs("  ██║  ██╗██║  ██║ ╚████╔╝ ██║  ██║   ██║   ██╔╝ ██╗    ╚██████╔╝███████║\n");
    kputs("  ╚═╝  ╚═╝╚═╝  ╚═╝  ╚═══╝  ╚═╝  ╚═╝   ╚═╝   ╚═╝  ╚═╝     ╚═════╝ ╚══════╝\n");
    kputs("\n  KavCore Kernel v1.0-Phantom | Secure Future of India\n");
    kputs("  ─────────────────────────────────────────────────────\n\n");
}

/* ── Multiboot2 info structure (simplified) ───────────────── */
typedef struct __packed {
    uint32_t total_size;
    uint32_t reserved;
} mb2_info_t;

typedef struct __packed {
    uint32_t type;
    uint32_t size;
} mb2_tag_t;

#define MB2_TAG_END             0
#define MB2_TAG_MEMORY_MAP      6
#define MB2_TAG_FRAMEBUFFER     8
#define MB2_TAG_BOOT_CMDLINE    1

/* ── Extern subsystem inits ───────────────────────────────── */
extern void mm_init(uint64_t memsize);
extern void idt_init(void);
extern void gdt_reload(void);
extern void apic_init(void);
extern void timer_init(uint32_t hz);
extern void sched_init(void);
extern void proc_init(void);
extern void vfs_init(void);
extern void kavfs_init(void);
extern void kavshield_init(void);
extern void kavai_init(void);
extern void hal_init(void);
extern void drivers_init(void);
extern void net_init(void);
extern void power_init(void);
extern int  spawn_init_process(void);

/* ── Detect memory from multiboot2 ───────────────────────── */
static uint64_t detect_memory(void *mb_info) {
    uint64_t total = 0;
    mb2_info_t *info = (mb2_info_t *)mb_info;
    mb2_tag_t  *tag  = (mb2_tag_t *)((uint8_t*)info + 8);

    while (tag->type != MB2_TAG_END) {
        if (tag->type == MB2_TAG_MEMORY_MAP) {
            /* Parse memory map entries */
            uint8_t *entries = (uint8_t*)tag + 16;
            uint32_t entry_size = *(uint32_t*)((uint8_t*)tag + 8);
            uint32_t n = (tag->size - 16) / entry_size;
            for (uint32_t i = 0; i < n; i++) {
                uint64_t base = *(uint64_t*)(entries + i*entry_size);
                uint64_t len  = *(uint64_t*)(entries + i*entry_size + 8);
                uint32_t type = *(uint32_t*)(entries + i*entry_size + 16);
                if (type == 1) total += len; /* available RAM */
                (void)base;
            }
        }
        /* Move to next tag (8-byte aligned) */
        uintptr_t next = (uintptr_t)tag + ALIGN_UP(tag->size, 8);
        tag = (mb2_tag_t *)next;
    }
    return total ? total : (256ULL * 1024 * 1024); /* fallback 256MB */
}

/* ── kernel_main ──────────────────────────────────────────── */
void kernel_main(void *mb_info, uint32_t mb_magic) {
    /* 1. Clear screen */
    for (int i = 0; i < VGA_COLS * VGA_ROWS; i++)
        VGA_BASE[i] = VGA_COLOR | ' ';

    print_banner();

    /* Verify multiboot magic */
    if (mb_magic != MB2_BOOTLOADER_MAGIC) {
        kputs("[WARN] Not loaded by multiboot2 bootloader\n");
    }

    kprintf("[INIT] KavCore %s booting...\n", KAVCORE_VERSION_STR);

    /* 2. Detect memory */
    uint64_t memsize = detect_memory(mb_info);
    kprintf("[MEM ] Detected %u MB RAM\n", (unsigned)(memsize >> 20));

    /* 3. Memory manager (buddy + slab) */
    kputs("[MM  ] Initializing memory manager...\n");
    mm_init(memsize);
    kputs("[MM  ] OK\n");

    /* 4. GDT / IDT */
    kputs("[ARCH] Loading GDT and IDT...\n");
    gdt_reload();
    idt_init();
    kputs("[ARCH] OK\n");

    /* 5. APIC */
    kputs("[IRQ ] Initializing APIC...\n");
    apic_init();
    kputs("[IRQ ] OK\n");

    /* 6. Timer */
    kputs("[TIME] Setting up timer at 250 Hz...\n");
    timer_init(250);
    kputs("[TIME] OK\n");

    /* 7. Scheduler */
    kputs("[SCHED] Initializing multi-algorithm scheduler...\n");
    sched_init();
    kputs("[SCHED] OK\n");

    /* 8. Process subsystem */
    kputs("[PROC] Initializing process manager...\n");
    proc_init();
    kputs("[PROC] OK\n");

    /* 9. VFS + KavFS */
    kputs("[VFS ] Initializing virtual filesystem...\n");
    vfs_init();
    kavfs_init();
    kputs("[VFS ] OK\n");

    /* 10. Security — KavShield */
    kputs("[SEC ] Initializing KavShield security layer...\n");
    kavshield_init();
    kputs("[SEC ] OK\n");

    /* 11. AI subsystem */
    kputs("[AI  ] Initializing KavAI kernel layer...\n");
    kavai_init();
    kputs("[AI  ] OK\n");

    /* 12. HAL + Drivers */
    kputs("[HAL ] Initializing hardware abstraction layer...\n");
    hal_init();
    drivers_init();
    kputs("[HAL ] OK\n");

    /* 13. Networking */
    kputs("[NET ] Initializing TCP/IP stack...\n");
    net_init();
    kputs("[NET ] OK\n");

    /* 14. Power management */
    kputs("[PWR ] Initializing ACPI power management...\n");
    power_init();
    kputs("[PWR ] OK\n");

    /* 15. Kernel ready */
    g_kernel_ready = true;
    kputs("\n[BOOT] KavCore kernel initialised successfully!\n");
    kputs("[BOOT] Spawning /sbin/init (PID 1)...\n");

    /* Enable interrupts */
    __asm__ volatile("sti");

    /* 16. Spawn init */
    int ret = spawn_init_process();
    if (ret != 0)
        kpanic("Failed to spawn init process (error %d)", ret);

    /* 17. Kernel idle loop */
    kputs("[IDLE] Entering scheduler idle loop\n");
    for (;;) {
        schedule();
        __asm__ volatile("hlt");
    }
}
