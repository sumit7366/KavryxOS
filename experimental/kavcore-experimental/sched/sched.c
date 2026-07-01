/* ============================================================
 * KAVRYX OS — sched.c  (Multi-Algorithm Scheduler)
 * CFS (vruntime RB-tree) + RT FIFO + Round-Robin + EDF + Idle
 * SMP load balancer across CPUs
 * ============================================================ */

#include "../include/kernel.h"

/* ── Per-CPU run queue ────────────────────────────────────── */
#define MAX_CPUS    256
#define RT_PRIOS    100
#define NICE_LEVELS 40
#define TIMESLICE_RR_NS  (5ULL * 1000000)   /* 5 ms */
#define SCHED_TICK_NS    (4ULL * 1000000)   /* 4 ms @ 250Hz */
#define MIN_GRAN_NS      750000ULL          /* 750 µs CFS min granularity */

/* nice-to-weight table (Linux-compatible) */
static const uint32_t nice_to_weight[NICE_LEVELS] = {
    88761, 71755, 56483, 46273, 36291,
    29154, 23254, 18705, 14949, 11916,
     9548,  7620,  6100,  4904,  3906,
     3121,  2501,  1991,  1586,  1277,
     1024,   820,   655,   526,   423,
      335,   272,   215,   172,   137,
      110,    87,    70,    56,    45,
       36,    29,    23,    18,    15
};
#define NICE_0_LOAD 1024   /* index 20 */

typedef struct {
    /* CFS */
    rb_tree_t   cfs_tree;
    uint64_t    min_vruntime;
    uint32_t    cfs_count;

    /* RT FIFO/RR queues (100 priority levels) */
    tcb_t      *rt_queues[RT_PRIOS];
    uint32_t    rt_count;

    /* EDF queue (sorted by deadline) */
    tcb_t      *edf_head;
    uint32_t    edf_count;

    /* Idle thread */
    tcb_t      *idle;

    /* Currently running */
    tcb_t      *current;

    spinlock_t  lock;
    uint64_t    tick_count;
    int         cpu_id;
} runqueue_t;

static runqueue_t g_rqs[MAX_CPUS];
static int        g_ncpus = 1;

/* ── RB-tree helpers (left-leaning) ──────────────────────── */
static void rb_insert_cfs(rb_tree_t *t, tcb_t *thr) {
    rb_node_t **link = &t->root;
    rb_node_t  *parent = NULL;
    while (*link) {
        parent = *link;
        tcb_t *cur = (tcb_t*)((uint8_t*)parent - __builtin_offsetof(tcb_t, sched_node));
        if (thr->vruntime < cur->vruntime)
            link = &(*link)->left;
        else
            link = &(*link)->right;
    }
    thr->sched_node.left = thr->sched_node.right = NULL;
    thr->sched_node.parent = parent;
    thr->sched_node.color  = 1;  /* red */
    *link = &thr->sched_node;
    /* TODO: full rebalancing for production; simplified here */
}

static tcb_t *rb_leftmost(rb_tree_t *t) {
    if (!t->root) return NULL;
    rb_node_t *n = t->root;
    while (n->left) n = n->left;
    return (tcb_t*)((uint8_t*)n - __builtin_offsetof(tcb_t, sched_node));
}

static void rb_remove(rb_tree_t *t, tcb_t *thr) {
    /* Simplified removal — production needs full RB rebalance */
    rb_node_t *n = &thr->sched_node;
    if (!n->left && !n->right) {
        if (!n->parent)
            t->root = NULL;
        else if (n->parent->left == n)
            n->parent->left = NULL;
        else
            n->parent->right = NULL;
    }
    /* TODO: full removal with successor transplant */
}

/* ── CFS: pick next ───────────────────────────────────────── */
static tcb_t *cfs_pick_next(runqueue_t *rq) {
    return rb_leftmost(&rq->cfs_tree);
}

static void cfs_enqueue(runqueue_t *rq, tcb_t *t) {
    /* Align new thread's vruntime to avoid starvation */
    if (t->vruntime < rq->min_vruntime)
        t->vruntime = rq->min_vruntime;
    rb_insert_cfs(&rq->cfs_tree, t);
    rq->cfs_count++;
}

static void cfs_dequeue(runqueue_t *rq, tcb_t *t) {
    rb_remove(&rq->cfs_tree, t);
    if (rq->cfs_count > 0) rq->cfs_count--;
}

static void cfs_update_vruntime(runqueue_t *rq, tcb_t *t, uint64_t delta_ns) {
    int nice_idx = t->nice + 20;
    if (nice_idx < 0) nice_idx = 0;
    if (nice_idx >= NICE_LEVELS) nice_idx = NICE_LEVELS-1;
    uint32_t weight = nice_to_weight[nice_idx];
    t->vruntime += (delta_ns * NICE_0_LOAD) / weight;
    if (t->vruntime > rq->min_vruntime)
        rq->min_vruntime = t->vruntime;
}

