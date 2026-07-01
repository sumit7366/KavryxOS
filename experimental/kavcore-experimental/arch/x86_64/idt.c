/* ============================================================
 * KAVRYX OS — idt.c  (Interrupt Descriptor Table + APIC + Timer)
 * IDT 256 entries, APIC init, PIT/LAPIC timer at 250Hz
 * ============================================================ */

#include "../include/kernel.h"

/* ── IDT entry (16 bytes) ─────────────────────────────────── */
typedef struct __packed {
    uint16_t offset_lo;
    uint16_t selector;
    uint8_t  ist;       /* Interrupt Stack Table index */
    uint8_t  flags;     /* type + DPL + P */
    uint16_t offset_mid;
    uint32_t offset_hi;
    uint32_t zero;
} idt_entry_t;

typedef struct __packed {
    uint16_t  limit;
    uintptr_t base;
} idt_ptr_t;

static idt_entry_t g_idt[256];
static idt_ptr_t   g_idt_ptr;

/* ── IRQ descriptor table ─────────────────────────────────── */
static irq_desc_t g_irqs[256];
static spinlock_t g_irq_lock = SPINLOCK_INIT;

/* ── APIC MMIO base ───────────────────────────────────────── */
#define LAPIC_BASE      0xFEE00000UL
#define LAPIC_ID        0x020
#define LAPIC_VERSION   0x030
#define LAPIC_TPR       0x080
#define LAPIC_EOI       0x0B0
#define LAPIC_SVR       0x0F0
#define LAPIC_TIMER     0x320
#define LAPIC_TDCR      0x3E0
#define LAPIC_TICR      0x380
#define LAPIC_TCCR      0x390

#define LAPIC_SVR_ENABLE    BIT(8)
#define LAPIC_TIMER_PERIODIC BIT(17)
#define LAPIC_DIVIDE_16     0x03

static volatile uint32_t *g_lapic = (volatile uint32_t *)(LAPIC_BASE + 0xFFFFFFFF80000000ULL);

static void lapic_write(uint32_t reg, uint32_t val) {
    g_lapic[reg / 4] = val;
}
static uint32_t lapic_read(uint32_t reg) {
    return g_lapic[reg / 4];
}
static void lapic_eoi(void) {
    lapic_write(LAPIC_EOI, 0);
}

/* ── IDT gate setup ───────────────────────────────────────── */
static void idt_set_gate(int vec, uint64_t handler, uint8_t flags) {
    g_idt[vec].offset_lo  = handler & 0xFFFF;
    g_idt[vec].selector   = 0x08;  /* kernel code segment */
    g_idt[vec].ist        = 0;
    g_idt[vec].flags      = flags;
    g_idt[vec].offset_mid = (handler >> 16) & 0xFFFF;
    g_idt[vec].offset_hi  = (handler >> 32) & 0xFFFFFFFF;
    g_idt[vec].zero       = 0;
}

/* ── ISR stub declarations (defined in isr_stubs.asm) ────── */
extern void isr0(void);  extern void isr1(void);  extern void isr2(void);
extern void isr3(void);  extern void isr4(void);  extern void isr5(void);
extern void isr6(void);  extern void isr7(void);  extern void isr8(void);
extern void isr13(void); extern void isr14(void);
extern void irq0(void);  extern void irq1(void);  extern void irq_spurious(void);
extern void syscall_entry(void);

/* ── C-level exception dispatcher ────────────────────────── */
static const char *exception_names[32] = {
    "Divide by Zero",       "Debug",                "NMI",
    "Breakpoint",           "Overflow",             "Bound Range",
    "Invalid Opcode",       "Device Not Available", "Double Fault",
    "Coprocessor Overrun",  "Invalid TSS",          "Segment Not Present",
    "Stack Fault",          "General Protection",   "Page Fault",
    "Reserved",             "x87 FP",               "Alignment Check",
    "Machine Check",        "SIMD FP",              "Virtualisation",
    "Control Protection",   "Reserved",             "Reserved",
    "Reserved",             "Reserved",             "Reserved",
    "Reserved",             "HV Injection",         "VMM Comm",
    "Security",             "Reserved"
};

