/* ============================================================
 * KAVRYX OS — kavshield.c  (Security Subsystem)
 * MAC, Capabilities, Sandbox, Audit, Encryption hooks
 * ============================================================ */

#include "../include/kernel.h"

/* ── Audit ring buffer ────────────────────────────────────── */
static audit_record_t g_audit_ring[AUDIT_RING_SIZE];
static uint32_t       g_audit_head = 0;
static uint32_t       g_audit_tail = 0;
static spinlock_t     g_audit_lock = SPINLOCK_INIT;

/* ── Threat alert threshold ───────────────────────────────── */
#define THREAT_ALERT_SCORE  50

/* ── MAC policy table (AppArmor-like) ─────────────────────── */
#define MAX_MAC_PROFILES 256

typedef struct {
    char     profile[128];
    uint64_t allowed_syscalls;   /* bitmask for first 64 syscalls */
    uint32_t allowed_caps;
    uint32_t flags;
} mac_profile_t;

static mac_profile_t g_mac_profiles[MAX_MAC_PROFILES];
static int           g_mac_count = 0;
static spinlock_t    g_mac_lock  = SPINLOCK_INIT;

/* ── Built-in profiles ────────────────────────────────────── */
static void mac_install_defaults(void) {
    /* System profile: full access */
    mac_profile_t *p = &g_mac_profiles[g_mac_count++];
    __builtin_strncpy(p->profile, "system", sizeof(p->profile));
    p->allowed_syscalls = 0xFFFFFFFFFFFFFFFFULL;
    p->allowed_caps     = 0xFFFFFFFF;
    p->flags            = 0;

    /* App profile: restricted */
    p = &g_mac_profiles[g_mac_count++];
    __builtin_strncpy(p->profile, "app", sizeof(p->profile));
    p->allowed_syscalls = 0x0000FFFFFFFFFFFFULL; /* common syscalls only */
    p->allowed_caps     = 0x00000000;
    p->flags            = 0;

    /* Browser/sandbox profile: very restricted */
    p = &g_mac_profiles[g_mac_count++];
    __builtin_strncpy(p->profile, "sandbox", sizeof(p->profile));
    p->allowed_syscalls = 0x000000000000FFFFULL;
    p->allowed_caps     = 0x00000000;
    p->flags            = SANDBOX_NO_NETWORK | SANDBOX_NO_FILE_WRITE;
}

/* ── security_check ───────────────────────────────────────── */
int security_check(pcb_t *proc, audit_event_t event, const char *resource) {
    if (!proc) return 0;  /* kernel operations always allowed */

    /* Privilege escalation detection */
    if (event == AUDIT_PRIVESC) {
        proc->sec.threat_score += 20;
        security_audit_log(proc->pid, AUDIT_PRIVESC, proc->name, resource);
        if (proc->sec.threat_score >= THREAT_ALERT_SCORE) {
            kprintf("[SEC ] THREAT! PID=%d score=%u\n",
                    proc->pid, proc->sec.threat_score);
        }
        if (proc->sec.threat_score >= 100) {
            kprintf("[SEC ] Killing threat process PID=%d\n", proc->pid);
            proc_kill(proc->pid, 9);  /* SIGKILL */
            return -1;
        }
    }

    /* Root processes: allow everything (credentials check) */
    if (proc->creds.euid == 0 && (proc->creds.caps & ~0ULL))
        return 0;

    /* MAC profile check */
    spin_lock(&g_mac_lock);
    for (int i = 0; i < g_mac_count; i++) {
        if (__builtin_strcmp(g_mac_profiles[i].profile, proc->sec.profile) == 0) {
            /* Profile found: check event */
            if (event == AUDIT_DENIED) {
                spin_unlock(&g_mac_lock);
                security_audit_log(proc->pid, AUDIT_DENIED, proc->name, resource);
                return -1;
            }
            spin_unlock(&g_mac_lock);
            return 0;
        }
    }
    spin_unlock(&g_mac_lock);

    /* Unknown profile: default deny for non-root */
    if (proc->creds.euid != 0) {
        security_audit_log(proc->pid, AUDIT_DENIED, proc->name, resource);
        return -1;
    }
    return 0;
}

/* ── security_create_sandbox ──────────────────────────────── */
void security_create_sandbox(pcb_t *proc, uint32_t flags) {
    if (!proc) return;
    proc->sec.sandboxed    = true;
    proc->sec.sandbox_flags = flags;
    __builtin_strncpy(proc->sec.profile, "sandbox", sizeof(proc->sec.profile));

    /* Apply seccomp-BPF style syscall filter */
    /* In real implementation: install seccomp filter on all threads */
    /* Here: mark in sec_ctx and enforce during syscall dispatch */

    kprintf("[SEC ] Sandbox applied to PID=%d flags=0x%x\n", proc->pid, flags);
    security_audit_log(proc->pid, AUDIT_EXEC, proc->name, "sandbox_created");
}

