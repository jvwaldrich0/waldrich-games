// SPDX-License-Identifier: GPL-3.0-or-later
#include "confine.h"

#include <cerrno>
#include <cstddef>
#include <csignal>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

static bool files()
{
    const int version = int(syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION));
    if (version < 1)
        return false;
    constexpr __u64 read = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR | LANDLOCK_ACCESS_FS_EXECUTE;
    landlock_ruleset_attr all{};
    all.handled_access_fs = (LANDLOCK_ACCESS_FS_MAKE_SYM << 1) - 1; // all of the first version
    if (version >= 3)
        all.handled_access_fs |= LANDLOCK_ACCESS_FS_REFER | LANDLOCK_ACCESS_FS_TRUNCATE;
    if (version >= 6)
        all.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
    const int rules = int(syscall(SYS_landlock_create_ruleset, &all, version >= 6 ? sizeof all : offsetof(landlock_ruleset_attr, handled_access_net), 0));
    if (rules < 0)
        return false;
    for (const char *path : {"/usr", "/lib", "/lib64", "/nix/store"}) { // the plugins that know the formats
        landlock_path_beneath_attr rule{};
        rule.allowed_access = read;
        rule.parent_fd = open(path, O_PATH | O_CLOEXEC);
        if (rule.parent_fd < 0)
            continue;
        syscall(SYS_landlock_add_rule, rules, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
        close(rule.parent_fd);
    }
    const bool good = !syscall(SYS_landlock_restrict_self, rules, 0);
    close(rules);
    return good;
}

static bool calls()
{
#if defined(__x86_64__)
    constexpr unsigned Arch = AUDIT_ARCH_X86_64;
#elif defined(__aarch64__)
    constexpr unsigned Arch = AUDIT_ARCH_AARCH64;
#elif defined(__riscv) && __riscv_xlen == 64
    constexpr unsigned Arch = AUDIT_ARCH_RISCV64;
#else
    return false;
    constexpr unsigned Arch = 0;
#endif
    static constexpr unsigned refused[] = {SYS_socket, SYS_socketpair, SYS_connect, SYS_bind, SYS_listen, SYS_execve, SYS_execveat, SYS_ptrace, SYS_process_vm_readv, SYS_process_vm_writev, SYS_process_madvise, SYS_pidfd_getfd, SYS_pidfd_open, SYS_pidfd_send_signal,
        SYS_io_uring_setup, SYS_kill, SYS_tkill, SYS_rt_sigqueueinfo, SYS_fchmodat, SYS_fchownat, SYS_fchmod, SYS_fchown, SYS_utimensat, SYS_setxattr, SYS_lsetxattr, SYS_fsetxattr, SYS_removexattr, SYS_lremovexattr, SYS_fremovexattr, SYS_mount, SYS_umount2,
        SYS_unshare, SYS_setns, SYS_add_key, SYS_keyctl, SYS_request_key, SYS_bpf, SYS_userfaultfd, SYS_perf_event_open, SYS_shmget, SYS_shmat, SYS_msgget, SYS_mq_open, SYS_syslog, SYS_sched_setaffinity, SYS_prlimit64, 452 /* fchmodat2 */, 463 /* setxattrat */, 466 /* removexattrat */,
#ifdef __x86_64__
        SYS_chmod, SYS_chown, SYS_lchown, SYS_utime, SYS_utimes, SYS_futimesat,
#endif
    };
    std::vector<sock_filter> code{
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, Arch, 1, 0), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)), BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM), // x32
    };
    for (const unsigned call : refused) {
        code.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, call, 0, 1));
        code.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM));
    }
    code.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    const sock_fprog filter{static_cast<unsigned short>(code.size()), code.data()};
    return !syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &filter);
}

bool confine()
{
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    const auto most = [](__rlimit_resource what, rlim_t value) {
        const rlimit limit{value, value};
        setrlimit(what, &limit);
    };
    most(RLIMIT_CORE, 1); // a broken picture isn't a crash to report; 0 would still report it
    most(RLIMIT_FSIZE, 0);
#ifndef __SANITIZE_ADDRESS__
    most(RLIMIT_DATA, 700 << 20);
#endif
    return !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) && files() && calls();
}
