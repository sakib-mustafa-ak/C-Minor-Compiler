#define _XOPEN_SOURCE 700

#include "common.h"
#include "diagnostics.h"
#include "strbuf.h"
#include "toolchain.h"

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct TestRunResult {
    int exit_code;
    CmStrBuf out;
    CmStrBuf err;
} TestRunResult;

static char g_cminorcc_path[4096];
static char g_examples_dir[4096];

static void result_init(TestRunResult *r) {
    r->exit_code = -1;
    cm_sb_init(&r->out);
    cm_sb_init(&r->err);
}

static void result_destroy(TestRunResult *r) {
    cm_sb_destroy(&r->out);
    cm_sb_destroy(&r->err);
}

static void drain_pipe(int fd, CmStrBuf *sb, bool *eof) {
    char buf[4096];
    *eof = false;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            bool ok = cm_sb_append_n(sb, buf, (size_t)n);
            assert(ok);
        } else if (n == 0) {
            *eof = true;
            return;
        } else if (errno == EINTR) {
            continue;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return;
        } else {
            *eof = true;
            return;
        }
    }
}

static void run_cmd(const char *cwd,
                    char *const argv[],
                    const char *path_override,
                    const char *real_llc_env,
                    TestRunResult *res) {
    result_init(res);

    int out_p[2];
    int err_p[2];
    assert(pipe(out_p) == 0);
    assert(pipe(err_p) == 0);

    pid_t pid = fork();
    assert(pid >= 0);

    if (pid == 0) {
        close(out_p[0]);
        close(err_p[0]);
        if (cwd) {
            if (chdir(cwd) != 0) {
                _exit(126);
            }
        }
        if (path_override) {
            setenv("PATH", path_override, 1);
        }
        if (real_llc_env) {
            setenv("REAL_LLC", real_llc_env, 1);
        }
        dup2(out_p[1], STDOUT_FILENO);
        dup2(err_p[1], STDERR_FILENO);
        if (out_p[1] > STDERR_FILENO) {
            close(out_p[1]);
        }
        if (err_p[1] > STDERR_FILENO) {
            close(err_p[1]);
        }
        execvp(argv[0], argv);
        _exit(127);
    }

    close(out_p[1]);
    close(err_p[1]);
    fcntl(out_p[0], F_SETFL, fcntl(out_p[0], F_GETFL) | O_NONBLOCK);
    fcntl(err_p[0], F_SETFL, fcntl(err_p[0], F_GETFL) | O_NONBLOCK);

    while (out_p[0] >= 0 || err_p[0] >= 0) {
        struct pollfd pfds[2];
        nfds_t n = 0u;
        int io = -1;
        int ie = -1;
        if (out_p[0] >= 0) {
            io = (int)n;
            pfds[n].fd = out_p[0];
            pfds[n].events = POLLIN;
            pfds[n].revents = 0;
            n++;
        }
        if (err_p[0] >= 0) {
            ie = (int)n;
            pfds[n].fd = err_p[0];
            pfds[n].events = POLLIN;
            pfds[n].revents = 0;
            n++;
        }
        int prc = poll(pfds, n, 10000);
        assert(prc > 0);
        if (io >= 0 && (pfds[io].revents & (POLLIN | POLLHUP | POLLERR))) {
            bool eof = false;
            drain_pipe(out_p[0], &res->out, &eof);
            if (eof) {
                close(out_p[0]);
                out_p[0] = -1;
            }
        }
        if (ie >= 0 && (pfds[ie].revents & (POLLIN | POLLHUP | POLLERR))) {
            bool eof = false;
            drain_pipe(err_p[0], &res->err, &eof);
            if (eof) {
                close(err_p[0]);
                err_p[0] = -1;
            }
        }
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    assert(WIFEXITED(status));
    res->exit_code = WEXITSTATUS(status);
}

static void run_cminorcc(const char *cwd,
                         const char *path_override,
                         const char *real_llc_env,
                         TestRunResult *res,
                         const char *a1,
                         const char *a2,
                         const char *a3,
                         const char *a4,
                         const char *a5) {
    char *argv[7];
    size_t k = 0u;
    argv[k++] = g_cminorcc_path;
    if (a1) argv[k++] = (char *)(uintptr_t)a1;
    if (a2) argv[k++] = (char *)(uintptr_t)a2;
    if (a3) argv[k++] = (char *)(uintptr_t)a3;
    if (a4) argv[k++] = (char *)(uintptr_t)a4;
    if (a5) argv[k++] = (char *)(uintptr_t)a5;
    argv[k] = NULL;
    run_cmd(cwd, argv, path_override, real_llc_env, res);
}

static void write_bytes(const char *path, const void *data, size_t len, mode_t mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    assert(fd >= 0);
    size_t off = 0u;
    while (off < len) {
        ssize_t n = write(fd, (const char *)data + off, len - off);
        assert(n > 0);
        off += (size_t)n;
    }
    assert(close(fd) == 0);
}

static void write_str(const char *path, const char *s) {
    write_bytes(path, s, strlen(s), 0644);
}

static void read_file_bytes(const char *path, CmStrBuf *out) {
    cm_sb_init(out);
    int fd = open(path, O_RDONLY);
    assert(fd >= 0);
    char buf[4096];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            assert(cm_sb_append_n(out, buf, (size_t)n));
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            assert(false);
        }
    }
    close(fd);
}

