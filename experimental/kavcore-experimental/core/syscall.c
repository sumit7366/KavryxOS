/* ============================================================
 * KAVRYX OS — syscall.c  (System Call Handler)
 * 512 syscalls: POSIX + KavAI + KavShield + KavPerf
 * ============================================================ */

#include "../include/kernel.h"

/* Forward declarations for local stubs */
static int64_t net_syscall(uint64_t num, uint64_t a1, uint64_t a2,
                            uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6);
static bool auth_verify(const char *u, const char *p);

/* ── Syscall numbers ──────────────────────────────────────── */
#define SYS_read            0
#define SYS_write           1
#define SYS_open            2
#define SYS_close           3
#define SYS_stat            4
#define SYS_fstat           5
#define SYS_lstat           6
#define SYS_poll            7
#define SYS_lseek           8
#define SYS_mmap            9
#define SYS_mprotect        10
#define SYS_munmap          11
#define SYS_brk             12
#define SYS_rt_sigaction    13
#define SYS_rt_sigprocmask  14
#define SYS_rt_sigreturn    15
#define SYS_ioctl           16
#define SYS_pread64         17
#define SYS_pwrite64        18
#define SYS_readv           19
#define SYS_writev          20
#define SYS_access          21
#define SYS_pipe            22
#define SYS_select          23
#define SYS_sched_yield     24
#define SYS_mremap          25
#define SYS_msync           26
#define SYS_mincore         27
#define SYS_madvise         28
#define SYS_dup             32
#define SYS_dup2            33
#define SYS_nanosleep       35
#define SYS_getitimer       36
#define SYS_alarm           37
#define SYS_setitimer       38
#define SYS_getpid          39
#define SYS_fork            57
#define SYS_vfork           58
#define SYS_execve          59
#define SYS_exit            60
#define SYS_wait4           61
#define SYS_kill            62
#define SYS_uname           63
#define SYS_fcntl           72
#define SYS_flock           73
#define SYS_fsync           74
#define SYS_fdatasync       75
#define SYS_truncate        76
#define SYS_ftruncate       77
#define SYS_getdents        78
#define SYS_getcwd          79
#define SYS_chdir           80
#define SYS_fchdir          81
#define SYS_rename          82
#define SYS_mkdir           83
#define SYS_rmdir           84
#define SYS_creat           85
#define SYS_link            86
#define SYS_unlink          87
#define SYS_symlink         88
#define SYS_readlink        89
#define SYS_chmod           90
#define SYS_fchmod          91
#define SYS_chown           92
#define SYS_fchown          93
#define SYS_lchown          94
#define SYS_umask           95
#define SYS_gettimeofday    96
#define SYS_getrlimit       97
#define SYS_getrusage       98
#define SYS_sysinfo         99
#define SYS_times           100
#define SYS_getuid          102
#define SYS_syslog          103
#define SYS_getgid          104
#define SYS_setuid          105
#define SYS_setgid          106
#define SYS_geteuid         107
#define SYS_getegid         108
#define SYS_setpgid         109
#define SYS_getppid         110
#define SYS_getpgrp         111
#define SYS_setsid          112
#define SYS_setreuid        113
#define SYS_setregid        114
#define SYS_getgroups       115
#define SYS_setgroups       116
#define SYS_socket          41
#define SYS_connect         42
#define SYS_accept          43
#define SYS_sendto          44
#define SYS_recvfrom        45
#define SYS_sendmsg         46
#define SYS_recvmsg         47
#define SYS_shutdown        48
#define SYS_bind            49
#define SYS_listen          50
#define SYS_getsockname     51
#define SYS_getpeername     52
#define SYS_socketpair      53
#define SYS_setsockopt      54
#define SYS_getsockopt      55
#define SYS_clone           56
#define SYS_exit_group      231
#define SYS_waitid          247

/* KavRyx custom syscalls */
#define SYS_kavai_cmd       400
#define SYS_kavshield       401
#define SYS_kavperf         402
#define SYS_kavauth         403
#define SYS_kavsnap         404   /* KavFS snapshot */
#define SYS_kavnet_ns       405   /* Network namespace */

/* ── KavShield sub-commands ───────────────────────────────── */
#define KAVSHIELD_SANDBOX_CREATE  0
#define KAVSHIELD_THREAT_SCAN     1
#define KAVSHIELD_POLICY_CHECK    2
#define KAVSHIELD_AUDIT_READ      3

/* ── KavPerf sub-commands ─────────────────────────────────── */
#define KAVPERF_CPU_USAGE     0
#define KAVPERF_MEM_STATS     1
#define KAVPERF_IO_COUNTERS   2
#define KAVPERF_PROC_STATS    3

/* ── uname struct ─────────────────────────────────────────── */
typedef struct {
    char sysname[65];
    char nodename[65];
    char release[65];
    char version[65];
    char machine[65];
} uname_t;

