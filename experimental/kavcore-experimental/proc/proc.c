/* ============================================================
 * KAVRYX OS — proc.c  (Process & Thread Manager)
 * PCB/TCB lifecycle, fork, exec (ELF64), exit, signals
 * ============================================================ */

#include "../include/kernel.h"

/* ── Global process table ─────────────────────────────────── */
static pcb_t    *g_proc_table[MAX_PIDS];
static spinlock_t g_proc_lock = SPINLOCK_INIT;
static int32_t    g_next_pid  = 1;

/* ── Global thread table (TID → TCB) ─────────────────────── */
static tcb_t    *g_thread_table[65536];
static spinlock_t g_tid_lock   = SPINLOCK_INIT;
static int32_t    g_next_tid   = 1;

/* ── PID allocator ────────────────────────────────────────── */
static int32_t alloc_pid(void) {
    spin_lock(&g_proc_lock);
    int32_t pid = g_next_pid;
    while (g_proc_table[pid % MAX_PIDS] != NULL)
        pid = (pid % (MAX_PIDS - 1)) + 1;
    g_next_pid = (pid % (MAX_PIDS - 1)) + 1;
    spin_unlock(&g_proc_lock);
    return pid;
}

static int32_t alloc_tid(void) {
    spin_lock(&g_tid_lock);
    int32_t tid = g_next_tid++;
    if (g_next_tid >= 65536) g_next_tid = 1;
    spin_unlock(&g_tid_lock);
    return tid;
}

/* ── Kernel stack allocation ──────────────────────────────── */
static void *alloc_kstack(void) {
    /* 16 KB kernel stack + guard page */
    void *stack = kmalloc(STACK_SIZE + PAGE_SIZE);
    if (!stack) return NULL;
    /* Guard page at bottom: mark non-writable (TODO: page table update) */
    return (uint8_t*)stack + PAGE_SIZE;
}

static uint64_t canary_value(void) {
    /* Mix TSC + stack address for entropy */
    uint64_t tsc;
    __asm__ volatile("rdtsc; shl $32,%%rdx; or %%rdx,%%rax" : "=a"(tsc) :: "rdx");
    return tsc ^ 0xDEADBEEFCAFEBABEULL;
}

/* ── proc_create ─────────────────────────────────────────── */
pcb_t *proc_create(const char *name, const char *cmdline, creds_t *creds) {
    pcb_t *proc = (pcb_t *)kzalloc(sizeof(pcb_t));
    if (!proc) return NULL;

    proc->pid   = alloc_pid();
    proc->ppid  = 0;
    proc->state = PROC_READY;

    __builtin_strncpy(proc->name, name, sizeof(proc->name)-1);
    if (cmdline)
        __builtin_strncpy(proc->cmdline, cmdline, sizeof(proc->cmdline)-1);

    if (creds)
        proc->creds = *creds;
    else
        proc->creds = (creds_t){ .uid=0, .gid=0, .euid=0, .egid=0 };

    proc->sec.threat_score = 0;
    proc->sec.sandboxed    = false;

    proc->fd_lock = (spinlock_t)SPINLOCK_INIT;

    proc->start_time_ns = ktime_ns();

    spin_lock(&g_proc_lock);
    g_proc_table[proc->pid % MAX_PIDS] = proc;
    spin_unlock(&g_proc_lock);

    kprintf("[PROC] Created process '%s' PID=%d\n", name, proc->pid);
    return proc;
}