static void assert_file_bytes(const char *path, const char *expected, size_t expected_len) {
    CmStrBuf got;
    read_file_bytes(path, &got);
    assert(got.len == expected_len);
    assert(memcmp(got.data, expected, expected_len) == 0);
    cm_sb_destroy(&got);
}

static bool file_exists(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0;
}

static bool is_reg_file(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool is_dir(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static void assert_no_temp_dirs_rec(const char *dir_path) {
    DIR *d = opendir(dir_path);
    assert(d != NULL);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        assert(strncmp(ent->d_name, ".cminorcc-", 10) != 0);
        char child[4096];
        snprintf(child, sizeof(child), "%s/%s", dir_path, ent->d_name);
        struct stat st;
        if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode)) {
            assert_no_temp_dirs_rec(child);
        }
    }
    closedir(d);
}

static void assert_no_s_files(const char *dir_path) {
    DIR *d = opendir(dir_path);
    assert(d != NULL);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        size_t len = strlen(ent->d_name);
        if (len >= 2u && strcmp(ent->d_name + len - 2u, ".s") == 0) {
            fprintf(stderr, "Unexpected .s file found: %s/%s\n", dir_path, ent->d_name);
            assert(false);
        }
    }
    closedir(d);
}

static void remove_tree(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) {
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        chmod(path, 0700);
        DIR *d = opendir(path);
        if (d) {
            struct dirent *ent;
            while ((ent = readdir(d)) != NULL) {
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
                    continue;
                }
                char child[4096];
                snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
                remove_tree(child);
            }
            closedir(d);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

static void find_real_llc(char *out, size_t out_sz) {
    char which_cmd[] = "which";
    char llc_name[] = "llc";
    char *argv[] = {which_cmd, llc_name, NULL};
    TestRunResult r;
    run_cmd(NULL, argv, NULL, NULL, &r);
    assert(r.exit_code == 0);
    size_t len = r.out.len;
    while (len > 0u && (r.out.data[len - 1u] == '\n' || r.out.data[len - 1u] == '\r')) {
        len--;
    }
    assert(len > 0u && len < out_sz);
    memcpy(out, r.out.data, len);
    out[len] = '\0';
    result_destroy(&r);
}

static const char *SOURCE_OK = "int main(void) { return 0; }";
static const char SENTINEL[] = {'o', 'l', 'd', ' ', 'a', 's', 'm', '\0', '\xff'};

static void make_workdir(char *buf, size_t sz) {
    snprintf(buf, sz, "/tmp/cminorcc-cli-test-XXXXXX");
    assert(mkdtemp(buf) != NULL);
    char src_path[4096];
    snprintf(src_path, sizeof(src_path), "%s/test.cm", buf);
    write_str(src_path, SOURCE_OK);
}

static void test_public_cli_actions_and_determinism(void) {
    char work[512];
    make_workdir(work, sizeof(work));

    struct {
        const char *flag;
        const char *fragment;
    } stages[] = {
        {"--dump-tokens", "int"},
        {"--dump-ast", "Program"},
        {"--dump-symbols", "signature=int (void)"},
        {"--dump-ir", "function #"},
        {"--emit-backend-ir", "target triple = \"x86_64-pc-linux-gnu\""}
    };

    for (size_t i = 0u; i < sizeof(stages) / sizeof(stages[0]); i++) {
        TestRunResult r1, r2;
        run_cminorcc(work, NULL, NULL, &r1, stages[i].flag, "test.cm", NULL, NULL, NULL);
        run_cminorcc(work, NULL, NULL, &r2, stages[i].flag, "test.cm", NULL, NULL, NULL);
        assert(r1.exit_code == 0);
        assert(r1.err.len == 0u);
        assert(strstr(cm_sb_cstr(&r1.out), stages[i].fragment) != NULL);
        assert(r1.out.len == r2.out.len);
        assert(memcmp(cm_sb_cstr(&r1.out), cm_sb_cstr(&r2.out), r1.out.len) == 0);
        result_destroy(&r1);
        result_destroy(&r2);
    }

    TestRunResult chk;
    run_cminorcc(work, NULL, NULL, &chk, "--check", "test.cm", NULL, NULL, NULL);
    assert(chk.exit_code == 0 && chk.out.len == 0u && chk.err.len == 0u);
    result_destroy(&chk);

    TestRunResult ir_stdout, ir_file;
    run_cminorcc(work, NULL, NULL, &ir_stdout, "--emit-backend-ir", "test.cm", NULL, NULL, NULL);
    run_cminorcc(work, NULL, NULL, &ir_file, "--emit-backend-ir", "test.cm", "-o", "only.ll", NULL);
    assert(ir_file.exit_code == 0 && ir_file.out.len == 0u && ir_file.err.len == 0u);
    char only_ll[4096];
    snprintf(only_ll, sizeof(only_ll), "%s/only.ll", work);
    assert_file_bytes(only_ll, cm_sb_cstr(&ir_stdout.out), ir_stdout.out.len);
    result_destroy(&ir_stdout);
    result_destroy(&ir_file);
    assert_no_s_files(work);

    CmStrBuf llvm_ver;
    CmDiagList diags;
    cm_sb_init(&llvm_ver);
    cm_diags_init(&diags);
    assert(cm_llvm_version(&llvm_ver, &diags) == CM_OK);

    TestRunResult h1, h2, ver, cap;
    run_cminorcc(work, NULL, NULL, &h1, "--help", NULL, NULL, NULL, NULL);
    run_cminorcc(work, NULL, NULL, &h2, "-h", NULL, NULL, NULL, NULL);
    run_cminorcc(work, NULL, NULL, &ver, "--version", NULL, NULL, NULL, NULL);
    run_cminorcc(work, NULL, NULL, &cap, "--capabilities", NULL, NULL, NULL, NULL);
    assert(h1.exit_code == 0 && h1.err.len == 0u && strstr(cm_sb_cstr(&h1.out), "--dump-ir") != NULL);
    assert(h2.exit_code == 0 && h2.err.len == 0u && h1.out.len == h2.out.len);
    assert(ver.exit_code == 0 && ver.err.len == 0u && strstr(cm_sb_cstr(&ver.out), CM_VERSION) != NULL);
    assert(cap.exit_code == 0 && cap.err.len == 0u);
    assert(strstr(cm_sb_cstr(&cap.out), cm_sb_cstr(&llvm_ver)) != NULL);
    assert(strstr(cm_sb_cstr(&cap.out), CM_TARGET_TRIPLE) != NULL);
    result_destroy(&h1);
    result_destroy(&h2);
    result_destroy(&ver);
    result_destroy(&cap);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&llvm_ver);

    TestRunResult comp1, comp2, comp3;
    run_cminorcc(work, NULL, NULL, &comp1, "test.cm", NULL, NULL, NULL, NULL);
    assert(comp1.exit_code == 0 && comp1.out.len == 0u && comp1.err.len == 0u);
    run_cminorcc(work, NULL, NULL, &comp2, "--backend=llvm", "test.cm", "-o", "other.s", NULL);
    assert(comp2.exit_code == 0 && comp2.out.len == 0u && comp2.err.len == 0u);
    run_cminorcc(work, NULL, NULL, &comp3, "--backend", "llvm", "test.cm", "-o", "other2.s");
    assert(comp3.exit_code == 0 && comp3.out.len == 0u && comp3.err.len == 0u);

    char test_s[4096], other_s[4096], other2_s[4096];
    snprintf(test_s, sizeof(test_s), "%s/test.s", work);
    snprintf(other_s, sizeof(other_s), "%s/other.s", work);
    snprintf(other2_s, sizeof(other2_s), "%s/other2.s", work);

    CmStrBuf b1, b2, b3;
    read_file_bytes(test_s, &b1);
    read_file_bytes(other_s, &b2);
    read_file_bytes(other2_s, &b3);
    assert(strstr(cm_sb_cstr(&b1), "main:") != NULL);
    assert(b1.len == b2.len && memcmp(b1.data, b2.data, b1.len) == 0);
    assert(b1.len == b3.len && memcmp(b1.data, b3.data, b1.len) == 0);
    cm_sb_destroy(&b1);
    cm_sb_destroy(&b2);
    cm_sb_destroy(&b3);

    result_destroy(&comp1);
    result_destroy(&comp2);
    result_destroy(&comp3);
    assert_no_temp_dirs_rec(work);
    remove_tree(work);
}

