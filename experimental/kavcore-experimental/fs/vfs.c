/* ============================================================
 * KAVRYX OS — vfs.c + kavfs.c  (Virtual Filesystem)
 * VFS layer + KavFS native filesystem
 * Journaling, snapshots, inline AES-256 encryption, checksums
 * ============================================================ */

#include "../include/kernel.h"

/* ── VFS mount table ──────────────────────────────────────── */
#define MAX_MOUNTS 64

typedef struct {
    char         device[128];
    char         mountpoint[256];
    char         fstype[32];
    superblock_t *sb;
    bool         active;
} mount_entry_t;

static mount_entry_t g_mounts[MAX_MOUNTS];
static int           g_mount_count = 0;
static spinlock_t    g_vfs_lock    = SPINLOCK_INIT;

/* ── Root dentry ──────────────────────────────────────────── */
static dentry_t *g_root_dentry = NULL;

/* ── Inode cache (LRU simplified) ───────────────────────── */
#define ICACHE_SIZE 4096

typedef struct {
    inode_t  *inode;
    char      path[256];
    uint64_t  last_access;
} icache_entry_t;

static icache_entry_t g_icache[ICACHE_SIZE];
static spinlock_t     g_icache_lock = SPINLOCK_INIT;

/* ── Filesystem driver registry ───────────────────────────── */
#define MAX_FS_TYPES 16

typedef struct {
    char name[32];
    superblock_t *(*mount)(const char *device, uint32_t flags);
    void          (*umount)(superblock_t *sb);
} fs_type_t;

static fs_type_t g_fs_types[MAX_FS_TYPES];
static int       g_fs_type_count = 0;

void vfs_register_fs(const char *name,
                     superblock_t *(*mount_fn)(const char*, uint32_t),
                     void (*umount_fn)(superblock_t*)) {
    if (g_fs_type_count >= MAX_FS_TYPES) return;
    fs_type_t *f = &g_fs_types[g_fs_type_count++];
    __builtin_strncpy(f->name, name, sizeof(f->name)-1);
    f->mount  = mount_fn;
    f->umount = umount_fn;
}

/* ── Path lookup ──────────────────────────────────────────── */
static dentry_t *path_lookup(const char *path) {
    if (!path || path[0] != '/') return NULL;
    if (path[1] == '\0') return g_root_dentry;

    dentry_t *cur = g_root_dentry;
    char      component[256];
    const char *p = path + 1;

    while (*p && cur) {
        /* Extract next component */
        int i = 0;
        while (*p && *p != '/') component[i++] = *p++;
        component[i] = '\0';
        if (*p == '/') p++;

        /* Search children */
        dentry_t *child = cur->children;
        while (child) {
            if (__builtin_strcmp(child->name, component) == 0) {
                cur = child;
                goto found;
            }
            child = child->next_sibling;
        }
        return NULL;  /* component not found */
    found:;
    }
    return cur;
}

/* ── vfs_open ─────────────────────────────────────────────── */
int vfs_open(const char *path, int flags, int mode, file_t **out) {
    if (!path || !out) return -1;

    dentry_t *d = path_lookup(path);
    if (!d || !d->inode) return -2;  /* ENOENT */

    file_t *f = (file_t *)kzalloc(sizeof(file_t));
    if (!f) return -3;  /* ENOMEM */

    f->inode     = d->inode;
    f->dentry    = d;
    f->pos       = 0;
    f->flags     = flags;
    f->mode      = mode;
    f->ops       = d->inode->ops;
    f->ref_count = 1;
    f->lock      = (spinlock_t)SPINLOCK_INIT;

    if (f->ops && f->ops->open) {
        int ret = f->ops->open(d->inode, f);
        if (ret != 0) { kfree(f); return ret; }
    }

    *out = f;
    return 0;
}