/* ── security_audit_log ───────────────────────────────────── */
void security_audit_log(int32_t pid, audit_event_t event,
                         const char *params, const char *detail) {
    spin_lock(&g_audit_lock);

    audit_record_t *rec = &g_audit_ring[g_audit_head % AUDIT_RING_SIZE];
    rec->timestamp_ns = ktime_ns();
    rec->pid          = pid;
    rec->event        = event;

    if (params)
        __builtin_strncpy(rec->params, params, sizeof(rec->params)-1);
    else
        rec->params[0] = 0;

    if (detail)
        __builtin_strncpy(rec->detail, detail, sizeof(rec->detail)-1);
    else
        rec->detail[0] = 0;

    g_audit_head = (g_audit_head + 1) % AUDIT_RING_SIZE;
    if (g_audit_head == g_audit_tail)
        g_audit_tail = (g_audit_tail + 1) % AUDIT_RING_SIZE;

    spin_unlock(&g_audit_lock);
}

/* ── security_threat_detected ─────────────────────────────── */
bool security_threat_detected(pcb_t *proc) {
    return proc && proc->sec.threat_score >= THREAT_ALERT_SCORE;
}

/* ── Capability check ─────────────────────────────────────── */
bool cap_check(pcb_t *proc, int cap) {
    if (!proc) return true;
    return (proc->creds.caps & BIT(cap)) != 0;
}

/* ── Kernel stack canary check ────────────────────────────── */
void check_stack_canary(tcb_t *t) {
    if (!t || !t->kstack) return;
    uint64_t *bottom = (uint64_t*)t->kstack;
    if (*bottom != t->stack_canary) {
        kpanic("STACK CANARY OVERWRITE detected! TID=%d PID=%d",
               t->tid, t->pid);
    }
}

/* ── Crypto primitives (hardware-accelerated stubs) ──────── */
/* AES-256-GCM for file encryption */
int aes256_gcm_encrypt(const uint8_t *key, const uint8_t *iv,
                        const uint8_t *plain, size_t len,
                        uint8_t *cipher, uint8_t *tag) {
    /* TODO: use AES-NI instructions */
    /* Placeholder: XOR with key (NOT PRODUCTION CRYPTO) */
    for (size_t i = 0; i < len; i++)
        cipher[i] = plain[i] ^ key[i % 32];
    __builtin_memset(tag, 0xAB, 16);
    return 0;
}

int aes256_gcm_decrypt(const uint8_t *key, const uint8_t *iv,
                        const uint8_t *cipher, size_t len,
                        const uint8_t *tag, uint8_t *plain) {
    for (size_t i = 0; i < len; i++)
        plain[i] = cipher[i] ^ key[i % 32];
    return 0;
}

/* SHA-256 integrity hash stub */
void sha256(const uint8_t *data, size_t len, uint8_t out[32]) {
    /* TODO: full SHA-256 implementation with AES-NI */
    __builtin_memset(out, 0, 32);
    for (size_t i = 0; i < len; i++)
        out[i % 32] ^= data[i];
}

/* Argon2id password hash stub */
int argon2id_hash(const char *password, const uint8_t *salt,
                   uint8_t out[32]) {
    /* TODO: full Argon2id implementation */
    sha256((const uint8_t*)password,
           __builtin_strlen(password), out);
    for (int i = 0; i < 32; i++)
        out[i] ^= salt[i % 16];
    return 0;
}

/* ── Authentication ───────────────────────────────────────── */
typedef struct {
    char     username[64];
    uint8_t  password_hash[32];
    uint8_t  salt[16];
    uint32_t uid;
    uint32_t gid;
    bool     active;
} user_account_t;

#define MAX_USERS 1024
static user_account_t g_users[MAX_USERS];
static int            g_user_count = 0;

int auth_create_user(const char *username, const char *password,
                     uint32_t uid, uint32_t gid) {
    if (g_user_count >= MAX_USERS) return -1;
    user_account_t *u = &g_users[g_user_count++];
    __builtin_strncpy(u->username, username, sizeof(u->username)-1);
    u->uid    = uid;
    u->gid    = gid;
    u->active = true;
    /* Generate random salt (using TSC for entropy) */
    uint64_t tsc;
    __asm__ volatile("rdtsc" : "=A"(tsc));
    for (int i = 0; i < 16; i++) u->salt[i] = (tsc >> (i*4)) & 0xFF;
    argon2id_hash(password, u->salt, u->password_hash);
    return 0;
}

bool auth_verify(const char *username, const char *password) {
    for (int i = 0; i < g_user_count; i++) {
        if (__builtin_strcmp(g_users[i].username, username) == 0 &&
            g_users[i].active) {
            uint8_t hash[32];
            argon2id_hash(password, g_users[i].salt, hash);
            return __builtin_memcmp(hash, g_users[i].password_hash, 32) == 0;
        }
    }
    return false;
}

/* ── kavshield_init ───────────────────────────────────────── */
void kavshield_init(void) {
    g_audit_head = g_audit_tail = 0;
    g_mac_count  = 0;
    g_user_count = 0;

    g_audit_lock = (spinlock_t)SPINLOCK_INIT;
    g_mac_lock   = (spinlock_t)SPINLOCK_INIT;

    mac_install_defaults();

    /* Create root user */
    auth_create_user("root", "kavryxroot", 0, 0);

    kputs("[SEC ] KavShield initialized: MAC + audit + crypto + auth\n");
    kprintf("[SEC ] %d MAC profiles loaded\n", g_mac_count);
}