static void test_nonbackend_actions_when_llc_missing(void) {
    char work[512];
    make_workdir(work, sizeof(work));

    const char *modes[] = {
        "--check", "--dump-tokens", "--dump-ast",
        "--dump-symbols", "--dump-ir", "--emit-backend-ir"
    };
    for (size_t i = 0u; i < sizeof(modes) / sizeof(modes[0]); i++) {
        TestRunResult r;
        run_cminorcc(work, work, NULL, &r, modes[i], "test.cm", NULL, NULL, NULL);
        assert(r.exit_code == 0);
        assert(r.err.len == 0u);
        result_destroy(&r);
    }

    TestRunResult cap;
    run_cminorcc(work, work, NULL, &cap, "--capabilities", NULL, NULL, NULL, NULL);
    assert(cap.exit_code == 1);
    assert(cap.out.len == 0u);
    assert(strstr(cm_sb_cstr(&cap.err), "[BACKEND_ERROR]") != NULL);
    assert(strstr(cm_sb_cstr(&cap.err), "llc --version") != NULL);
    result_destroy(&cap);

    assert_no_s_files(work);
    assert_no_temp_dirs_rec(work);
    remove_tree(work);
}

static void test_backend_failures_preserve_destination(void) {
    char work[512];
    make_workdir(work, sizeof(work));

    char out_s[4096];
    snprintf(out_s, sizeof(out_s), "%s/out.s", work);
    write_bytes(out_s, SENTINEL, sizeof(SENTINEL), 0644);

    /* 1. Missing llc */
    TestRunResult missing;
    run_cminorcc(work, work, NULL, &missing, "test.cm", "-o", "out.s", NULL, NULL);
    assert(missing.exit_code == 1);
    assert(missing.out.len == 0u);
    assert(strstr(cm_sb_cstr(&missing.err), "[BACKEND_ERROR]") != NULL);
    assert(strstr(cm_sb_cstr(&missing.err),
                  "llc -O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm") != NULL);
    assert(strstr(cm_sb_cstr(&missing.err), "status unavailable") != NULL);
    assert_file_bytes(out_s, SENTINEL, sizeof(SENTINEL));
    assert_no_temp_dirs_rec(work);
    result_destroy(&missing);

    /* 2. Stub llc variants */
    char real_llc[4096];
    find_real_llc(real_llc, sizeof(real_llc));

    const char *orig_path = getenv("PATH");
    CmStrBuf stub_path;
    cm_sb_init(&stub_path);
    assert(cm_sb_appendf(&stub_path, "%s:%s", work, orig_path ? orig_path : "/usr/bin:/bin"));

    char stub_file[4096];
    snprintf(stub_file, sizeof(stub_file), "%s/llc", work);

    struct {
        const char *body;
        const char *f1;
        const char *f2;
        const char *f3;
    } cases[] = {
        {"#!/bin/sh\nprintf 'backend sentinel\\n' >&2\nexit 7\n",
         "exit 7", "backend sentinel", NULL},
        {"#!/bin/sh\nexit 0\n",
         "exit 0", "cannot read generated assembly", NULL},
        {"#!/bin/sh\n: > \"$6\"\n",
         "exit 0", "invalid assembly output", NULL},
        {"#!/bin/sh\nprintf 'junk\\n' > \"$6\"\n",
         "exit 0", "invalid assembly output", NULL},
        {"#!/bin/sh\nprintf 'main:\\nret\\n' > \"$6\"\n",
         "exit 0", "exporting main", NULL},
        {"#!/bin/sh\nprintf '.globl main\\nret\\n' > \"$6\"\n",
         "exit 0", "exporting main", NULL},
        {"#!/bin/sh\nprintf '.globl main\\nmain:\\n.invalid_directive\\n' > \"$6\"\n",
         "as --64", "exit 1", "invalid_directive"},
        {"#!/bin/sh\nprintf 'not valid LLVM\\n' > \"$4\"\nexec \"$REAL_LLC\" \"$@\"\n",
         "llc -O0", "exit 1", "expected top-level entity"}
    };

    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); i++) {
        write_bytes(stub_file, cases[i].body, strlen(cases[i].body), 0755);
        TestRunResult r;
        run_cminorcc(work, cm_sb_cstr(&stub_path), real_llc, &r,
                     "test.cm", "-o", "out.s", NULL, NULL);
        assert(r.exit_code == 1);
        assert(r.out.len == 0u);
        assert(strstr(cm_sb_cstr(&r.err), "[BACKEND_ERROR]") != NULL);
        if (cases[i].f1) assert(strstr(cm_sb_cstr(&r.err), cases[i].f1) != NULL);
        if (cases[i].f2) assert(strstr(cm_sb_cstr(&r.err), cases[i].f2) != NULL);
        if (cases[i].f3) assert(strstr(cm_sb_cstr(&r.err), cases[i].f3) != NULL);
        assert_file_bytes(out_s, SENTINEL, sizeof(SENTINEL));
        assert_no_temp_dirs_rec(work);
        result_destroy(&r);
    }

    cm_sb_destroy(&stub_path);
    remove_tree(work);
}