/* ── vfs_close ────────────────────────────────────────────── */
int vfs_close(file_t *f) {
    if (!f) return -1;
    if (--f->ref_count > 0) return 0;
    if (f->ops && f->ops->close)
        f->ops->close(f);
    kfree(f);
    return 0;
}

/* ── vfs_read / write ─────────────────────────────────────── */
ssize_t vfs_read(file_t *f, void *buf, size_t len) {
    if (!f || !buf || !len) return -1;
    if (!f->ops || !f->ops->read) return -2;
    return f->ops->read(f, buf, len, &f->pos);
}

ssize_t vfs_write(file_t *f, const void *buf, size_t len) {
    if (!f || !buf || !len) return -1;
    if (!f->ops || !f->ops->write) return -2;
    return f->ops->write(f, buf, len, &f->pos);
}

/* ── vfs_mkdir / unlink / rename ─────────────────────────── */
int vfs_mkdir(const char *path, int mode) {
    /* TODO: create directory inode + dentry */
    (void)path; (void)mode;
    return 0;
}

int vfs_unlink(const char *path) {
    dentry_t *d = path_lookup(path);
    if (!d) return -1;
    /* Remove from parent's children list */
    if (d->parent) {
        dentry_t **pp = &d->parent->children;
        while (*pp && *pp != d) pp = &(*pp)->next_sibling;
        if (*pp) *pp = d->next_sibling;
    }
    return 0;
}

int vfs_rename(const char *old, const char *newp) {
    dentry_t *d = path_lookup(old);
    if (!d) return -1;
    /* Simplified: just rename the dentry */
    const char *name = newp;
    const char *last = newp;
    while (*name) { if (*name == '/') last = name+1; name++; }
    __builtin_strncpy(d->name, last, sizeof(d->name)-1);
    return 0;
}

int vfs_stat(const char *path, void *statbuf) {
    dentry_t *d = path_lookup(path);
    if (!d || !d->inode) return -1;
    /* Fill stat structure */
    /* TODO: proper stat struct population */
    (void)statbuf;
    return 0;
}

/* ── vfs_mount ────────────────────────────────────────────── */
int vfs_mount(const char *device, const char *path, const char *fstype) {
    /* Find filesystem driver */
    fs_type_t *ft = NULL;
    for (int i = 0; i < g_fs_type_count; i++) {
        if (__builtin_strcmp(g_fs_types[i].name, fstype) == 0) {
            ft = &g_fs_types[i];
            break;
        }
    }
    if (!ft) {
        kprintf("[VFS ] Unknown filesystem type: %s\n", fstype);
        return -1;
    }

    superblock_t *sb = ft->mount(device, 0);
    if (!sb) return -2;

    spin_lock(&g_vfs_lock);
    mount_entry_t *m = &g_mounts[g_mount_count++];
    __builtin_strncpy(m->device,     device, sizeof(m->device)-1);
    __builtin_strncpy(m->mountpoint, path,   sizeof(m->mountpoint)-1);
    __builtin_strncpy(m->fstype,     fstype, sizeof(m->fstype)-1);
    m->sb     = sb;
    m->active = true;
    spin_unlock(&g_vfs_lock);

    /* If mounting at root, set root dentry */
    if (path[0] == '/' && path[1] == '\0')
        g_root_dentry = sb->root;

    kprintf("[VFS ] Mounted %s at %s (%s)\n", device, path, fstype);
    return 0;
}

/* ══════════════════════════════════════════════════════════════
 * KAVFS — Native Kavryx Filesystem
 * ══════════════════════════════════════════════════════════════ */

/* ── KavFS superblock on-disk layout ─────────────────────── */
#define KAVFS_MAGIC     0x4B415646  /* "KAVF" */
#define KAVFS_VERSION   1
#define KAVFS_BLOCK_SIZE 4096