/* ── thread_create ───────────────────────────────────────── */
tcb_t *thread_create(pcb_t *proc, void (*entry)(void*), void *arg,
                      sched_policy_t pol, int prio) {
    tcb_t *t = (tcb_t *)kzalloc(sizeof(tcb_t));
    if (!t) return NULL;

    t->tid          = alloc_tid();
    t->pid          = proc->pid;
    t->policy       = pol;
    t->priority     = prio;
    t->cpu          = -1;   /* not yet assigned */
    t->cpu_affinity = 0xFFFFFFFFFFFFFFFFULL; /* any CPU */
    t->process      = proc;

    /* Allocate kernel stack */
    t->kstack      = alloc_kstack();
    t->kstack_size = STACK_SIZE;
    if (!t->kstack) { kfree(t); return NULL; }

    /* Stack canary */
    t->stack_canary = canary_value();
    *(uint64_t*)t->kstack = t->stack_canary;   /* bottom of stack */

    /* FPU state (512 bytes, 16-byte aligned) */
    t->fpu_state = kmalloc(512 + 16);
    if (t->fpu_state)
        t->fpu_state = (void*)ALIGN_UP((uintptr_t)t->fpu_state, 16);

    /* Set up initial CPU context */
    __builtin_memset(&t->ctx, 0, sizeof(cpu_context_t));
    t->ctx.rip    = (uint64_t)(uintptr_t)entry;
    t->ctx.rdi    = (uint64_t)(uintptr_t)arg;
    t->ctx.rsp    = (uint64_t)((uint8_t*)t->kstack + STACK_SIZE - 8);
    t->ctx.rflags = 0x202;  /* IF=1, reserved=1 */
    t->ctx.cs     = 0x08;   /* kernel code segment */
    t->ctx.ss     = 0x10;   /* kernel data segment */

    /* CFS initial vruntime = min_vruntime (set by scheduler) */
    t->vruntime   = 0;

    /* Add to process thread list */
    spin_lock(&g_proc_lock);
    t->next          = proc->thread_list;
    proc->thread_list = t;
    proc->thread_count++;
    spin_unlock(&g_proc_lock);

    /* Register in global thread table */
    spin_lock(&g_tid_lock);
    g_thread_table[t->tid % 65536] = t;
    spin_unlock(&g_tid_lock);

    /* Add to scheduler */
    sched_add(t, 0);   /* start on CPU 0 */

    return t;
}

/* ── proc_fork (copy-on-write) ───────────────────────────── */
pcb_t *proc_fork(pcb_t *parent) {
    pcb_t *child = (pcb_t *)kzalloc(sizeof(pcb_t));
    if (!child) return NULL;

    /* Copy parent PCB */
    *child = *parent;
    child->pid    = alloc_pid();
    child->ppid   = parent->pid;
    child->state  = PROC_READY;

    /* Reset relationships */
    child->children     = NULL;
    child->next_sibling = NULL;
    child->thread_list  = NULL;
    child->thread_count = 0;
    child->utime_ns     = 0;
    child->stime_ns     = 0;
    child->start_time_ns = ktime_ns();

    /* COW: share parent page table, mark all pages copy-on-write */
    /* TODO: duplicate page tables with COW bits */
    child->page_table_phys = parent->page_table_phys; /* shared until write */

    /* Copy file descriptors (increment ref counts) */
    for (int i = 0; i < MAX_FDS; i++) {
        if (parent->fds[i]) {
            child->fds[i] = parent->fds[i];
            child->fds[i]->ref_count++;
        }
    }

    /* Link child under parent */
    spin_lock(&g_proc_lock);
    child->next_sibling = parent->children;
    parent->children    = child;
    g_proc_table[child->pid % MAX_PIDS] = child;
    spin_unlock(&g_proc_lock);

    kprintf("[PROC] Forked PID=%d → child PID=%d\n", parent->pid, child->pid);
    return child;
}

/* ── ELF64 loader ────────────────────────────────────────── */
#define ELF_MAGIC   0x464C457F
#define ET_EXEC     2
#define PT_LOAD     1
#define EM_X86_64   62

typedef struct __packed {
    uint32_t magic;
    uint8_t  class;
    uint8_t  data;
    uint8_t  version;
    uint8_t  os_abi;
    uint8_t  pad[8];
    uint16_t type;
    uint16_t machine;
    uint32_t elf_version;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
} elf64_hdr_t;

typedef struct __packed {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t vaddr;
    uint64_t paddr;
    uint64_t filesz;
    uint64_t memsz;
    uint64_t align;
} elf64_phdr_t;