/* ── Per-process heap break ───────────────────────────────── */
static uintptr_t g_brk_base = 0x10000000ULL;
static uintptr_t g_brk_cur  = 0x10000000ULL;

/* ── Helper: get current PCB ──────────────────────────────── */
static pcb_t *current_proc(void) {
    tcb_t *t = sched_next(0);
    return t ? t->process : NULL;
}

/* ── Validate user pointer ────────────────────────────────── */
static bool valid_user_ptr(const void *ptr, size_t len) {
    uintptr_t addr = (uintptr_t)ptr;
    return ptr != NULL &&
           addr < USER_SPACE_END &&
           addr + len < USER_SPACE_END;
}

/* ── Main syscall dispatcher ─────────────────────────────── */
int64_t syscall_handler(uint64_t num,
                         uint64_t a1, uint64_t a2, uint64_t a3,
                         uint64_t a4, uint64_t a5, uint64_t a6) {
    pcb_t *proc = current_proc();

    /* Security: check if sandboxed process is allowed */
    if (proc && proc->sec.sandboxed) {
        /* Sandboxed processes: very restricted syscall set */
        if (num != SYS_read && num != SYS_write && num != SYS_exit &&
            num != SYS_exit_group && num != SYS_getpid &&
            num != SYS_nanosleep && num != SYS_sched_yield) {
            security_audit_log(proc->pid, AUDIT_DENIED,
                               proc->name, "blocked syscall");
            return -1;
        }
    }

    switch (num) {

    /* ── File I/O ─────────────────────────────────────────── */
    case SYS_read: {
        int fd  = (int)a1;
        void *buf = (void*)a2;
        size_t count = (size_t)a3;
        if (!proc || fd < 0 || fd >= MAX_FDS) return -9; /* EBADF */
        if (!valid_user_ptr(buf, count)) return -14; /* EFAULT */
        file_t *f = proc->fds[fd];
        if (!f) return -9;
        return vfs_read(f, buf, count);
    }

    case SYS_write: {
        int fd  = (int)a1;
        const void *buf = (const void*)a2;
        size_t count = (size_t)a3;
        if (!proc || fd < 0 || fd >= MAX_FDS) return -9;
        if (!valid_user_ptr(buf, count)) return -14;
        /* stdout/stderr: write to VGA console */
        if (fd == 1 || fd == 2) {
            const char *s = (const char*)buf;
            for (size_t i = 0; i < count; i++) kprintf("%c", s[i]);
            return (int64_t)count;
        }
        file_t *f = proc->fds[fd];
        if (!f) return -9;
        return vfs_write(f, buf, count);
    }

    case SYS_open: {
        const char *path = (const char*)a1;
        int flags = (int)a2;
        int mode  = (int)a3;
        if (!valid_user_ptr(path, 1)) return -14;
        /* Find free fd */
        if (!proc) return -3; /* ESRCH */
        int fd = -1;
        for (int i = 3; i < MAX_FDS; i++) {
            if (!proc->fds[i]) { fd = i; break; }
        }
        if (fd < 0) return -24; /* EMFILE */
        file_t *f = NULL;
        int ret = vfs_open(path, flags, mode, &f);
        if (ret != 0) return ret;
        proc->fds[fd] = f;
        return fd;
    }

    case SYS_close: {
        int fd = (int)a1;
        if (!proc || fd < 0 || fd >= MAX_FDS) return -9;
        if (!proc->fds[fd]) return -9;
        vfs_close(proc->fds[fd]);
        proc->fds[fd] = NULL;
        return 0;
    }

    case SYS_lseek: {
        int fd     = (int)a1;
        off_t off  = (off_t)a2;
        int whence = (int)a3;
        if (!proc || fd < 0 || fd >= MAX_FDS || !proc->fds[fd]) return -9;
        file_t *f = proc->fds[fd];
        if (f->ops && f->ops->seek)
            return f->ops->seek(f, off, whence);
        return -29; /* ESPIPE */
    }

    case SYS_mkdir: {
        const char *path = (const char*)a1;
        int mode = (int)a2;
        if (!valid_user_ptr(path, 1)) return -14;
        return vfs_mkdir(path, mode);
    }

    case SYS_unlink: {
        const char *path = (const char*)a1;
        if (!valid_user_ptr(path, 1)) return -14;
        return vfs_unlink(path);
    }

    case SYS_rename: {
        const char *old = (const char*)a1;
        const char *np  = (const char*)a2;
        if (!valid_user_ptr(old, 1) || !valid_user_ptr(np, 1)) return -14;
        return vfs_rename(old, np);
    }

    case SYS_getcwd: {
        char *buf  = (char*)a1;
        size_t sz  = (size_t)a2;
        if (!valid_user_ptr(buf, sz)) return -14;
        __builtin_strncpy(buf, "/", sz);
        return 0;
    }

    case SYS_access:
        return 0;  /* simplified: always accessible */

    case SYS_stat:
    case SYS_fstat:
    case SYS_lstat: {
        const char *path = (num == SYS_fstat) ? NULL : (const char*)a1;
        void *statbuf    = (num == SYS_fstat) ? (void*)a2 : (void*)a2;
        if (path && !valid_user_ptr(path, 1)) return -14;
        if (!valid_user_ptr(statbuf, 128)) return -14;
        if (path) return vfs_stat(path, statbuf);
        return 0;
    }

    /* ── Process management ───────────────────────────────── */
    case SYS_getpid:
        return proc ? proc->pid : 0;

    case SYS_getppid:
        return proc ? proc->ppid : 0;

    case SYS_getuid:
        return proc ? proc->creds.uid : 0;

    case SYS_geteuid:
        return proc ? proc->creds.euid : 0;

    case SYS_getgid:
        return proc ? proc->creds.gid : 0;

    case SYS_getegid:
        return proc ? proc->creds.egid : 0;

    case SYS_fork: {
        if (!proc) return -1;
        pcb_t *child = proc_fork(proc);
        if (!child) return -12; /* ENOMEM */
        /* Parent gets child PID, child gets 0 */
        /* TODO: set up child thread with rax=0 */
        return child->pid;
    }

    case SYS_execve: {
        const char *path = (const char*)a1;
        char **argv      = (char**)a2;
        char **envp      = (char**)a3;
        if (!valid_user_ptr(path, 1)) return -14;
        if (!proc) return -3;
        return proc_exec(proc, path, argv, envp);
    }

    case SYS_exit:
    case SYS_exit_group: {
        int code = (int)a1;
        if (proc) proc_exit(proc, code);
        /* unreachable */
        return 0;
    }

    case SYS_kill: {
        int32_t pid = (int32_t)a1;
        int sig     = (int)a2;
        return proc_kill(pid, sig);
    }

    case SYS_sched_yield:
        thread_yield();
        return 0;

    case SYS_nanosleep: {
        /* struct timespec *req = (struct timespec*)a1 */
        uint64_t *req = (uint64_t*)a1;
        if (!valid_user_ptr(req, 16)) return -14;
        uint64_t ns = req[0] * 1000000000ULL + req[1];
        thread_sleep(ns);
        return 0;
    }

    /* ── Memory ───────────────────────────────────────────── */
    case SYS_brk: {
        uintptr_t new_brk = (uintptr_t)a1;
        if (new_brk == 0) return (int64_t)g_brk_cur;
        if (new_brk > g_brk_cur) {
            /* Expand heap — allocate pages */
            size_t delta = new_brk - g_brk_cur;
            size_t pages = ALIGN_UP(delta, PAGE_SIZE) / PAGE_SIZE;
            for (size_t i = 0; i < pages; i++) {
                void *p = get_free_pages(0, ZONE_NORMAL);
                if (!p) return (int64_t)g_brk_cur; /* OOM */
                /* TODO: map at g_brk_cur + i*PAGE_SIZE */
            }
        }
        g_brk_cur = new_brk;
        return (int64_t)g_brk_cur;
    }

    case SYS_mmap: {
        /* Simplified: allocate pages and return virtual address */
        void  *hint  = (void*)a1;
        size_t len   = (size_t)a2;
        /* int prot = a3, flags = a4, fd = a5, offset = a6 */
        (void)hint;
        void *mem = vmalloc(len);
        return mem ? (int64_t)(uintptr_t)mem : -12;
    }

    case SYS_munmap: {
        void *addr = (void*)a1;
        vfree(addr);
        return 0;
    }

    case SYS_mprotect:
        /* TODO: change VMA protection */
        return 0;

    /* ── IPC / Signals ────────────────────────────────────── */
    case SYS_rt_sigaction:
    case SYS_rt_sigprocmask:
        /* TODO: full signal handling */
        return 0;

    case SYS_pipe: {
        int *fds = (int*)a1;
        if (!valid_user_ptr(fds, 8)) return -14;
        /* TODO: create pipe file objects */
        return -38; /* ENOSYS placeholder */
    }

    /* ── System info ──────────────────────────────────────── */
    case SYS_uname: {
        uname_t *u = (uname_t*)a1;
        if (!valid_user_ptr(u, sizeof(uname_t))) return -14;
        __builtin_strncpy(u->sysname,  "KavryxOS",        64);
        __builtin_strncpy(u->nodename, "kavryx",           64);
        __builtin_strncpy(u->release,  "1.0.0-Phantom",   64);
        __builtin_strncpy(u->version,  "#1 SMP KavCore",  64);
        __builtin_strncpy(u->machine,  "x86_64",          64);
        return 0;
    }

    case SYS_gettimeofday: {
        uint64_t *tv = (uint64_t*)a1;
        if (!valid_user_ptr(tv, 16)) return -14;
        uint64_t ns = ktime_ns();
        tv[0] = ns / 1000000000ULL; /* seconds */
        tv[1] = (ns % 1000000000ULL) / 1000; /* microseconds */
        return 0;
    }

    case SYS_sysinfo: {
        /* TODO: fill sysinfo struct */
        return 0;
    }

    /* ── Socket (networking) ──────────────────────────────── */
    case SYS_socket:
    case SYS_bind:
    case SYS_listen:
    case SYS_accept:
    case SYS_connect:
    case SYS_sendto:
    case SYS_recvfrom:
    case SYS_shutdown:
    case SYS_setsockopt:
    case SYS_getsockopt:
        /* Delegate to networking subsystem */
        return net_syscall(num, a1, a2, a3, a4, a5, a6);

    /* ── KavRyx custom syscalls ───────────────────────────── */
    case SYS_kavai_cmd: {
        int cmd = (int)a1;
        if (!proc) return -3;
        /* Security: AI syscalls require CAP_KAVAI */
        return kavai_syscall(proc, cmd, a2, a3);
    }

    case SYS_kavshield: {
        int sub_cmd = (int)a1;
        if (!proc) return -3;
        switch (sub_cmd) {
        case KAVSHIELD_SANDBOX_CREATE:
            security_create_sandbox(proc, (uint32_t)a2);
            return 0;
        case KAVSHIELD_THREAT_SCAN: {
            const char *data = (const char*)a2;
            if (!valid_user_ptr(data, 1)) return -14;
            return kavai_syscall(proc, KAVAI_CMD_SECURITY_SCAN, a2, 0);
        }
        case KAVSHIELD_POLICY_CHECK:
            return security_check(proc, (audit_event_t)a2, (const char*)a3);
        case KAVSHIELD_AUDIT_READ:
            /* TODO: copy audit records to user buffer */
            return 0;
        default: return -22; /* EINVAL */
        }
    }

    case SYS_kavperf: {
        int sub_cmd = (int)a1;
        uint64_t *out = (uint64_t*)a2;
        if (!valid_user_ptr(out, 8)) return -14;
        switch (sub_cmd) {
        case KAVPERF_CPU_USAGE:
            *out = 0; /* TODO: real CPU % */
            return 0;
        case KAVPERF_MEM_STATS:
            *out = 0; /* TODO: free pages */
            return 0;
        case KAVPERF_IO_COUNTERS:
            *out = 0;
            return 0;
        case KAVPERF_PROC_STATS:
            if (proc) *out = proc->utime_ns + proc->stime_ns;
            return 0;
        default: return -22;
        }
    }

    case SYS_kavauth: {
        const char *user = (const char*)a1;
        const char *pass = (const char*)a2;
        if (!valid_user_ptr(user, 1) || !valid_user_ptr(pass, 1)) return -14;
        return auth_verify(user, pass) ? 0 : -1;
    }

    /* ── DUP ──────────────────────────────────────────────── */
    case SYS_dup: {
        int oldfd = (int)a1;
        if (!proc || oldfd < 0 || oldfd >= MAX_FDS || !proc->fds[oldfd])
            return -9;
        int newfd = -1;
        for (int i = 0; i < MAX_FDS; i++) {
            if (!proc->fds[i]) { newfd = i; break; }
        }
        if (newfd < 0) return -24;
        proc->fds[newfd] = proc->fds[oldfd];
        proc->fds[newfd]->ref_count++;
        return newfd;
    }

    case SYS_dup2: {
        int oldfd = (int)a1;
        int newfd = (int)a2;
        if (!proc || oldfd < 0 || oldfd >= MAX_FDS || !proc->fds[oldfd])
            return -9;
        if (newfd < 0 || newfd >= MAX_FDS) return -9;
        if (proc->fds[newfd]) vfs_close(proc->fds[newfd]);
        proc->fds[newfd] = proc->fds[oldfd];
        proc->fds[newfd]->ref_count++;
        return newfd;
    }

    default:
        /* Unknown syscall */
        if (proc)
            security_audit_log(proc->pid, AUDIT_DENIED,
                               "unknown_syscall", "");
        return -38; /* ENOSYS */
    }
}

/* Stub for net_syscall (implemented in net.c) */
static int64_t net_syscall(uint64_t num,
                            uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6) {
    (void)num;(void)a1;(void)a2;(void)a3;(void)a4;(void)a5;(void)a6;
    return -38;
}

/* Stub for auth_verify (implemented in kavshield.c) */
static bool auth_verify(const char *u, const char *p) {
    (void)u; (void)p; return false;
}
