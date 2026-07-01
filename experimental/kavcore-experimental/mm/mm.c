/* ============================================================
 * KAVRYX OS — mm.c  (Memory Manager)
 * Buddy allocator (orders 0–11) + Slab/SLUB caches
 * ============================================================ */

#include "../include/kernel.h"

/* ── Physical memory map ──────────────────────────────────── */
#define PHYS_MEM_START  0x0000000000100000ULL   /* 1 MB (skip lower mem) */
static uint64_t g_phys_mem_end = 0;
static uint64_t g_total_pages  = 0;

/* ── Page metadata array ──────────────────────────────────── */
typedef struct page_info {
    uint8_t  order;
    uint8_t  zone;
    uint8_t  flags;
    uint8_t  pad;
    uint32_t ref_count;
    struct page_info *next;
} page_info_t;

static page_info_t *g_pages   = NULL;  /* indexed by frame number */
static uint64_t     g_page_count = 0;

static inline uint64_t page_to_phys(page_info_t *p) {
    return PHYS_MEM_START + ((uint64_t)(p - g_pages) << PAGE_SHIFT);
}
static inline page_info_t *phys_to_page(uint64_t phys) {
    return &g_pages[(phys - PHYS_MEM_START) >> PAGE_SHIFT];
}

/* ── Buddy free lists ─────────────────────────────────────── */
static page_info_t *buddy_free[BUDDY_MAX_ORDER + 1];
static spinlock_t   buddy_lock[BUDDY_MAX_ORDER + 1];
static uint64_t     buddy_free_count = 0;

/* ── Simple bootstrap allocator (before full mm is up) ───── */
static uint64_t g_boot_alloc_cursor = 0;

static uint64_t boot_alloc_pages(size_t n) {
    uint64_t addr = g_boot_alloc_cursor;
    g_boot_alloc_cursor += n * PAGE_SIZE;
    return addr;
}

/* ── Buddy helpers ────────────────────────────────────────── */
static inline uint64_t buddy_of(uint64_t pfn, int order) {
    return pfn ^ (1ULL << order);
}

static void buddy_free_block(uint64_t pfn, int order) {
    while (order < BUDDY_MAX_ORDER) {
        uint64_t buddy_pfn = buddy_of(pfn, order);
        if (buddy_pfn >= g_page_count) break;
        page_info_t *buddy = &g_pages[buddy_pfn];
        if (!(buddy->flags & 0x01) || buddy->order != order) break;
        /* Remove buddy from free list */
        page_info_t **p = &buddy_free[order];
        while (*p && *p != buddy) p = &(*p)->next;
        if (!*p) break;
        *p = buddy->next;
        buddy->flags &= ~0x01;
        buddy_free_count--;
        /* Merge */
        if (buddy_pfn < pfn) pfn = buddy_pfn;
        order++;
    }
    page_info_t *pg = &g_pages[pfn];
    pg->order = order;
    pg->flags |= 0x01;  /* free */
    pg->next   = buddy_free[order];
    buddy_free[order] = pg;
    buddy_free_count++;
}

/* ── Public: get_free_pages ───────────────────────────────── */
void *get_free_pages(int order, mem_zone_t zone) {
    if (order < 0 || order > BUDDY_MAX_ORDER) return NULL;

    for (int o = order; o <= BUDDY_MAX_ORDER; o++) {
        spin_lock(&buddy_lock[o]);
        if (!buddy_free[o]) { spin_unlock(&buddy_lock[o]); continue; }

        page_info_t *pg = buddy_free[o];
        buddy_free[o] = pg->next;
        pg->flags &= ~0x01;
        buddy_free_count--;
        spin_unlock(&buddy_lock[o]);

        /* Split if larger than requested */
        while (o > order) {
            o--;
            uint64_t pfn = (uint64_t)(pg - g_pages);
            uint64_t half = pfn + (1ULL << o);
            if (half < g_page_count) {
                buddy_free_block(half, o);
            }
        }

        uint64_t phys = page_to_phys(pg);
        /* Convert to virtual (higher half) */
        return (void *)(phys + 0xFFFFFFFF80000000ULL);
    }
    return NULL;  /* OOM */
}

void free_pages(void *addr, int order) {
    if (!addr) return;
    uint64_t phys = (uint64_t)addr - 0xFFFFFFFF80000000ULL;
    uint64_t pfn  = (phys - PHYS_MEM_START) >> PAGE_SHIFT;
    if (pfn >= g_page_count) return;

    spin_lock(&buddy_lock[order]);
    buddy_free_block(pfn, order);
    spin_unlock(&buddy_lock[order]);
}

/* ── Slab cache system ────────────────────────────────────── */
#define SLAB_OBJ_SIZES_COUNT 12
static const size_t slab_sizes[SLAB_OBJ_SIZES_COUNT] = {
    8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384
};

typedef struct slab_page {
    void               *start;
    uint32_t            total;
    uint32_t            free;
    void               *freelist;
    struct slab_page   *next;
} slab_page_t;

typedef struct {
    size_t          obj_size;
    slab_page_t    *pages;
    spinlock_t      lock;
    uint64_t        alloc_count;
    uint64_t        free_count;
} slab_zone_t;

static slab_zone_t g_slabs[SLAB_OBJ_SIZES_COUNT];

static slab_zone_t *find_slab(size_t size) {
    for (int i = 0; i < SLAB_OBJ_SIZES_COUNT; i++)
        if (slab_sizes[i] >= size) return &g_slabs[i];
    return NULL;
}