static void test_source_and_output_errors_preserve_destination(void) {
    char work[512];
    make_workdir(work, sizeof(work));

    char out_s[4096];
    snprintf(out_s, sizeof(out_s), "%s/out.s", work);
    write_bytes(out_s, SENTINEL, sizeof(SENTINEL), 0644);

    struct {
        const char *name;
        const char *src;
        const char *category;
    } bad_sources[] = {
        {"lex.cm", "#include <x>\n", "[UNSUPPORTED_PREPROCESSING_DIRECTIVE]"},
        {"syntax.cm", "int main(void){return +;}", "[SYNTAX_ERROR]"},
        {"semantic.cm", "int main(void){return missing;}", "[NAME_ERROR]"},
        {"missing.cm", NULL, "[IO_ERROR]"}
    };

    for (size_t i = 0u; i < sizeof(bad_sources) / sizeof(bad_sources[0]); i++) {
        if (bad_sources[i].src != NULL) {
            char p[4096];
            snprintf(p, sizeof(p), "%s/%s", work, bad_sources[i].name);
            write_str(p, bad_sources[i].src);
        }
        TestRunResult r;
        run_cminorcc(work, NULL, NULL, &r, bad_sources[i].name, "-o", "out.s", NULL, NULL);
        assert(r.exit_code == 1);
        assert(r.out.len == 0u);
        assert(strstr(cm_sb_cstr(&r.err), bad_sources[i].category) != NULL);
        assert_file_bytes(out_s, SENTINEL, sizeof(SENTINEL));
        assert_no_temp_dirs_rec(work);
        result_destroy(&r);
    }

    /* Directory as destination */
    char dir_s[4096];
    snprintf(dir_s, sizeof(dir_s), "%s/directory.s", work);
    assert(mkdir(dir_s, 0755) == 0);
    TestRunResult rdir;
    run_cminorcc(work, NULL, NULL, &rdir, "test.cm", "-o", "directory.s", NULL, NULL);
    assert(rdir.exit_code == 1 && rdir.out.len == 0u);
    assert(strstr(cm_sb_cstr(&rdir.err), "[IO_ERROR]") != NULL);
    assert(is_dir(dir_s));
    assert_no_temp_dirs_rec(work);
    result_destroy(&rdir);

    /* Directory as destination for --emit-backend-ir -o */
    TestRunResult rdir_ll;
    run_cminorcc(work, NULL, NULL, &rdir_ll, "--emit-backend-ir", "test.cm", "-o", "directory.s", NULL);
    assert(rdir_ll.exit_code == 1 && rdir_ll.out.len == 0u);
    assert(strstr(cm_sb_cstr(&rdir_ll.err), "[IO_ERROR]") != NULL);
    assert(is_dir(dir_s));
    assert_no_temp_dirs_rec(work);
    result_destroy(&rdir_ll);

    /* Missing output parent directory */
    TestRunResult rabs;
    run_cminorcc(work, NULL, NULL, &rabs, "test.cm", "-o", "absent/out.s", NULL, NULL);
    assert(rabs.exit_code == 1 && rabs.out.len == 0u);
    assert(strstr(cm_sb_cstr(&rabs.err), "[IO_ERROR]") != NULL);
    char absent_dir[4096];
    snprintf(absent_dir, sizeof(absent_dir), "%s/absent", work);
    assert(!file_exists(absent_dir));
    result_destroy(&rabs);

    /* Unwritable output directory */
    if (geteuid() != 0) {
        char locked[4096], locked_out[4096];
        snprintf(locked, sizeof(locked), "%s/locked", work);
        snprintf(locked_out, sizeof(locked_out), "%s/locked/out.s", work);
        assert(mkdir(locked, 0700) == 0);
        write_bytes(locked_out, SENTINEL, sizeof(SENTINEL), 0644);
        assert(chmod(locked, 0500) == 0);

        TestRunResult rlock;
        run_cminorcc(work, NULL, NULL, &rlock, "test.cm", "-o", "locked/out.s", NULL, NULL);
        assert(rlock.exit_code == 1 && rlock.out.len == 0u);
        assert(strstr(cm_sb_cstr(&rlock.err), "[IO_ERROR]") != NULL);
        assert(strstr(cm_sb_cstr(&rlock.err), "Permission denied") != NULL);
        assert_file_bytes(locked_out, SENTINEL, sizeof(SENTINEL));
        assert_no_temp_dirs_rec(work);
        result_destroy(&rlock);

        chmod(locked, 0700);
    }

    remove_tree(work);
}

