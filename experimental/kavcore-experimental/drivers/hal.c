/* ============================================================
 * KAVRYX OS — hal.c + drivers.c
 * Hardware Abstraction Layer + Driver initialization
 * ============================================================ */

#include "../include/kernel.h"

/* ── PCI config space access ─────────────────────────────── */
#define PCI_CONFIG_ADDRESS  0xCF8
#define PCI_CONFIG_DATA     0xCFC

static inline void outl(uint16_t port, uint32_t val) {
    __asm__ volatile("outl %0,%1" :: "a"(val), "dN"(port));
}
static inline uint32_t inl(uint16_t port) {
    uint32_t v;
    __asm__ volatile("inl %1,%0" : "=a"(v) : "dN"(port));
    return v;
}
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0,%1" :: "a"(val), "dN"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t v;
    __asm__ volatile("inb %1,%0" : "=a"(v) : "dN"(port));
    return v;
}

uint32_t pci_read(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t reg) {
    uint32_t addr = (1u<<31)|(bus<<16)|(dev<<11)|(fn<<8)|(reg&0xFC);
    outl(PCI_CONFIG_ADDRESS, addr);
    return inl(PCI_CONFIG_DATA);
}

void pci_write(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t reg, uint32_t val) {
    uint32_t addr = (1u<<31)|(bus<<16)|(dev<<11)|(fn<<8)|(reg&0xFC);
    outl(PCI_CONFIG_ADDRESS, addr);
    outl(PCI_CONFIG_DATA, val);
}

/* ── PCI device table ────────────────────────────────────── */
#define MAX_PCI_DEVICES 256

typedef struct {
    uint8_t  bus, dev, fn;
    uint16_t vendor_id, device_id;
    uint8_t  class_code, subclass, prog_if;
    char     name[64];
} pci_device_t;

static pci_device_t g_pci_devices[MAX_PCI_DEVICES];
static int          g_pci_count = 0;

static const char *pci_class_name(uint8_t cls, uint8_t sub) {
    switch (cls) {
    case 0x01:
        switch (sub) {
        case 0x01: return "IDE Controller";
        case 0x06: return "SATA/AHCI Controller";
        case 0x08: return "NVMe Controller";
        default:   return "Storage Controller";
        }
    case 0x02:
        switch (sub) {
        case 0x00: return "Ethernet Controller";
        case 0x80: return "Network Controller";
        default:   return "Network Controller";
        }
    case 0x03:
        switch (sub) {
        case 0x00: return "VGA Controller";
        case 0x02: return "GPU (3D Controller)";
        default:   return "Display Controller";
        }
    case 0x04: return "Multimedia Controller";
    case 0x06:
        switch (sub) {
        case 0x00: return "Host Bridge";
        case 0x01: return "ISA Bridge";
        case 0x04: return "PCI-to-PCI Bridge";
        default:   return "Bridge";
        }
    case 0x0C:
        switch (sub) {
        case 0x03: return "USB Controller";
        case 0x05: return "SMBus Controller";
        default:   return "Serial Bus Controller";
        }
    case 0x0D: return "Wireless Controller";
    default:   return "Unknown Device";
    }
}

static void pci_enumerate(void) {
    g_pci_count = 0;
    for (uint16_t bus = 0; bus < 256 && g_pci_count < MAX_PCI_DEVICES; bus++) {
        for (uint8_t dev = 0; dev < 32; dev++) {
            for (uint8_t fn = 0; fn < 8; fn++) {
                uint32_t id = pci_read(bus, dev, fn, 0x00);
                if ((id & 0xFFFF) == 0xFFFF) continue;

                pci_device_t *d = &g_pci_devices[g_pci_count++];
                d->bus       = bus;
                d->dev       = dev;
                d->fn        = fn;
                d->vendor_id = id & 0xFFFF;
                d->device_id = (id >> 16) & 0xFFFF;

                uint32_t class_reg = pci_read(bus, dev, fn, 0x08);
                d->class_code = (class_reg >> 24) & 0xFF;
                d->subclass   = (class_reg >> 16) & 0xFF;
                d->prog_if    = (class_reg >>  8) & 0xFF;

                const char *nm = pci_class_name(d->class_code, d->subclass);
                ksnprintf(d->name, sizeof(d->name),
                    "%04X:%04X %s", d->vendor_id, d->device_id, nm);

                kprintf("[PCI ] %02x:%02x.%x  %s\n",
                        bus, dev, fn, d->name);

                /* Only fn 0 unless multi-function */
                if (fn == 0) {
                    uint32_t hdr = pci_read(bus, dev, fn, 0x0C);
                    if (!((hdr >> 16) & 0x80)) break;
                }
                if (g_pci_count >= MAX_PCI_DEVICES) goto done;
            }
        }
    }
done:
    kprintf("[PCI ] Enumerated %d devices\n", g_pci_count);
}

/* ── PS/2 Keyboard driver ────────────────────────────────── */
#define PS2_DATA    0x60
#define PS2_STATUS  0x64
#define PS2_CMD     0x64

static char kbd_scancode_to_ascii[128] = {
    0,  27, '1','2','3','4','5','6','7','8','9','0','-','=', 8,
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,  'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,  '\\','z','x','c','v','b','n','m',',','.','/', 0,
    '*', 0, ' '
};

static void kbd_irq_handler(int irq, void *data) {
    (void)irq; (void)data;
    uint8_t sc = inb(PS2_DATA);
    if (sc & 0x80) return; /* key release */
    if (sc < 128) {
        char c = kbd_scancode_to_ascii[sc];
        if (c) {
            /* TODO: push to keyboard input buffer */
            (void)c;
        }
    }
}

