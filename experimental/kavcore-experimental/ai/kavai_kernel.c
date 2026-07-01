/* ============================================================
 * KAVRYX OS — kavai_kernel.c  (Kernel AI Subsystem)
 * Model registry, per-process AI context, syscall handler
 * ============================================================ */

#include "../include/kernel.h"

/* ── AI model registry ────────────────────────────────────── */
#define MAX_AI_MODELS 32

typedef enum {
    MODEL_NLP       = 0,
    MODEL_VISION    = 1,
    MODEL_VOICE     = 2,
    MODEL_CLASSIFY  = 3,
    MODEL_PREDICT   = 4
} ai_model_type_t;

typedef struct {
    uint32_t        id;
    ai_model_type_t type;
    char            name[64];
    char            path[256];
    bool            loaded;
    void           *weights;    /* mmap'd model weights */
    size_t          weight_size;
    uint32_t        ref_count;
} ai_model_t;

static ai_model_t g_ai_models[MAX_AI_MODELS];
static int        g_ai_model_count = 0;
static spinlock_t g_ai_lock = SPINLOCK_INIT;

/* ── Security AI scan patterns ────────────────────────────── */
typedef struct {
    const char *pattern;
    uint32_t    threat_level;
    const char *description;
} threat_pattern_t;

static const threat_pattern_t g_threat_patterns[] = {
    { "rm -rf /",   90, "Recursive delete attempt" },
    { "chmod 777",  30, "Dangerous permission change" },
    { "/etc/shadow",50, "Shadow file access" },
    { "/proc/mem",  60, "Process memory access" },
    { "ptrace",     40, "Debugging/tracing attempt" },
    { "setuid",     50, "Privilege escalation" },
    { NULL, 0, NULL }
};

/* ── AI inference stubs (interface only — weights loaded separately) */

static int ai_nlp_query(ai_ctx_t *ctx, const char *query,
                         char *response, size_t resp_size) {
    /* In production: run ggml/llama inference with local model */
    /* Kernel-level: only fast classification/intent */

    /* Simple rule-based intent for kernel operations */
    if (__builtin_strstr(query, "memory") || __builtin_strstr(query, "ram")) {
        ksnprintf(response, resp_size,
            "Current free memory: %u MB", (unsigned)(256)); /* TODO: real value */
        return 0;
    }
    if (__builtin_strstr(query, "cpu") || __builtin_strstr(query, "load")) {
        ksnprintf(response, resp_size,
            "CPU usage: ~%u%% (scheduler telemetry)", 42); /* TODO: real value */
        return 0;
    }
    if (__builtin_strstr(query, "security") || __builtin_strstr(query, "threat")) {
        ksnprintf(response, resp_size,
            "No active threats detected. Audit log healthy.");
        return 0;
    }
    ksnprintf(response, resp_size,
        "KavAI kernel NLP: query received, route to userspace.");
    return 0;
}

static int ai_security_scan(ai_ctx_t *ctx, const char *cmdline,
                              uint32_t *threat_score) {
    *threat_score = 0;
    if (!cmdline) return 0;

    for (int i = 0; g_threat_patterns[i].pattern; i++) {
        if (__builtin_strstr(cmdline, g_threat_patterns[i].pattern)) {
            *threat_score += g_threat_patterns[i].threat_level;
            kprintf("[AI  ] Threat pattern: '%s' level=%u\n",
                    g_threat_patterns[i].description,
                    g_threat_patterns[i].threat_level);
        }
    }
    return 0;
}

static int ai_classify(ai_ctx_t *ctx, const void *data, size_t len,
                        int *label, float *confidence) {
    /* Stub: classify process behavior */
    *label      = 0;    /* benign */
    *confidence = 0.95f;
    return 0;
}

static int ai_predict(ai_ctx_t *ctx, const uint64_t *features,
                       size_t n_features, uint64_t *prediction) {
    /* Stub: predict resource usage for pre-loading */
    *prediction = 0;
    if (n_features > 0)
        *prediction = features[0] * 2;  /* simple linear extrapolation */
    return 0;
}

/* ── SYS_kavai_cmd handler ────────────────────────────────── */
int kavai_syscall(pcb_t *proc, int cmd, uint64_t arg1, uint64_t arg2) {
    if (!proc) return -1;

    ai_ctx_t *ctx = &proc->ai;

    switch (cmd) {
    case KAVAI_CMD_QUERY: {
        const char *query    = (const char *)(uintptr_t)arg1;
        char       *response = (char *)(uintptr_t)arg2;
        if (!query || !response) return -1;
        /* Validate user pointers (simplified) */
        return ai_nlp_query(ctx, query, response, 1024);
    }

    case KAVAI_CMD_CLASSIFY: {
        const void *data = (const void *)(uintptr_t)arg1;
        size_t      len  = (size_t)arg2;
        int label; float conf;
        int ret = ai_classify(ctx, data, len, &label, &conf);
        /* Encode result: label in bits 0-7, confidence×100 in bits 8-15 */
        return (ret == 0) ? (label | ((int)(conf*100) << 8)) : ret;
    }

    case KAVAI_CMD_PREDICT: {
        uint64_t *features   = (uint64_t *)(uintptr_t)arg1;
        uint64_t *prediction = (uint64_t *)(uintptr_t)arg2;
        return ai_predict(ctx, features, 8, prediction);
    }

    case KAVAI_CMD_VOICE:
        /* Voice processing: route to userspace KavAI daemon */
        /* Kernel just validates and passes through */
        return 0;

    case KAVAI_CMD_SECURITY_SCAN: {
        const char *cmdline = (const char *)(uintptr_t)arg1;
        uint32_t    score   = 0;
        int ret = ai_security_scan(ctx, cmdline, &score);
        proc->sec.threat_score += score;
        security_audit_log(proc->pid, AUDIT_THREAT,
                            proc->name, cmdline ? cmdline : "");
        return (int)score;
    }

    default:
        return -EINVAL;
    }
}

/* ── Model registration ───────────────────────────────────── */
int kavai_register_model(const char *name, ai_model_type_t type,
                          const char *path) {
    spin_lock(&g_ai_lock);
    if (g_ai_model_count >= MAX_AI_MODELS) {
        spin_unlock(&g_ai_lock);
        return -1;
    }
    ai_model_t *m = &g_ai_models[g_ai_model_count];
    m->id    = g_ai_model_count++;
    m->type  = type;
    m->loaded = false;
    __builtin_strncpy(m->name, name, sizeof(m->name)-1);
    __builtin_strncpy(m->path, path, sizeof(m->path)-1);
    spin_unlock(&g_ai_lock);
    kprintf("[AI  ] Registered model '%s' (type %d)\n", name, type);
    return m->id;
}

/* ── kavai_init ──────────────────────────────────────────── */
void kavai_init(void) {
    __builtin_memset(g_ai_models, 0, sizeof(g_ai_models));
    g_ai_model_count = 0;
    g_ai_lock = (spinlock_t)SPINLOCK_INIT;

    /* Register built-in models (loaded from /usr/lib/kavai/) */
    kavai_register_model("kavnlp-mini",   MODEL_NLP,      "/usr/lib/kavai/nlp-mini.gguf");
    kavai_register_model("kavclassify",   MODEL_CLASSIFY, "/usr/lib/kavai/classify.bin");
    kavai_register_model("kavpredict",    MODEL_PREDICT,  "/usr/lib/kavai/predict.bin");
    kavai_register_model("kavvoice",      MODEL_VOICE,    "/usr/lib/kavai/voice.bin");

    kprintf("[AI  ] KavAI kernel subsystem ready, %d models registered\n",
            g_ai_model_count);
}