int proc_exec(pcb_t *proc, const char *path, char *const argv[], char *const envp[]) {
    /* Open binary */
    file_t *f = NULL;
    if (vfs_open(path, 0, 0, &f) != 0) {
        kprintf("[EXEC] Cannot open '%s'\n", path);
        return -1;
    }

    /* Read ELF header */
    elf64_hdr_t hdr;
    vfs_read(f, &hdr, sizeof(hdr));

    if (hdr.magic != ELF_MAGIC || hdr.machine != EM_X86_64 || hdr.type != ET_EXEC) {
        kprintf("[EXEC] Invalid ELF binary: %s\n", path);
        vfs_close(f);
        return -2;
    }

    /* Load program headers */
    for (int i = 0; i < hdr.phnum; i++) {
        elf64_phdr_t ph;
        file_t dummy = *f;
        dummy.pos = hdr.phoff + i * sizeof(elf64_phdr_t);
        vfs_read(&dummy, &ph, sizeof(ph));

        if (ph.type != PT_LOAD) continue;

        /* Allocate pages at ph.vaddr */
        size_t pages = ALIGN_UP(ph.memsz, PAGE_SIZE) / PAGE_SIZE;
        /* TODO: map pages at ph.vaddr in proc's address space */

        /* Copy segment data */
        dummy.pos = ph.offset;
        /* TODO: read ph.filesz bytes to ph.vaddr */
        /* Zero remainder (ph.memsz - ph.filesz) */
    }

    vfs_close(f);

    /* Update process entry point */
    /* Modify main thread RIP to hdr.entry */
    if (proc->thread_list)
        proc->thread_list->ctx.rip = hdr.entry;

    /* Set up user stack at top of user space */
    /* TODO: allocate user stack, push argv, envp, auxv */

    kprintf("[EXEC] Loaded '%s' entry=%x\n", path, hdr.entry);
    return 0;
}

/* ── proc_exit ───────────────────────────────────────────── */
void proc_exit(pcb_t *proc, int code) {
    kprintf("[PROC] PID=%d exiting with code %d\n", proc->pid, code);
    proc->exit_code = code;
    proc->state     = PROC_ZOMBIE;

    /* Close all file descriptors */
    for (int i = 0; i < MAX_FDS; i++) {
        if (proc->fds[i]) {
            vfs_close(proc->fds[i]);
            proc->fds[i] = NULL;
        }
    }

    /* Wake parent if waiting */
    if (proc->parent && proc->parent->state == PROC_BLOCKED)
        proc->parent->state = PROC_READY;

    /* Remove all threads */
    tcb_t *t = proc->thread_list;
    while (t) {
        tcb_t *next = t->next;
        sched_remove(t);
        t = next;
    }

    schedule();
    __builtin_unreachable();
}

/* ── proc_find ───────────────────────────────────────────── */
pcb_t *proc_find(int32_t pid) {
    if (pid <= 0 || pid >= MAX_PIDS) return NULL;
    return g_proc_table[pid % MAX_PIDS];
}

/* ── proc_kill ───────────────────────────────────────────── */
int proc_kill(int32_t pid, int sig) {
    pcb_t *proc = proc_find(pid);
    if (!proc) return -1;
    proc->signals.pending |= (1ULL << (sig & 63));
    if (proc->state == PROC_BLOCKED)
        proc->state = PROC_READY;
    return 0;
}

/* ── thread_yield / sleep / wake ─────────────────────────── */
void thread_yield(void) {
    schedule();
}

void thread_sleep(uint64_t ns) {
    /* Mark current thread blocked until ktime_ns() + ns */
    tcb_t *cur = sched_next(0);  /* get current */
    if (!cur) return;
    cur->wait_reason = 1; /* sleeping */
    cur->process->state = PROC_BLOCKED;
    schedule();
}

void thread_wake(tcb_t *t) {
    if (!t) return;
    t->wait_reason = 0;
    if (t->process) t->process->state = PROC_READY;
    sched_add(t, 0);
}

int thread_join(tcb_t *t, int *ret) {
    if (!t) return -1;
    while (t->process && t->process->state != PROC_ZOMBIE)
        thread_yield();
    if (ret) *ret = t->process ? t->process->exit_code : 0;
    return 0;
}

void thread_exit(tcb_t *t, int code) {
    if (t && t->process)
        proc_exit(t->process, code);
    for(;;) __asm__ volatile("hlt");
}

/* ── spawn_init_process ──────────────────────────────────── */
int spawn_init_process(void) {
    creds_t root_creds = { .uid=0, .gid=0, .euid=0, .egid=0,
                           .caps=0xFFFFFFFFFFFFFFFFULL };
    pcb_t *init = proc_create("init", "/sbin/init", &root_creds);
    if (!init) return -1;

    /* Create main thread for init */
    /* In real boot: exec /sbin/init ELF */
    /* For ISO demo: spawn a userspace launcher */
    proc_exec(init, "/sbin/init", NULL, NULL);
    return 0;
}

/* ── proc_init ───────────────────────────────────────────── */
void proc_init(void) {
    __builtin_memset(g_proc_table, 0, sizeof(g_proc_table));
    __builtin_memset(g_thread_table, 0, sizeof(g_thread_table));
    g_next_pid = 1;
    g_next_tid = 1;
    kputs("[PROC] Process manager initialised\n");
}