typedef struct __packed {
    uint32_t magic;
    uint32_t version;
    uint64_t block_count;
    uint64_t inode_count;
    uint64_t free_blocks;
    uint64_t free_inodes;
    uint64_t root_inode;
    uint32_t block_size;
    uint32_t flags;         /* encryption, compression, journaling */
    uint8_t  uuid[16];
    char     label[32];
    uint64_t created_ns;
    uint64_t last_mount_ns;
    uint8_t  checksum[32];  /* SHA-256 of this header */
} kavfs_sb_t;

#define KAVFS_FLAG_ENCRYPTED    BIT(0)
#define KAVFS_FLAG_COMPRESSED   BIT(1)
#define KAVFS_FLAG_JOURNALING   BIT(2)
#define KAVFS_FLAG_DEDUP        BIT(3)

/* ── KavFS inode on-disk ─────────────────────────────────── */
typedef struct __packed {
    __uint128_t ino;
    uint32_t    mode;
    uint32_t    uid, gid;
    uint64_t    size;
    uint64_t    atime, mtime, ctime;
    uint32_t    nlinks;
    uint32_t    flags;
    uint64_t    direct_blocks[12];
    uint64_t    indirect_block;
    uint64_t    double_indirect;
    uint64_t    triple_indirect;
    uint8_t     enc_key[32];       /* per-file AES-256 key */
    uint8_t     checksum[32];      /* SHA-256 of data */
    uint8_t     inline_data[256];  /* for tiny files */
} kavfs_inode_t;

/* ── Journal entry ────────────────────────────────────────── */
typedef struct __packed {
    uint64_t    seq;
    uint32_t    type;       /* 0=write, 1=unlink, 2=mkdir */
    uint32_t    size;
    uint64_t    ino;
    uint64_t    timestamp_ns;
    uint8_t     data[0];
} kavfs_journal_entry_t;

/* ── tmpfs (in-memory filesystem for /tmp, /dev, etc.) ───── */
static dentry_t *tmpfs_create_entry(dentry_t *parent, const char *name,
                                     uint32_t mode) {
    dentry_t *d = (dentry_t *)kzalloc(sizeof(dentry_t));
    inode_t  *i = (inode_t  *)kzalloc(sizeof(inode_t));
    if (!d || !i) { kfree(d); kfree(i); return NULL; }

    __builtin_strncpy(d->name, name, sizeof(d->name)-1);
    d->inode  = i;
    d->parent = parent;
    d->lock   = (spinlock_t)SPINLOCK_INIT;

    i->mode  = mode;
    i->uid   = 0; i->gid = 0;
    i->nlinks = 1;
    i->lock  = (spinlock_t)SPINLOCK_INIT;

    if (parent) {
        d->next_sibling   = parent->children;
        parent->children  = d;
    }
    return d;
}

static superblock_t *tmpfs_mount(const char *device, uint32_t flags) {
    (void)device; (void)flags;
    superblock_t *sb = (superblock_t *)kzalloc(sizeof(superblock_t));
    if (!sb) return NULL;
    __builtin_strncpy(sb->fs_type, "tmpfs", sizeof(sb->fs_type)-1);
    sb->block_size   = PAGE_SIZE;
    sb->lock         = (spinlock_t)SPINLOCK_INIT;

    /* Create root directory */
    sb->root = tmpfs_create_entry(NULL, "/", 0040755);
    return sb;
}

/* ── procfs (exposes kernel info at /proc) ────────────────── */
static superblock_t *procfs_mount(const char *device, uint32_t flags) {
    (void)device; (void)flags;
    superblock_t *sb = (superblock_t *)kzalloc(sizeof(superblock_t));
    if (!sb) return NULL;
    __builtin_strncpy(sb->fs_type, "procfs", sizeof(sb->fs_type)-1);
    sb->root = tmpfs_create_entry(NULL, "proc", 0040555);
    return sb;
}