static void test_command_misuse_and_unusual_filenames(void) {
    char work[512];
    make_workdir(work, sizeof(work));

    char sym_path[4096];
    snprintf(sym_path, sizeof(sym_path), "%s/link.cm", work);
    assert(symlink("test.cm", sym_path) == 0);

    const char *bad_cmds[][5] = {
        {NULL, NULL, NULL, NULL, NULL},
        {"--unknown-flag", "test.cm", NULL, NULL, NULL},
        {"-x", "test.cm", NULL, NULL, NULL},
        {"bad.txt", NULL, NULL, NULL, NULL},
        {".cm", NULL, NULL, NULL, NULL},
        {"--backend=qbe", "test.cm", NULL, NULL, NULL},
        {"--backend", "qbe", "test.cm", NULL, NULL},
        {"--backend", NULL, NULL, NULL, NULL},
        {"-o", NULL, NULL, NULL, NULL},
        {"--check", "--dump-tokens", "test.cm", NULL, NULL},
        {"--help", "--version", NULL, NULL, NULL},
        {"--capabilities", "test.cm", NULL, NULL, NULL},
        {"--version", "-o", "out.s", NULL, NULL},
        {"--help", "--backend=llvm", NULL, NULL, NULL},
        {"--dump-ast", "test.cm", "-o", "out.s", NULL},
        {"--check", "test.cm", "-o", "out.s", NULL},
        {"test.cm", "again.cm", NULL, NULL, NULL},
        {"test.cm", "-o", "test.cm", NULL, NULL},
        {"./test.cm", "-o", "test.cm", NULL, NULL},
        {"link.cm", "-o", "test.cm", NULL, NULL},
        {"missing.cm", "-o", "./missing.cm", NULL, NULL}
    };

    for (size_t i = 0u; i < sizeof(bad_cmds) / sizeof(bad_cmds[0]); i++) {
        TestRunResult r;
        run_cminorcc(work, NULL, NULL, &r,
                     bad_cmds[i][0], bad_cmds[i][1], bad_cmds[i][2], bad_cmds[i][3], bad_cmds[i][4]);
        assert(r.exit_code == 2);
        assert(r.out.len == 0u);
        assert(strstr(cm_sb_cstr(&r.err), "[COMMAND_ERROR]") != NULL);
        result_destroy(&r);
    }

    /* Shell metacharacters and spaces in filename */
    const char *tricky = "with spaces; touch injected $(touch injected).c";
    char tricky_path[4096], tricky_asm[4096], injected_path[4096];
    snprintf(tricky_path, sizeof(tricky_path), "%s/%s", work, tricky);
    snprintf(tricky_asm, sizeof(tricky_asm), "%s/with spaces; touch injected $(touch injected).s", work);
    snprintf(injected_path, sizeof(injected_path), "%s/injected", work);

    write_str(tricky_path, SOURCE_OK);
    TestRunResult rtricky;
    run_cminorcc(work, NULL, NULL, &rtricky, tricky, NULL, NULL, NULL, NULL);
    assert(rtricky.exit_code == 0 && rtricky.out.len == 0u && rtricky.err.len == 0u);
    assert(is_reg_file(tricky_asm));
    assert(!file_exists(injected_path));
    assert_no_temp_dirs_rec(work);
    result_destroy(&rtricky);

    /* Leading dash filename passed after '--' */
    char dash_src[4096], dash_asm[4096];
    snprintf(dash_src, sizeof(dash_src), "%s/-dash.cm", work);
    snprintf(dash_asm, sizeof(dash_asm), "%s/-dash.s", work);
    write_str(dash_src, SOURCE_OK);
    TestRunResult rdash;
    run_cminorcc(work, NULL, NULL, &rdash, "--", "-dash.cm", NULL, NULL, NULL);
    assert(rdash.exit_code == 0 && rdash.out.len == 0u && rdash.err.len == 0u);
    assert(is_reg_file(dash_asm));
    assert_no_temp_dirs_rec(work);
    result_destroy(&rdash);

    remove_tree(work);
}