/* ── RT FIFO enqueue/dequeue ──────────────────────────────── */
static void rt_enqueue(runqueue_t *rq, tcb_t *t) {
    int p = t->priority;
    if (p < 0) p = 0;
    if (p >= RT_PRIOS) p = RT_PRIOS - 1;
    /* Append to tail (FIFO) */
    if (!rq->rt_queues[p]) {
        rq->rt_queues[p] = t;
        t->sched_next = NULL;
    } else {
        tcb_t *tail = rq->rt_queues[p];
        while (tail->sched_next) tail = tail->sched_next;
        tail->sched_next = t;
        t->sched_next = NULL;
    }
    rq->rt_count++;
}

static tcb_t *rt_pick_next(runqueue_t *rq) {
    for (int p = 0; p < RT_PRIOS; p++) {
        if (rq->rt_queues[p]) return rq->rt_queues[p];
    }
    return NULL;
}

static void rt_dequeue(runqueue_t *rq, tcb_t *t) {
    int p = t->priority;
    if (p < 0 || p >= RT_PRIOS) return;
    tcb_t **pp = &rq->rt_queues[p];
    while (*pp && *pp != t) pp = &(*pp)->sched_next;
    if (*pp) { *pp = t->sched_next; rq->rt_count--; }
}

/* ── EDF enqueue/dequeue ──────────────────────────────────── */
static void edf_enqueue(runqueue_t *rq, tcb_t *t) {
    /* Insert sorted by deadline_ns */
    tcb_t **pp = &rq->edf_head;
    while (*pp && (*pp)->deadline_ns <= t->deadline_ns)
        pp = &(*pp)->sched_next;
    t->sched_next = *pp;
    *pp = t;
    rq->edf_count++;
}

static tcb_t *edf_pick_next(runqueue_t *rq) {
    return rq->edf_head;
}

/* ── sched_add ────────────────────────────────────────────── */
void sched_add(tcb_t *t, int cpu) {
    if (cpu < 0 || cpu >= g_ncpus) cpu = 0;
    runqueue_t *rq = &g_rqs[cpu];
    t->cpu = cpu;

    spin_lock(&rq->lock);
    switch (t->policy) {
    case SCHED_NORMAL:
    case SCHED_BATCH:
        cfs_enqueue(rq, t);
        break;
    case SCHED_FIFO:
    case SCHED_RR:
        rt_enqueue(rq, t);
        break;
    case SCHED_DEADLINE:
        edf_enqueue(rq, t);
        break;
    case SCHED_IDLE:
        rq->idle = t;
        break;
    }
    spin_unlock(&rq->lock);
}

/* ── sched_remove ─────────────────────────────────────────── */
void sched_remove(tcb_t *t) {
    if (t->cpu < 0 || t->cpu >= g_ncpus) return;
    runqueue_t *rq = &g_rqs[t->cpu];
    spin_lock(&rq->lock);
    switch (t->policy) {
    case SCHED_NORMAL:
    case SCHED_BATCH:
        cfs_dequeue(rq, t);
        break;
    case SCHED_FIFO:
    case SCHED_RR:
        rt_dequeue(rq, t);
        break;
    default: break;
    }
    spin_unlock(&rq->lock);
}

/* ── schedule (main dispatch) ─────────────────────────────── */
void schedule(void) {
    /* Get CPU ID from GS base or hardcode 0 for uniprocessor */
    int cpu = 0;  /* TODO: read per-CPU variable */
    runqueue_t *rq = &g_rqs[cpu];

    spin_lock(&rq->lock);

    tcb_t *prev = rq->current;
    tcb_t *next = NULL;

    uint64_t now = ktime_ns();

    /* Priority: RT > EDF > CFS > Idle */
    if (rq->rt_count > 0) {
        next = rt_pick_next(rq);
        if (next) rt_dequeue(rq, next);
    } else if (rq->edf_count > 0) {
        next = edf_pick_next(rq);
        if (next) {
            rq->edf_head = next->sched_next;
            rq->edf_count--;
        }
    } else if (rq->cfs_count > 0) {
        next = cfs_pick_next(rq);
        if (next) cfs_dequeue(rq, next);
    } else {
        next = rq->idle;
    }

    if (!next) {
        /* Nothing runnable: spin in idle */
        spin_unlock(&rq->lock);
        __asm__ volatile("sti; hlt");
        return;
    }

    if (next == prev) {
        spin_unlock(&rq->lock);
        return;
    }

    /* Re-enqueue previous thread (if still runnable) */
    if (prev && prev->process && prev->process->state == PROC_RUNNING) {
        uint64_t delta = now - prev->last_run_ns;
        if (prev->policy == SCHED_NORMAL || prev->policy == SCHED_BATCH)
            cfs_update_vruntime(rq, prev, delta);
        prev->process->state = PROC_READY;
        sched_add(prev, cpu);
    }

    next->last_run_ns = now;
    if (next->process) next->process->state = PROC_RUNNING;
    rq->current = next;

    spin_unlock(&rq->lock);

    /* Context switch */
    if (prev)
        context_switch(prev, next);
    else
        context_switch_to(next);
}