static void kbd_init(void) {
    /* Flush output buffer */
    while (inb(PS2_STATUS) & 0x01) inb(PS2_DATA);
    /* Enable keyboard */
    outb(PS2_CMD, 0xAE);
    irq_register(1, kbd_irq_handler, NULL, "ps2-keyboard", 0);
    kputs("[KBD ] PS/2 keyboard initialized\n");
}

/* ── VGA text mode driver ────────────────────────────────── */
#define VGA_COLS 80
#define VGA_ROWS 25
#define VGA_REG_SEL  0x3D4
#define VGA_REG_DATA 0x3D5

static void vga_set_cursor(int row, int col) {
    uint16_t pos = row * VGA_COLS + col;
    outb(VGA_REG_SEL,  14);
    outb(VGA_REG_DATA, (pos >> 8) & 0xFF);
    outb(VGA_REG_SEL,  15);
    outb(VGA_REG_DATA,  pos & 0xFF);
}

static void vga_driver_init(void) {
    vga_set_cursor(0, 0);
    kputs("[VGA ] Text mode driver initialized (80x25)\n");
}

/* ── Serial UART driver (COM1) ───────────────────────────── */
#define UART_COM1   0x3F8

static void uart_init(void) {
    outb(UART_COM1+1, 0x00); /* disable interrupts */
    outb(UART_COM1+3, 0x80); /* DLAB on */
    outb(UART_COM1+0, 0x03); /* baud 38400 */
    outb(UART_COM1+1, 0x00);
    outb(UART_COM1+3, 0x03); /* 8N1 */
    outb(UART_COM1+2, 0xC7); /* FIFO */
    outb(UART_COM1+4, 0x0B); /* enable */
    kputs("[UART] COM1 initialized at 38400 baud\n");
}

void uart_putchar(char c) {
    while (!(inb(UART_COM1+5) & 0x20));
    outb(UART_COM1, c);
}

/* ── ACPI Power management ───────────────────────────────── */
#define ACPI_PM1A_CNT  0x0004
#define ACPI_SLP_EN    (1<<13)
#define ACPI_SLP_TYP5  (0x7<<10)  /* S5 = power off */

void power_off(void) {
    kputs("[PWR ] Shutting down via ACPI...\n");
    /* Try ACPI shutdown (SLP_TYP S5) */
    /* In real impl: parse FADT for PM1a_CNT_BLK address */
    outl(0xB004, 0x2000); /* QEMU power off port */
    outl(0x604,  0x2000); /* Alternative QEMU port */
    /* If ACPI fails: halt */
    __asm__ volatile("cli; hlt");
}

void power_reboot(void) {
    kputs("[PWR ] Rebooting via keyboard controller...\n");
    /* Pulse keyboard controller reset line */
    while (inb(0x64) & 0x02);
    outb(0x64, 0xFE);
    /* If that fails: triple fault */
    __asm__ volatile("int $0");
}

void power_init(void) {
    kputs("[PWR ] ACPI power management initialized\n");
}

/* ── NVMe stub driver ────────────────────────────────────── */
static void nvme_probe(pci_device_t *d) {
    (void)d;
    kputs("[NVME] NVMe controller detected\n");
    /* TODO: full NVMe init: identify, namespace, queue setup */
}

/* ── AHCI (SATA) stub driver ─────────────────────────────── */
static void ahci_probe(pci_device_t *d) {
    (void)d;
    kputs("[AHCI] AHCI SATA controller detected\n");
    /* TODO: port enumeration, DMA setup */
}

/* ── E1000 network stub driver ───────────────────────────── */
static void e1000_probe(pci_device_t *d) {
    (void)d;
    kputs("[NET ] Intel E1000 NIC detected\n");
    /* TODO: MMIO map, RX/TX ring setup, IRQ */
}

/* ── USB (XHCI) stub driver ──────────────────────────────── */
static void xhci_probe(pci_device_t *d) {
    (void)d;
    kputs("[USB ] xHCI USB 3.x controller detected\n");
    /* TODO: port reset, slot enable, endpoint setup */
}

/* ── Driver probe dispatcher ─────────────────────────────── */
static void probe_pci_device(pci_device_t *d) {
    switch (d->class_code) {
    case 0x01: /* Storage */
        if (d->subclass == 0x08) nvme_probe(d);
        else if (d->subclass == 0x06) ahci_probe(d);
        break;
    case 0x02: /* Network */
        if (d->vendor_id == 0x8086 &&
            (d->device_id == 0x100E || d->device_id == 0x100F ||
             d->device_id == 0x10D3))
            e1000_probe(d);
        break;
    case 0x0C: /* Serial bus */
        if (d->subclass == 0x03) xhci_probe(d);
        break;
    }
}

/* ── Network stack stub ──────────────────────────────────── */
void net_init(void) {
    kputs("[NET ] TCP/IP stack initialized (stub)\n");
    /* TODO: full lwIP or custom TCP/IP stack */
}

/* ── hal_init ────────────────────────────────────────────── */
void hal_init(void) {
    kputs("[HAL ] Initializing hardware abstraction layer...\n");
    uart_init();
    vga_driver_init();
    kbd_init();
    kputs("[HAL ] HAL ready\n");
}

/* ── drivers_init ────────────────────────────────────────── */
void drivers_init(void) {
    kputs("[DRV ] Enumerating PCI bus...\n");
    pci_enumerate();
    kputs("[DRV ] Probing PCI devices...\n");
    for (int i = 0; i < g_pci_count; i++)
        probe_pci_device(&g_pci_devices[i]);
    kputs("[DRV ] Driver initialization complete\n");
}