static void test_oversize_and_nonregular_inputs(void) {
    char work[512];
    make_workdir(work, sizeof(work));

    /* Oversize source (> CM_MAX_SOURCE_BYTES) */
    char large_path[4096];
    snprintf(large_path, sizeof(large_path), "%s/large.cm", work);
    size_t big_len = (size_t)CM_MAX_SOURCE_BYTES + 1u;
    char *spaces = malloc(big_len);
    assert(spaces != NULL);
    memset(spaces, ' ', big_len);
    write_bytes(large_path, spaces, big_len, 0644);
    free(spaces);

    TestRunResult rbig;
    run_cminorcc(work, NULL, NULL, &rbig, "--check", "large.cm", NULL, NULL, NULL);
    assert(rbig.exit_code == 1 && rbig.out.len == 0u);
    assert(strstr(cm_sb_cstr(&rbig.err), "large.cm:1:1: error [LIMIT_ERROR]") != NULL);
    result_destroy(&rbig);

    /* FIFO nonblocking rejection */
    char pipe_cm[4096], pipe_s[4096];
    snprintf(pipe_cm, sizeof(pipe_cm), "%s/pipe.cm", work);
    snprintf(pipe_s, sizeof(pipe_s), "%s/pipe.s", work);
    assert(mkfifo(pipe_cm, 0644) == 0);
    write_bytes(pipe_s, SENTINEL, sizeof(SENTINEL), 0644);

    TestRunResult rfifo;
    run_cminorcc(work, NULL, NULL, &rfifo, "pipe.cm", NULL, NULL, NULL, NULL);
    assert(rfifo.exit_code == 1 && rfifo.out.len == 0u);
    assert(strstr(cm_sb_cstr(&rfifo.err),
                  "pipe.cm: error [IO_ERROR]: source must be a regular file") != NULL);
    assert_file_bytes(pipe_s, SENTINEL, sizeof(SENTINEL));
    assert_no_temp_dirs_rec(work);
    result_destroy(&rfifo);

    remove_tree(work);
}

