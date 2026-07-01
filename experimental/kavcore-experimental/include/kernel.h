/* ============================================================
 * KAVRYX OS — KavCore Kernel Master Header
 * Version: 1.0 (Phantom)
 * Architecture: x86_64 primary, ARM64 secondary
 * License: Proprietary — Kavryx OS Project
 * ============================================================ */

#ifndef _KAVCORE_KERNEL_H
#define _KAVCORE_KERNEL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* ── Freestanding type definitions ───────────────────────── */
typedef int64_t  ssize_t;
typedef int64_t  off_t;
typedef uint32_t mode_t;
typedef uint32_t uid_t;
typedef uint32_t gid_t;
typedef int32_t  pid_t;

/* ── Error codes ──────────────────────────────────────────── */
#define EPERM    1
#define ENOENT   2
#define ESRCH    3
#define EINTR    4
#define EIO      5
#define EBADF    9
#define ENOMEM   12
#define EACCES   13
#define EFAULT   14
#define EBUSY    16
#define EEXIST   17
#define ENODEV   19
#define EINVAL   22
#define EMFILE   24
#define ENOSPC   28
#define ESPIPE   29
#define ENOSYS   38

/* ── Compiler helpers ─────────────────────────────────────── */
#define __packed        __attribute__((packed))
#define __aligned(n)    __attribute__((aligned(n)))
#define __noreturn      __attribute__((noreturn))
#define __used          __attribute__((used))
#define __weak          __attribute__((weak))
#define likely(x)       __builtin_expect(!!(x), 1)
#define unlikely(x)     __builtin_expect(!!(x), 0)
#define ARRAY_SIZE(x)   (sizeof(x) / sizeof((x)[0]))
#define MIN(a,b)        ((a) < (b) ? (a) : (b))
#define MAX(a,b)        ((a) > (b) ? (a) : (b))
#define ALIGN_UP(x,a)   (((x) + (a)-1) & ~((a)-1))
#define ALIGN_DOWN(x,a) ((x) & ~((a)-1))
#define BIT(n)          (1ULL << (n))
/* ── NULL guard ───────────────────────────────────────────── */
#ifndef NULL
#define NULL ((void*)0)
#endif

/* ── Kernel version ───────────────────────────────────────── */
#define KAVCORE_VERSION_MAJOR   1
#define KAVCORE_VERSION_MINOR   0
#define KAVCORE_CODENAME        "Phantom"
#define KAVCORE_VERSION_STR     "1.0-Phantom"

/* ── Architecture constants (x86_64) ─────────────────────── */
#define PAGE_SIZE       4096UL
#define PAGE_SHIFT      12
#define PAGE_MASK       (~(PAGE_SIZE - 1))
#define KERNEL_BASE     0xFFFFFFFF80000000ULL
#define USER_SPACE_END  0x00007FFFFFFFFFFFULL
#define STACK_SIZE      (16 * 1024)         /* 16 KB kernel stack per thread */
#define MAX_PIDS        32768
#define MAX_THREADS     1048576
#define MAX_FDS         1024
#define MAX_SIGNALS     64

/* ── Memory zones ─────────────────────────────────────────── */
typedef enum {
    ZONE_DMA    = 0,    /* 0–16MB */
    ZONE_DMA32  = 1,    /* 16MB–4GB */
    ZONE_NORMAL = 2,    /* 4GB+ */
    ZONE_COUNT  = 3
} mem_zone_t;

/* ── Page flags ───────────────────────────────────────────── */
#define PAGE_PRESENT    BIT(0)
#define PAGE_WRITABLE   BIT(1)
#define PAGE_USER       BIT(2)
#define PAGE_ACCESSED   BIT(5)
#define PAGE_DIRTY      BIT(6)
#define PAGE_HUGE       BIT(7)
#define PAGE_NX         BIT(63)

/* ── VMA protection flags ─────────────────────────────────── */
#define PROT_NONE       0x00
#define PROT_READ       0x01
#define PROT_WRITE      0x02
#define PROT_EXEC       0x04

/* ── Process states ───────────────────────────────────────── */
typedef enum {
    PROC_RUNNING    = 0,
    PROC_READY      = 1,
    PROC_BLOCKED    = 2,
    PROC_ZOMBIE     = 3,
    PROC_DEAD       = 4,
    PROC_STOPPED    = 5
} proc_state_t;

/* ── Scheduling policies ──────────────────────────────────── */
typedef enum {
    SCHED_NORMAL    = 0,
    SCHED_FIFO      = 1,
    SCHED_RR        = 2,
    SCHED_DEADLINE  = 3,
    SCHED_IDLE      = 4,
    SCHED_BATCH     = 5
} sched_policy_t;