void exception_handler(int vec, uint64_t error_code, uint64_t rip,
                        uint64_t rsp, uint64_t rflags) {
    kprintf("\n[EXCEPTION] #%d %s\n", vec,
            vec < 32 ? exception_names[vec] : "Unknown");
    kprintf("  Error code: 0x%x\n", error_code);
    kprintf("  RIP: 0x%x  RSP: 0x%x  RFLAGS: 0x%x\n", rip, rsp, rflags);

    if (vec == 14) {  /* Page fault */
        uint64_t cr2;
        __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        kprintf("  Fault address (CR2): 0x%x\n", cr2);
        /* TODO: handle COW, demand paging */
    }

    if (vec <= 7 || vec == 16 || vec == 17 || vec == 19) {
        /* Send SIGSEGV to current process */
        int cpu = 0;
        tcb_t *cur = sched_next(cpu);
        if (cur && cur->process) {
            proc_kill(cur->process->pid, 11);  /* SIGSEGV */
            schedule();
            return;
        }
    }

    kpanic("Unhandled exception %d", vec);
}

/* ── IRQ dispatcher ───────────────────────────────────────── */
void irq_dispatch(int irq) {
    lapic_eoi();

    spin_lock(&g_irq_lock);
    irq_desc_t *desc = &g_irqs[irq];
    irq_handler_t handler = desc->handler;
    void *data = desc->data;
    if (desc->enabled) desc->count++;
    spin_unlock(&g_irq_lock);

    if (handler)
        handler(irq, data);
}

/* ── IRQ API ──────────────────────────────────────────────── */
int irq_register(int irq, irq_handler_t h, void *data,
                  const char *name, uint32_t flags) {
    if (irq < 0 || irq >= 256) return -1;
    spin_lock(&g_irq_lock);
    g_irqs[irq].handler = h;
    g_irqs[irq].data    = data;
    g_irqs[irq].flags   = flags;
    g_irqs[irq].enabled = true;
    g_irqs[irq].count   = 0;
    __builtin_strncpy(g_irqs[irq].name, name, sizeof(g_irqs[irq].name)-1);
    spin_unlock(&g_irq_lock);
    return 0;
}

void irq_unregister(int irq) {
    if (irq < 0 || irq >= 256) return;
    spin_lock(&g_irq_lock);
    __builtin_memset(&g_irqs[irq], 0, sizeof(irq_desc_t));
    spin_unlock(&g_irq_lock);
}

void irq_enable(int irq)  { if (irq>=0 && irq<256) g_irqs[irq].enabled = true; }
void irq_disable(int irq) { if (irq>=0 && irq<256) g_irqs[irq].enabled = false; }

/* ── Timer IRQ handler ────────────────────────────────────── */
static volatile uint64_t g_ticks = 0;
static volatile uint64_t g_uptime_ns = 0;

static void timer_irq_handler(int irq, void *data) {
    (void)irq; (void)data;
    g_ticks++;
    g_uptime_ns += 4000000ULL;  /* +4ms per tick at 250Hz */
    sched_tick();
}

uint64_t ktime_ns(void) {
    /* High-resolution: LAPIC timer + RDTSC */
    uint64_t tsc;
    __asm__ volatile("rdtsc; shlq $32,%%rdx; orq %%rdx,%%rax"
                     : "=a"(tsc) :: "rdx");
    return g_uptime_ns + (tsc % 4000000ULL);
}

uint64_t ktime_ms(void) { return g_uptime_ns / 1000000ULL; }