static void compile_and_exec_native(const char *work,
                                    const char *tag,
                                    const char *source_path,
                                    int expected_exit) {
    char asm_path[4096], obj_path[4096], exe_path[4096];
    snprintf(asm_path, sizeof(asm_path), "%s/%s.s", work, tag);
    snprintf(obj_path, sizeof(obj_path), "%s/%s.o", work, tag);
    snprintf(exe_path, sizeof(exe_path), "%s/%s.out", work, tag);

    TestRunResult cc;
    run_cminorcc(work, NULL, NULL, &cc, source_path, "-o", asm_path, NULL, NULL);
    assert(cc.exit_code == 0 && cc.out.len == 0u && cc.err.len == 0u);
    result_destroy(&cc);

    char gcc_cmd[] = "gcc";
    char flag_c[] = "-c";
    char flag_o[] = "-o";
    char *as_argv[] = {gcc_cmd, flag_c, asm_path, flag_o, obj_path, NULL};
    TestRunResult r_obj;
    run_cmd(work, as_argv, NULL, NULL, &r_obj);
    assert(r_obj.exit_code == 0);
    result_destroy(&r_obj);

    char flag_nopie[] = "-no-pie";
    char *ld_argv[] = {gcc_cmd, flag_nopie, obj_path, flag_o, exe_path, NULL};
    TestRunResult r_exe;
    run_cmd(work, ld_argv, NULL, NULL, &r_exe);
    assert(r_exe.exit_code == 0);
    result_destroy(&r_exe);

    char *run_argv[] = {exe_path, NULL};
    TestRunResult r_run;
    run_cmd(work, run_argv, NULL, NULL, &r_run);
    assert(r_run.exit_code == expected_exit);
    result_destroy(&r_run);
}

static void test_examples_and_appendix_b_native(void) {
    char work[512];
    make_workdir(work, sizeof(work));

    /* C/examples positive programs */
    const char *pos_examples[] = {"arithmetic.cm", "frontend.cm", "shadowing.cm", "showcase.cm"};
    for (size_t i = 0u; i < sizeof(pos_examples) / sizeof(pos_examples[0]); i++) {
        char path[4608];
        snprintf(path, sizeof(path), "%s/%s", g_examples_dir, pos_examples[i]);
        compile_and_exec_native(work, pos_examples[i], path, 0);
    }

    /* C/examples negative programs */
    char inv_dir[4608], inv_fwd[4608];
    snprintf(inv_dir, sizeof(inv_dir), "%s/invalid-directive.cm", g_examples_dir);
    snprintf(inv_fwd, sizeof(inv_fwd), "%s/invalid-forward-call.cm", g_examples_dir);

    TestRunResult r1, r2;
    run_cminorcc(work, NULL, NULL, &r1, "--check", inv_dir, NULL, NULL, NULL);
    assert(r1.exit_code == 1 && r1.out.len == 0u);
    assert(strstr(cm_sb_cstr(&r1.err), "[UNSUPPORTED_PREPROCESSING_DIRECTIVE]") != NULL);
    result_destroy(&r1);

    run_cminorcc(work, NULL, NULL, &r2, "--check", inv_fwd, NULL, NULL, NULL);
    assert(r2.exit_code == 1 && r2.out.len == 0u);
    assert(strstr(cm_sb_cstr(&r2.err), "[NAME_ERROR]") != NULL);
    result_destroy(&r2);

    /* Appendix B.1 - B.4 positive programs */
    const char *b1 =
        "int main(void) {\n"
        "    // A directive-looking #include is just a comment.\n"
        "    int a = 10; /* a non-nested block comment */\n"
        "    int/**/b = 2;\n"
        "    int total = a + b * 3;\n"
        "    if (total != 16) return 1;\n"
        "    return 0;\n"
        "}\n";
    const char *b2 =
        "int fact(int n);\n"
        "int main(void) {\n"
        "    if (fact(5) != 120) return 1;\n"
        "    return 0;\n"
        "}\n"
        "int fact(int n) {\n"
        "    if (n <= 1) return 1;\n"
        "    return n * fact(n - 1);\n"
        "}\n";
    const char *b3 =
        "int main(void) {\n"
        "    int sum = 0;\n"
        "    int touched = 0;\n"
        "    for (int i = 1; i <= 5; i = i + 1) {\n"
        "        if (i == 3) continue;\n"
        "        { int sum = 9; sum = sum + 1; }\n"
        "        sum = sum + i;\n"
        "    }\n"
        "    if (0 && (touched = 1)) return 1;\n"
        "    if (1 || (touched = 2)) { ; }\n"
        "    if (sum != 12) return 1;\n"
        "    if (touched != 0) return 1;\n"
        "    return 0;\n"
        "}\n";
    const char *b4 =
        "void noop(void) { return; }\n"
        "int add(int a, int b) { return a + b; }\n"
        "int main(void) {\n"
        "    noop();\n"
        "    if (add(19, 23) != 42) return 1;\n"
        "    return 0;\n"
        "}\n";

    const char *b_sources[] = {b1, b2, b3, b4};
    const char *b_tags[] = {"appendix_b1", "appendix_b2", "appendix_b3", "appendix_b4"};
    for (size_t i = 0u; i < 4u; i++) {
        char p[4096];
        snprintf(p, sizeof(p), "%s/%s.cm", work, b_tags[i]);
        write_str(p, b_sources[i]);
        compile_and_exec_native(work, b_tags[i], p, 0);
    }

    assert_no_temp_dirs_rec(work);
    remove_tree(work);
}