/* ── sched_tick (called from timer IRQ at 250Hz) ─────────── */
#define SCHED_ROUNROBIN_GUARD SCHED_RR  /* alias for RR timeslice check */
void sched_tick(void) {
    int cpu = 0;
    runqueue_t *rq = &g_rqs[cpu];
    rq->tick_count++;

    tcb_t *cur = rq->current;
    if (!cur) return;

    /* RR timeslice check */
    if (cur->policy == SCHED_ROUNROBIN_GUARD) {
        cur->timeslice_ns = TIMESLICE_RR_NS;
    }
    if (cur->policy == SCHED_RR) {
        uint64_t elapsed = ktime_ns() - cur->last_run_ns;
        if (elapsed >= TIMESLICE_RR_NS) {
            schedule();
            return;
        }
    }

    /* CFS preemption: if min_vruntime lagging, preempt */
    if (cur->policy == SCHED_NORMAL || cur->policy == SCHED_BATCH) {
        tcb_t *leftmost = rb_leftmost(&rq->cfs_tree);
        if (leftmost && cur->vruntime > leftmost->vruntime + MIN_GRAN_NS)
            schedule();
    }

    /* SMP load balancer: every 10 ticks */
    if (rq->tick_count % 10 == 0 && g_ncpus > 1)
        smp_load_balance();
}

/* ── SMP load balancer ────────────────────────────────────── */
void smp_load_balance(void) {
    uint32_t max_load = 0, min_load = UINT32_MAX;
    int max_cpu = 0, min_cpu = 0;

    for (int i = 0; i < g_ncpus; i++) {
        uint32_t load = g_rqs[i].cfs_count + g_rqs[i].rt_count + g_rqs[i].edf_count;
        if (load > max_load) { max_load = load; max_cpu = i; }
        if (load < min_load) { min_load = load; min_cpu = i; }
    }

    /* Migrate if imbalance > 25% */
    if (max_cpu == min_cpu) return;
    uint32_t diff = max_load > min_load ? max_load - min_load : 0;
    if (diff * 100 < max_load * 25) return;

    runqueue_t *src = &g_rqs[max_cpu];
    spin_lock(&src->lock);

    /* Migrate one CFS thread from busiest to idlest CPU */
    tcb_t *victim = cfs_pick_next(src);
    if (victim && (victim->cpu_affinity & (1ULL << min_cpu))) {
        cfs_dequeue(src, victim);
        spin_unlock(&src->lock);
        victim->cpu = min_cpu;
        sched_add(victim, min_cpu);
        return;
    }
    spin_unlock(&src->lock);
}

/* ── Context switch stubs (implemented in asm) ────────────── */
/* These call the arch-specific assembly routines */
extern void __context_switch(cpu_context_t *old, cpu_context_t *new_ctx);

void context_switch(tcb_t *old, tcb_t *new_thr) {
    /* Save FPU state for old thread */
    if (old && old->fpu_state)
        __asm__ volatile("fxsave (%0)" :: "r"(old->fpu_state) : "memory");

    /* Restore FPU state for new thread */
    if (new_thr && new_thr->fpu_state)
        __asm__ volatile("fxrstor (%0)" :: "r"(new_thr->fpu_state) : "memory");

    /* Swap CPU context */
    if (old)
        __context_switch(&old->ctx, &new_thr->ctx);
}

void context_switch_to(tcb_t *new_thr) {
    if (new_thr && new_thr->fpu_state)
        __asm__ volatile("fxrstor (%0)" :: "r"(new_thr->fpu_state) : "memory");
    /* Jump to new thread directly */
    __asm__ volatile(
        "mov %0, %%rsp\n"
        "mov %1, %%rbp\n"
        "jmp *%2\n"
        :: "r"(new_thr->ctx.rsp),
           "r"(new_thr->ctx.rbp),
           "r"(new_thr->ctx.rip)
        : "memory"
    );
}

/* ── sched_next (used by proc.c) ─────────────────────────── */
tcb_t *sched_next(int cpu) {
    if (cpu < 0 || cpu >= g_ncpus) return NULL;
    return g_rqs[cpu].current;
}

/* ── sched_init ───────────────────────────────────────────── */
void sched_init(void) {
    /* Detect CPU count from ACPI MADT (simplified: default 1) */
    g_ncpus = 1;

    for (int i = 0; i < g_ncpus; i++) {
        __builtin_memset(&g_rqs[i], 0, sizeof(runqueue_t));
        g_rqs[i].lock   = (spinlock_t)SPINLOCK_INIT;
        g_rqs[i].cpu_id = i;
    }

    kprintf("[SCHED] Multi-algorithm scheduler ready, %d CPU(s)\n", g_ncpus);
}