/* ── APIC init ────────────────────────────────────────────── */
void apic_init(void) {
    /* Enable LAPIC */
    lapic_write(LAPIC_SVR, lapic_read(LAPIC_SVR) | LAPIC_SVR_ENABLE | 0xFF);

    /* Mask all LVT entries except timer */
    /* TODO: full LVT configuration */

    kprintf("[APIC] LAPIC ID=0x%x version=0x%x\n",
            lapic_read(LAPIC_ID), lapic_read(LAPIC_VERSION));
}

/* ── Timer init ───────────────────────────────────────────── */
void timer_init(uint32_t hz) {
    /* Configure LAPIC timer in periodic mode */
    lapic_write(LAPIC_TDCR, LAPIC_DIVIDE_16);

    /* Calibrate using PIT (simplified: assume 1GHz bus) */
    uint32_t bus_freq = 1000000000UL;  /* TODO: real calibration */
    uint32_t initial_count = bus_freq / 16 / hz;

    lapic_write(LAPIC_TIMER, 0x20 | LAPIC_TIMER_PERIODIC);  /* vector 32 */
    lapic_write(LAPIC_TICR, initial_count);

    /* Register timer IRQ */
    irq_register(0, timer_irq_handler, NULL, "lapic-timer", 0);

    kprintf("[TIME] LAPIC timer: %u Hz (initial_count=%u)\n", hz, initial_count);
}

/* ── GDT reload ───────────────────────────────────────────── */
void gdt_reload(void) {
    /* GDT was set up in assembly boot; just reload segment registers */
    __asm__ volatile(
        "mov $0x10, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%fs\n"
        "mov %%ax, %%gs\n"
        "mov %%ax, %%ss\n"
        :: : "ax"
    );
}

/* ── idt_init ─────────────────────────────────────────────── */
void idt_init(void) {
    __builtin_memset(g_idt,  0, sizeof(g_idt));
    __builtin_memset(g_irqs, 0, sizeof(g_irqs));

    /* CPU exceptions (0–31): present, ring 0, interrupt gate */
    uint8_t int_gate = 0x8E;  /* P=1, DPL=0, type=0xE (64-bit interrupt) */

    /* Install exception stubs */
    idt_set_gate(0,  (uint64_t)(uintptr_t)isr0,  int_gate);
    idt_set_gate(1,  (uint64_t)(uintptr_t)isr1,  int_gate);
    idt_set_gate(2,  (uint64_t)(uintptr_t)isr2,  int_gate);
    idt_set_gate(3,  (uint64_t)(uintptr_t)isr3,  0x8F);  /* trap, ring 3 */
    idt_set_gate(4,  (uint64_t)(uintptr_t)isr4,  int_gate);
    idt_set_gate(5,  (uint64_t)(uintptr_t)isr5,  int_gate);
    idt_set_gate(6,  (uint64_t)(uintptr_t)isr6,  int_gate);
    idt_set_gate(7,  (uint64_t)(uintptr_t)isr7,  int_gate);
    idt_set_gate(8,  (uint64_t)(uintptr_t)isr8,  int_gate);
    idt_set_gate(13, (uint64_t)(uintptr_t)isr13, int_gate);
    idt_set_gate(14, (uint64_t)(uintptr_t)isr14, int_gate);

    /* IRQs (32–47): hardware interrupts */
    idt_set_gate(32, (uint64_t)(uintptr_t)irq0,  int_gate);  /* timer */
    idt_set_gate(33, (uint64_t)(uintptr_t)irq1,  int_gate);  /* keyboard */

    /* Spurious vector (255) */
    idt_set_gate(255, (uint64_t)(uintptr_t)irq_spurious, int_gate);

    /* Syscall vector (0x80) — ring 3 callable */
    idt_set_gate(0x80, (uint64_t)(uintptr_t)syscall_entry, 0xEE);

    /* Load IDT */
    g_idt_ptr.limit = sizeof(g_idt) - 1;
    g_idt_ptr.base  = (uintptr_t)g_idt;
    __asm__ volatile("lidt (%0)" :: "r"(&g_idt_ptr) : "memory");

    kputs("[IDT ] Interrupt Descriptor Table loaded (256 entries)\n");
}