static void test_no_python_dependency(void) {
    char ldd_cmd[] = "ldd";
    char *argv[] = {ldd_cmd, g_cminorcc_path, NULL};
    TestRunResult r;
    run_cmd(NULL, argv, NULL, NULL, &r);
    assert(r.exit_code == 0);
    assert(strstr(cm_sb_cstr(&r.out), "libpython") == NULL);
    assert(strstr(cm_sb_cstr(&r.out), "python") == NULL);
    result_destroy(&r);
}

static void test_write_text_atomic_unit(void) {
    char work[512];
    make_workdir(work, sizeof(work));

    char out_ll[4096];
    snprintf(out_ll, sizeof(out_ll), "%s/atomic.ll", work);

    CmDiagList diags;
    cm_diags_init(&diags);
    const char *payload = "target triple = \"x86_64-pc-linux-gnu\"\n";
    assert(cm_write_text_atomic(payload, strlen(payload), out_ll, &diags) == CM_OK);
    assert(cm_diags_count(&diags) == 0u);
    assert_file_bytes(out_ll, payload, strlen(payload));
    assert_no_temp_dirs_rec(work);
    cm_diags_destroy(&diags);

    remove_tree(work);
}

static void resolve_paths(const char *argv0) {
    const char *env_bin = getenv("CM_CMINORCC_BIN");
    if (env_bin && env_bin[0] != '\0') {
        char *rp = realpath(env_bin, NULL);
        assert(rp != NULL);
        snprintf(g_cminorcc_path, sizeof(g_cminorcc_path), "%s", rp);
        free(rp);
    } else {
        const char *slash = strrchr(argv0, '/');
        char candidate[4096];
        if (slash) {
            snprintf(candidate, sizeof(candidate), "%.*s/cminorcc",
                     (int)(slash - argv0), argv0);
        } else {
            snprintf(candidate, sizeof(candidate), "./cminorcc");
        }
        char *rp = realpath(candidate, NULL);
        assert(rp != NULL);
        snprintf(g_cminorcc_path, sizeof(g_cminorcc_path), "%s", rp);
        free(rp);
    }

    const char *env_ex = getenv("CM_EXAMPLES_DIR");
    if (env_ex && env_ex[0] != '\0') {
        char *rp = realpath(env_ex, NULL);
        assert(rp != NULL);
        snprintf(g_examples_dir, sizeof(g_examples_dir), "%s", rp);
        free(rp);
    } else if (is_dir("examples")) {
        char *rp = realpath("examples", NULL);
        assert(rp != NULL);
        snprintf(g_examples_dir, sizeof(g_examples_dir), "%s", rp);
        free(rp);
    } else {
        char *rp = realpath("C/examples", NULL);
        assert(rp != NULL);
        snprintf(g_examples_dir, sizeof(g_examples_dir), "%s", rp);
        free(rp);
    }
}

int main(int argc, char **argv) {
    assert(argc >= 1);
    resolve_paths(argv[0]);

    test_public_cli_actions_and_determinism();
    test_nonbackend_actions_when_llc_missing();
    test_backend_failures_preserve_destination();
    test_source_and_output_errors_preserve_destination();
    test_command_misuse_and_unusual_filenames();
    test_oversize_and_nonregular_inputs();
    test_examples_and_appendix_b_native();
    test_no_python_dependency();
    test_write_text_atomic_unit();

    puts("cli tests: ALL PASSED");
    return 0;
}