/* ── Spinlock ─────────────────────────────────────────────── */
typedef struct { volatile int lock; } spinlock_t;
#define SPINLOCK_INIT   { .lock = 0 }
static inline void spin_lock(spinlock_t *s) {
    while (__atomic_test_and_set(&s->lock, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("pause");
    }
}
static inline void spin_unlock(spinlock_t *s) {
    __atomic_clear(&s->lock, __ATOMIC_RELEASE);
}

/* ── Mutex ────────────────────────────────────────────────── */
typedef struct {
    volatile int    locked;
    int             owner_tid;
} mutex_t;

/* ── Wait queue ───────────────────────────────────────────── */
struct wait_queue_entry {
    struct tcb             *thread;
    struct wait_queue_entry *next;
};
typedef struct {
    struct wait_queue_entry *head;
    spinlock_t               lock;
} wait_queue_t;

/* ── RB-tree node (for VMAs, scheduler) ──────────────────── */
typedef struct rb_node {
    struct rb_node *left, *right, *parent;
    int             color;  /* 0=black, 1=red */
} rb_node_t;
typedef struct { rb_node_t *root; } rb_tree_t;

/* ── Forward declarations ─────────────────────────────────── */
struct pcb;
struct tcb;
struct vma;
struct file;
struct inode;
struct dentry;
struct superblock;
struct ai_context;

/* ── Credentials ──────────────────────────────────────────── */
typedef struct {
    uint32_t uid, gid;
    uint32_t euid, egid;
    uint32_t suid, sgid;
    uint64_t caps;          /* POSIX capability bitmask */
} creds_t;

/* ── CPU saved context (x86_64) ──────────────────────────── */
typedef struct __packed {
    uint64_t r15, r14, r13, r12;
    uint64_t rbp, rbx;
    uint64_t r11, r10, r9, r8;
    uint64_t rax, rcx, rdx, rsi, rdi;
    uint64_t rip, cs, rflags, rsp, ss;
    /* FPU/SSE state saved separately via FXSAVE */
} cpu_context_t;

/* ── Virtual Memory Area ──────────────────────────────────── */
typedef struct vma {
    uintptr_t       start, end;
    uint32_t        prot;       /* PROT_* flags */
    uint32_t        flags;
    struct file    *file;       /* backing file or NULL for anon */
    off_t           offset;
    rb_node_t       rb;
    struct vma     *next;
} vma_t;

/* ── Signal table ─────────────────────────────────────────── */
typedef struct {
    void   (*handlers[MAX_SIGNALS])(int);
    uint64_t pending;
    uint64_t blocked;
} signal_table_t;

/* ── AI context per process ───────────────────────────────── */
typedef struct ai_context {
    uint32_t    model_id;
    uint32_t    flags;
    void       *session_data;
    size_t      session_size;
} ai_ctx_t;

/* ── Security context per process ────────────────────────── */
typedef struct {
    char     profile[128];  /* AppArmor-like MAC profile name */
    uint32_t threat_score;
    uint32_t sandbox_flags;
    bool     sandboxed;
} sec_ctx_t;

/* ── Process Control Block (PCB) ─────────────────────────── */
typedef struct pcb {
    /* Identity */
    int32_t         pid;
    int32_t         ppid;
    char            name[256];
    char            cmdline[1024];
    proc_state_t    state;

    /* Credentials & security */
    creds_t         creds;
    sec_ctx_t       sec;
    ai_ctx_t        ai;

    /* Memory */
    uintptr_t       page_table_phys;
    rb_tree_t       vma_tree;
    size_t          vm_size;
    size_t          rss;            /* resident set size */

    /* File descriptors */
    struct file    *fds[MAX_FDS];
    spinlock_t      fd_lock;

    /* Signals */
    signal_table_t  signals;

    /* Thread list */
    struct tcb     *thread_list;
    uint32_t        thread_count;

    /* Relationships */
    struct pcb     *parent;
    struct pcb     *children;
    struct pcb     *next_sibling;

    /* Timing */
    uint64_t        utime_ns;
    uint64_t        stime_ns;
    uint64_t        start_time_ns;

    /* Exit */
    int             exit_code;
    struct pcb     *next;   /* global process list */
} pcb_t;

/* ── Thread Control Block (TCB) ──────────────────────────── */
typedef struct tcb {
    /* Identity */
    int32_t         tid;
    int32_t         pid;
    char            name[64];

    /* Scheduling */
    sched_policy_t  policy;
    int             priority;       /* 0–139 (0=highest RT) */
    int             nice;           /* -20 to +19 */
    uint64_t        vruntime;       /* CFS */
    uint64_t        deadline_ns;    /* EDF */
    uint64_t        period_ns;
    uint64_t        runtime_ns;
    uint64_t        timeslice_ns;
    uint64_t        last_run_ns;

    /* CPU */
    int             cpu;            /* current CPU */
    uint64_t        cpu_affinity;   /* bitmask */
    cpu_context_t   ctx;
    void           *fpu_state;      /* 512B FXSAVE area */

    /* Stack */
    void           *kstack;
    size_t          kstack_size;

    /* Kernel stack canary */
    uint64_t        stack_canary;

    /* Wait */
    wait_queue_t   *wait_queue;
    int             wait_reason;

    /* RB node (for scheduler tree) */
    rb_node_t       sched_node;

    /* Links */
    struct pcb     *process;
    struct tcb     *next;           /* thread list in process */
    struct tcb     *sched_next;     /* per-CPU run queue */
} tcb_t;

/* ── Buddy allocator constants ────────────────────────────── */
#define BUDDY_MAX_ORDER     11      /* max block = 2^11 * 4KB = 8MB */
#define BUDDY_MIN_ORDER     0       /* min block = 4KB */

typedef struct buddy_block {
    struct buddy_block *next;
    int                 order;
    bool                free;
} buddy_block_t;

typedef struct {
    buddy_block_t  *free_lists[BUDDY_MAX_ORDER + 1];
    spinlock_t      locks[BUDDY_MAX_ORDER + 1];
    size_t          total_pages;
    size_t          free_pages;
} buddy_zone_t;

/* ── Slab cache ───────────────────────────────────────────── */
typedef struct slab_cache {
    char            name[32];
    size_t          obj_size;
    void           *pages;
    uint32_t        obj_count;
    uint32_t        free_count;
    spinlock_t      lock;
    struct slab_cache *next;
} slab_cache_t;

/* ── IRQ descriptor ───────────────────────────────────────── */
typedef void (*irq_handler_t)(int irq, void *data);
typedef struct {
    char            name[64];
    irq_handler_t   handler;
    void           *data;
    uint32_t        flags;
    uint64_t        count;
    bool            enabled;
} irq_desc_t;

/* ── File operations ──────────────────────────────────────── */
typedef struct file_ops {
    int     (*open)  (struct inode *, struct file *);
    ssize_t (*read)  (struct file *, void *, size_t, off_t *);
    ssize_t (*write) (struct file *, const void *, size_t, off_t *);
    off_t   (*seek)  (struct file *, off_t, int);
    int     (*close) (struct file *);
    int     (*ioctl) (struct file *, unsigned long, void *);
    void   *(*mmap)  (struct file *, uintptr_t, size_t, int);
} file_ops_t;

/* ── Inode ────────────────────────────────────────────────── */
typedef struct inode {
    __uint128_t     ino;
    uint32_t        mode;
    uint32_t        uid, gid;
    uint64_t        size;
    uint64_t        atime, mtime, ctime;
    uint32_t        nlinks;
    file_ops_t     *ops;
    struct superblock *sb;
    void           *private;
    spinlock_t      lock;
} inode_t;

/* ── Dentry (directory entry) ─────────────────────────────── */
typedef struct dentry {
    char            name[256];
    inode_t        *inode;
    struct dentry  *parent;
    struct dentry  *children;
    struct dentry  *next_sibling;
    spinlock_t      lock;
} dentry_t;

/* ── File ─────────────────────────────────────────────────── */
typedef struct file {
    inode_t    *inode;
    dentry_t   *dentry;
    off_t       pos;
    uint32_t    flags;
    uint32_t    mode;
    file_ops_t *ops;
    spinlock_t  lock;
    int         ref_count;
} file_t;

/* ── Superblock ───────────────────────────────────────────── */
typedef struct superblock {
    char        fs_type[32];
    uint64_t    block_size;
    uint64_t    total_blocks;
    uint64_t    free_blocks;
    dentry_t   *root;
    void       *private;
    spinlock_t  lock;
} superblock_t;

/* ── KavAI kernel commands ────────────────────────────────── */
#define KAVAI_CMD_QUERY         0x01
#define KAVAI_CMD_CLASSIFY      0x02
#define KAVAI_CMD_PREDICT       0x03
#define KAVAI_CMD_VOICE         0x04
#define KAVAI_CMD_SECURITY_SCAN 0x05

/* ── KavShield sandbox flags ──────────────────────────────── */
#define SANDBOX_NO_NETWORK      BIT(0)
#define SANDBOX_NO_FILE_WRITE   BIT(1)
#define SANDBOX_NO_PTRACE       BIT(2)
#define SANDBOX_NO_FORK         BIT(3)
#define SANDBOX_RESTRICTED_SYS  BIT(4)

/* ── Audit event types ────────────────────────────────────── */
typedef enum {
    AUDIT_EXEC      = 0,
    AUDIT_OPEN      = 1,
    AUDIT_NETWORK   = 2,
    AUDIT_PRIVESC   = 3,
    AUDIT_DENIED    = 4,
    AUDIT_THREAT    = 5
} audit_event_t;

/* ── Audit record ─────────────────────────────────────────── */
typedef struct {
    uint64_t        timestamp_ns;
    int32_t         pid;
    audit_event_t   event;
    char            params[128];
    char            detail[256];
} audit_record_t;

#define AUDIT_RING_SIZE  4096

/* ── Kernel panic ─────────────────────────────────────────── */
__noreturn void kpanic(const char *msg, ...);

/* ── Serial/VGA console ───────────────────────────────────── */
void kprintf(const char *fmt, ...);
void kputs(const char *s);
int  ksnprintf(char *buf, size_t size, const char *fmt, ...);

/* ── Memory API ───────────────────────────────────────────── */
void  *kmalloc(size_t size);
void  *kzalloc(size_t size);
void   kfree(void *ptr);
void  *vmalloc(size_t size);
void   vfree(void *ptr);
void  *get_free_pages(int order, mem_zone_t zone);
void   free_pages(void *addr, int order);

/* ── Process API ──────────────────────────────────────────── */
pcb_t *proc_create(const char *name, const char *cmdline, creds_t *creds);
pcb_t *proc_fork(pcb_t *parent);
int    proc_exec(pcb_t *proc, const char *path, char *const argv[], char *const envp[]);
void   proc_exit(pcb_t *proc, int code) __noreturn;
pcb_t *proc_find(int32_t pid);
int    proc_kill(int32_t pid, int sig);

/* ── Thread API ───────────────────────────────────────────── */
tcb_t *thread_create(pcb_t *proc, void (*entry)(void*), void *arg, sched_policy_t pol, int prio);
void   thread_exit(tcb_t *t, int code) __noreturn;
int    thread_join(tcb_t *t, int *ret);
void   thread_yield(void);
void   thread_sleep(uint64_t ns);
void   thread_wake(tcb_t *t);

/* ── Scheduler API ────────────────────────────────────────── */
void sched_init(void);
void sched_tick(void);
void sched_add(tcb_t *t, int cpu);
void sched_remove(tcb_t *t);
tcb_t *sched_next(int cpu);
void schedule(void);

/* ── IRQ API ──────────────────────────────────────────────── */
int  irq_register(int irq, irq_handler_t h, void *data, const char *name, uint32_t flags);
void irq_unregister(int irq);
void irq_enable(int irq);
void irq_disable(int irq);

/* ── VFS API ──────────────────────────────────────────────── */
int    vfs_mount(const char *device, const char *path, const char *fstype);
int    vfs_open(const char *path, int flags, int mode, file_t **out);
int    vfs_close(file_t *f);
ssize_t vfs_read(file_t *f, void *buf, size_t len);
ssize_t vfs_write(file_t *f, const void *buf, size_t len);
int    vfs_stat(const char *path, void *statbuf);
int    vfs_mkdir(const char *path, int mode);
int    vfs_unlink(const char *path);
int    vfs_rename(const char *old, const char *newp);

/* ── Security API ─────────────────────────────────────────── */
int  security_check(pcb_t *proc, audit_event_t event, const char *resource);
void security_create_sandbox(pcb_t *proc, uint32_t flags);
void security_audit_log(int32_t pid, audit_event_t event, const char *params, const char *detail);
bool security_threat_detected(pcb_t *proc);

/* ── AI API ───────────────────────────────────────────────── */
int  kavai_syscall(pcb_t *proc, int cmd, uint64_t arg1, uint64_t arg2);
void kavai_init(void);

/* ── HAL init ─────────────────────────────────────────────── */
void hal_init(void);
void drivers_init(void);

/* ── Time ─────────────────────────────────────────────────── */
uint64_t ktime_ns(void);
uint64_t ktime_ms(void);

/* ── Atomic ops ───────────────────────────────────────────── */
static inline int32_t atomic_inc(volatile int32_t *v) {
    return __atomic_fetch_add(v, 1, __ATOMIC_SEQ_CST) + 1;
}
static inline int32_t atomic_dec(volatile int32_t *v) {
    return __atomic_fetch_sub(v, 1, __ATOMIC_SEQ_CST) - 1;
}

#endif /* _KAVCORE_KERNEL_H */