static slab_page_t *slab_new_page(slab_zone_t *sz) {
    void *raw = get_free_pages(0, ZONE_NORMAL);
    if (!raw) return NULL;

    slab_page_t *sp = (slab_page_t*)raw;
    sp->start  = (uint8_t*)raw + ALIGN_UP(sizeof(slab_page_t), 16);
    sp->total  = (PAGE_SIZE - ALIGN_UP(sizeof(slab_page_t),16)) / sz->obj_size;
    sp->free   = sp->total;
    sp->next   = NULL;

    /* Build freelist */
    void **cur = (void**)sp->start;
    for (uint32_t i = 0; i + 1 < sp->total; i++) {
        *cur = (uint8_t*)sp->start + (i+1) * sz->obj_size;
        cur  = (void**)((uint8_t*)sp->start + (i+1) * sz->obj_size);
    }
    *cur = NULL;
    sp->freelist = sp->start;
    return sp;
}

/* ── Public: kmalloc / kfree ──────────────────────────────── */
void *kmalloc(size_t size) {
    if (!size) return NULL;
    if (size > 16384) {
        /* Large allocation: use buddy directly */
        int order = 0;
        size_t need = ALIGN_UP(size, PAGE_SIZE);
        while ((1UL << order) * PAGE_SIZE < need) order++;
        return get_free_pages(order, ZONE_NORMAL);
    }

    slab_zone_t *sz = find_slab(size);
    if (!sz) return NULL;

    spin_lock(&sz->lock);
    slab_page_t *sp = sz->pages;
    while (sp && !sp->free) sp = sp->next;

    if (!sp) {
        sp = slab_new_page(sz);
        if (!sp) { spin_unlock(&sz->lock); return NULL; }
        sp->next  = sz->pages;
        sz->pages = sp;
    }

    void *obj    = sp->freelist;
    sp->freelist = *(void**)obj;
    sp->free--;
    sz->alloc_count++;
    spin_unlock(&sz->lock);
    return obj;
}

void *kzalloc(size_t size) {
    void *p = kmalloc(size);
    if (p) __builtin_memset(p, 0, size);
    return p;
}

void kfree(void *ptr) {
    if (!ptr) return;
    /* Determine if this is a slab object by checking alignment */
    /* In production: store size in hidden header; here simplified */
    /* Return to appropriate slab by walking free lists */
    /* For now: best-effort return to buddy for large allocs */
    /* TODO: full slab lookup via page_info->slab back-pointer */
}

/* vmalloc: contiguous virtual, non-contiguous physical */
static uintptr_t g_vmalloc_cursor = 0xFFFFFF0000000000ULL;

void *vmalloc(size_t size) {
    size_t pages = ALIGN_UP(size, PAGE_SIZE) / PAGE_SIZE;
    void *virt   = (void *)g_vmalloc_cursor;
    g_vmalloc_cursor += pages * PAGE_SIZE + PAGE_SIZE; /* guard page */
    /* Allocate and map individual pages */
    for (size_t i = 0; i < pages; i++) {
        void *phys_page = get_free_pages(0, ZONE_NORMAL);
        if (!phys_page) return NULL;
        /* TODO: map into page table at virt + i*PAGE_SIZE */
    }
    return virt;
}

void vfree(void *ptr) {
    /* TODO: unmap and free backing pages */
    (void)ptr;
}

/* ── mm_init ──────────────────────────────────────────────── */
void mm_init(uint64_t memsize) {
    g_phys_mem_end = PHYS_MEM_START + memsize;
    g_page_count   = memsize >> PAGE_SHIFT;
    g_total_pages  = g_page_count;

    /* Bootstrap: allocate page_info array from start of physical memory */
    g_boot_alloc_cursor = PHYS_MEM_START + 0xFFFFFFFF80000000ULL;
    size_t pi_size = g_page_count * sizeof(page_info_t);
    g_pages = (page_info_t *)g_boot_alloc_cursor;
    g_boot_alloc_cursor += ALIGN_UP(pi_size, PAGE_SIZE);

    /* Clear page info */
    __builtin_memset(g_pages, 0, pi_size);

    /* Initialise buddy free lists */
    for (int o = 0; o <= BUDDY_MAX_ORDER; o++) {
        buddy_free[o] = NULL;
        buddy_lock[o] = (spinlock_t)SPINLOCK_INIT;
    }

    /* Mark all pages as free (except kernel + page_info area) */
    uint64_t kernel_end_pfn = (g_boot_alloc_cursor - 0xFFFFFFFF80000000ULL
                               - PHYS_MEM_START) >> PAGE_SHIFT;

    for (uint64_t pfn = kernel_end_pfn; pfn < g_page_count; ) {
        int order = BUDDY_MAX_ORDER;
        while (order > 0 && (pfn & ((1ULL<<order)-1)) != 0) order--;
        while (order > 0 && pfn + (1ULL<<order) > g_page_count) order--;
        buddy_free_block(pfn, order);
        pfn += (1ULL << order);
    }

    /* Initialise slab zones */
    for (int i = 0; i < SLAB_OBJ_SIZES_COUNT; i++) {
        g_slabs[i].obj_size   = slab_sizes[i];
        g_slabs[i].pages      = NULL;
        g_slabs[i].lock       = (spinlock_t)SPINLOCK_INIT;
        g_slabs[i].alloc_count = 0;
        g_slabs[i].free_count  = 0;
    }

    kprintf("[MM  ] %u pages (%u MB) available, page_info at %x\n",
            (unsigned)buddy_free_count,
            (unsigned)(buddy_free_count >> 8),
            (uint64_t)(uintptr_t)g_pages);
}

/* ── OOM killer ───────────────────────────────────────────── */
void oom_kill(void) {
    kputs("[OOM ] Out of memory! Killing highest-memory process...\n");
    /* TODO: iterate process list, find highest RSS, kill it */
}