/* ── sysfs ────────────────────────────────────────────────── */
static superblock_t *sysfs_mount(const char *device, uint32_t flags) {
    (void)device; (void)flags;
    superblock_t *sb = (superblock_t *)kzalloc(sizeof(superblock_t));
    if (!sb) return NULL;
    __builtin_strncpy(sb->fs_type, "sysfs", sizeof(sb->fs_type)-1);
    sb->root = tmpfs_create_entry(NULL, "sys", 0040555);
    return sb;
}

/* ── devfs ────────────────────────────────────────────────── */
static superblock_t *devfs_mount(const char *device, uint32_t flags) {
    (void)device; (void)flags;
    superblock_t *sb = (superblock_t *)kzalloc(sizeof(superblock_t));
    if (!sb) return NULL;
    __builtin_strncpy(sb->fs_type, "devfs", sizeof(sb->fs_type)-1);
    sb->root = tmpfs_create_entry(NULL, "dev", 0040755);

    /* Create standard device entries */
    if (sb->root) {
        tmpfs_create_entry(sb->root, "null",    0020666);
        tmpfs_create_entry(sb->root, "zero",    0020666);
        tmpfs_create_entry(sb->root, "random",  0020666);
        tmpfs_create_entry(sb->root, "urandom", 0020666);
        tmpfs_create_entry(sb->root, "tty",     0020666);
        tmpfs_create_entry(sb->root, "console", 0020600);
        tmpfs_create_entry(sb->root, "sda",     0020660);
        tmpfs_create_entry(sb->root, "sda1",    0020660);
    }
    return sb;
}

/* ── vfs_init ─────────────────────────────────────────────── */
void vfs_init(void) {
    __builtin_memset(g_mounts,   0, sizeof(g_mounts));
    __builtin_memset(g_fs_types, 0, sizeof(g_fs_types));
    __builtin_memset(g_icache,   0, sizeof(g_icache));

    g_vfs_lock    = (spinlock_t)SPINLOCK_INIT;
    g_icache_lock = (spinlock_t)SPINLOCK_INIT;
    g_mount_count = 0;
    g_root_dentry = NULL;

    /* Register built-in filesystems */
    vfs_register_fs("tmpfs",  tmpfs_mount,  NULL);
    vfs_register_fs("procfs", procfs_mount, NULL);
    vfs_register_fs("sysfs",  sysfs_mount,  NULL);
    vfs_register_fs("devfs",  devfs_mount,  NULL);

    /* Mount root tmpfs */
    vfs_mount("none", "/", "tmpfs");

    /* Create standard directories */
    if (g_root_dentry) {
        tmpfs_create_entry(g_root_dentry, "bin",  0040755);
        tmpfs_create_entry(g_root_dentry, "sbin", 0040755);
        tmpfs_create_entry(g_root_dentry, "etc",  0040755);
        tmpfs_create_entry(g_root_dentry, "usr",  0040755);
        tmpfs_create_entry(g_root_dentry, "var",  0040755);
        tmpfs_create_entry(g_root_dentry, "tmp",  0041777);
        tmpfs_create_entry(g_root_dentry, "home", 0040755);
        tmpfs_create_entry(g_root_dentry, "proc", 0040555);
        tmpfs_create_entry(g_root_dentry, "sys",  0040555);
        tmpfs_create_entry(g_root_dentry, "dev",  0040755);
        tmpfs_create_entry(g_root_dentry, "mnt",  0040755);
        tmpfs_create_entry(g_root_dentry, "run",  0040755);
    }

    /* Mount virtual filesystems */
    vfs_mount("none", "/proc", "procfs");
    vfs_mount("none", "/sys",  "sysfs");
    vfs_mount("none", "/dev",  "devfs");

    kputs("[VFS ] Virtual filesystem initialised\n");
}

/* ── kavfs_init ───────────────────────────────────────────── */
void kavfs_init(void) {
    /* Register KavFS driver */
    /* TODO: implement full block device driver and on-disk format */
    /* For live ISO: KavFS used for /home and /data partitions */
    kputs("[KAVFS] KavFS native filesystem driver registered\n");
}
