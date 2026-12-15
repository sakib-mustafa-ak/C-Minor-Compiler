#include "toolchain.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static bool cm_is_shell_safe_char(char c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
        return true;
    }
    return c == '_' || c == '@' || c == '%' || c == '+' || c == '=' ||
           c == ':' || c == ',' || c == '.' || c == '/' || c == '-';
}

static bool cm_format_command(CmStrBuf *out, char *const argv[]) {
    for (size_t i = 0u; argv[i] != NULL; i++) {
        if (i > 0u && !cm_sb_append_char(out, ' ')) {
            return false;
        }
        const char *arg = argv[i];
        bool needs_quote = (arg[0] == '\0');
        for (size_t j = 0u; !needs_quote && arg[j] != '\0'; j++) {
            if (!cm_is_shell_safe_char(arg[j])) {
                needs_quote = true;
            }
        }
        if (!needs_quote) {
            if (!cm_sb_append(out, arg)) {
                return false;
            }
        } else {
            if (!cm_sb_append_char(out, '\'')) {
                return false;
            }
            for (size_t j = 0u; arg[j] != '\0'; j++) {
                if (arg[j] == '\'') {
                    if (!cm_sb_append(out, "'\"'\"'")) {
                        return false;
                    }
                } else if (!cm_sb_append_char(out, arg[j])) {
                    return false;
                }
            }
            if (!cm_sb_append_char(out, '\'')) {
                return false;
            }
        }
    }
    return true;
}

static bool cm_is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static CmResult cm_report_backend_error(CmDiagList *diags,
                                        char *const argv[],
                                        bool has_status,
                                        int status,
                                        const char *message,
                                        const CmStrBuf *stderr_buf) {
    CmStrBuf detail;
    cm_sb_init(&detail);

    if (!cm_format_command(&detail, argv)) {
        cm_sb_destroy(&detail);
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, NULL, "available memory exhausted");
        return CM_ERR_OOM;
    }

    bool ok = false;
    if (has_status) {
        ok = cm_sb_appendf(&detail, " (exit %d): %s", status, message);
    } else {
        ok = cm_sb_appendf(&detail, " (status unavailable): %s", message);
    }
    if (!ok) {
        cm_sb_destroy(&detail);
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, NULL, "available memory exhausted");
        return CM_ERR_OOM;
    }

    if (stderr_buf && stderr_buf->len > 0u) {
        bool has_non_ws = false;
        size_t trimmed_len = stderr_buf->len;
        while (trimmed_len > 0u && cm_is_ws(stderr_buf->data[trimmed_len - 1u])) {
            trimmed_len--;
        }
        for (size_t i = 0u; i < trimmed_len; i++) {
            if (!cm_is_ws(stderr_buf->data[i])) {
                has_non_ws = true;
                break;
            }
        }
        if (has_non_ws) {
            if (!cm_sb_append_char(&detail, '\n') ||
                !cm_sb_append_n(&detail, stderr_buf->data, trimmed_len)) {
                cm_sb_destroy(&detail);
                cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, NULL, "available memory exhausted");
                return CM_ERR_OOM;
            }
        }
    }

    if (!cm_diags_add_simple(diags, CM_DIAG_BACKEND_ERROR, NULL, cm_sb_cstr(&detail))) {
        cm_sb_destroy(&detail);
        return CM_ERR_OOM;
    }
    cm_sb_destroy(&detail);
    return CM_ERR_BACKEND;
}

static CmResult cm_report_io_error(CmDiagList *diags, const char *path, int errnum) {
    if (!cm_diags_add_simple(diags, CM_DIAG_IO_ERROR, path, strerror(errnum))) {
        return CM_ERR_OOM;
    }
    return CM_ERR_IO;
}

static bool cm_set_cloexec(int fd) {
    int flags = fcntl(fd, F_GETFD);
    if (flags < 0) {
        return false;
    }
    return fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0;
}

static bool cm_set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0) {
        return false;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

static int cm_move_above_stdio(int fd, bool cloexec) {
    if (fd > STDERR_FILENO) {
        return fd;
    }
    int moved = fcntl(fd, cloexec ? F_DUPFD_CLOEXEC : F_DUPFD, STDERR_FILENO + 1);
    if (moved >= 0) {
        close(fd);
        return moved;
    }
    return fd;
}

static bool cm_drain_fd(int fd, CmStrBuf *buf, bool *eof_out) {
    char tmp[4096];
    *eof_out = false;
    for (;;) {
        ssize_t n = read(fd, tmp, sizeof(tmp));
        if (n > 0) {
            if (buf && !cm_sb_append_n(buf, tmp, (size_t)n)) {
                return false;
            }
        } else if (n == 0) {
            *eof_out = true;
            return true;
        } else if (errno == EINTR) {
            continue;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return true;
        } else {
            *eof_out = true;
            return true;
        }
    }
}

static int cm_remaining_ms(const struct timespec *deadline) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 1000;
    }
    int64_t sec_diff = (int64_t)deadline->tv_sec - (int64_t)now.tv_sec;
    int64_t nsec_diff = (int64_t)deadline->tv_nsec - (int64_t)now.tv_nsec;
    int64_t total_ms = sec_diff * 1000 + nsec_diff / 1000000;
    if (sec_diff > 0 && nsec_diff % 1000000 > 0 && total_ms == 0) {
        total_ms = 1;
    }
    if (total_ms <= 0) {
        return 0;
    }
    if (total_ms > (int64_t)INT_MAX) {
        return INT_MAX;
    }
    return (int)total_ms;
}

static void cm_close_if_open(int *fd) {
    if (fd && *fd >= 0) {
        close(*fd);
        *fd = -1;
    }
}

static CmResult cm_run_tool(char *const argv[],
                            CmStrBuf *stdout_out,
                            CmStrBuf *stderr_out,
                            int *exit_code_out,
                            CmDiagList *diags) {
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    int exec_pipe[2] = {-1, -1};

    if (exit_code_out) {
        *exit_code_out = -1;
    }

    if (pipe(out_pipe) != 0 || pipe(err_pipe) != 0 || pipe(exec_pipe) != 0) {
        int saved = errno;
        cm_close_if_open(&out_pipe[0]);
        cm_close_if_open(&out_pipe[1]);
        cm_close_if_open(&err_pipe[0]);
        cm_close_if_open(&err_pipe[1]);
        cm_close_if_open(&exec_pipe[0]);
        cm_close_if_open(&exec_pipe[1]);
        return cm_report_backend_error(diags, argv, false, 0, strerror(saved), stderr_out);
    }

    (void)cm_set_cloexec(out_pipe[0]);
    (void)cm_set_cloexec(err_pipe[0]);
    (void)cm_set_cloexec(exec_pipe[0]);
    (void)cm_set_cloexec(exec_pipe[1]);

    pid_t pid = fork();
    if (pid < 0) {
        int saved = errno;
        cm_close_if_open(&out_pipe[0]);
        cm_close_if_open(&out_pipe[1]);
        cm_close_if_open(&err_pipe[0]);
        cm_close_if_open(&err_pipe[1]);
        cm_close_if_open(&exec_pipe[0]);
        cm_close_if_open(&exec_pipe[1]);
        return cm_report_backend_error(diags, argv, false, 0, strerror(saved), stderr_out);
    }

    if (pid == 0) {
        close(out_pipe[0]);
        close(err_pipe[0]);
        close(exec_pipe[0]);

        exec_pipe[1] = cm_move_above_stdio(exec_pipe[1], true);
        out_pipe[1] = cm_move_above_stdio(out_pipe[1], false);
        err_pipe[1] = cm_move_above_stdio(err_pipe[1], false);

        while (dup2(out_pipe[1], STDOUT_FILENO) < 0 && errno == EINTR) {
        }
        while (dup2(err_pipe[1], STDERR_FILENO) < 0 && errno == EINTR) {
        }
        if (out_pipe[1] > STDERR_FILENO) {
            close(out_pipe[1]);
        }
        if (err_pipe[1] > STDERR_FILENO) {
            close(err_pipe[1]);
        }

        execvp(argv[0], argv);
        int err = errno;
        ssize_t written = write(exec_pipe[1], &err, sizeof(err));
        (void)written;
        _exit(127);
    }

    cm_close_if_open(&out_pipe[1]);
    cm_close_if_open(&err_pipe[1]);
    cm_close_if_open(&exec_pipe[1]);

    (void)cm_set_nonblock(out_pipe[0]);
    (void)cm_set_nonblock(err_pipe[0]);

    struct timespec deadline;
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) != 0) {
        deadline.tv_sec = 0;
        deadline.tv_nsec = 0;
    }
    deadline.tv_sec += CM_TOOL_TIMEOUT_SEC;

    bool timed_out = false;
    bool oom = false;

    while (out_pipe[0] >= 0 || err_pipe[0] >= 0) {
        int timeout_ms = cm_remaining_ms(&deadline);
        if (timeout_ms <= 0) {
            timed_out = true;
            break;
        }

        struct pollfd pfds[2];
        nfds_t nfds = 0u;
        int idx_out = -1;
        int idx_err = -1;

        if (out_pipe[0] >= 0) {
            idx_out = (int)nfds;
            pfds[nfds].fd = out_pipe[0];
            pfds[nfds].events = POLLIN;
            pfds[nfds].revents = 0;
            nfds++;
        }
        if (err_pipe[0] >= 0) {
            idx_err = (int)nfds;
            pfds[nfds].fd = err_pipe[0];
            pfds[nfds].events = POLLIN;
            pfds[nfds].revents = 0;
            nfds++;
        }

        int prc = poll(pfds, nfds, timeout_ms);
        if (prc < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (prc == 0) {
            timed_out = true;
            break;
        }

        if (idx_out >= 0 && (pfds[idx_out].revents & (POLLIN | POLLHUP | POLLERR))) {
            bool eof = false;
            if (!cm_drain_fd(out_pipe[0], stdout_out, &eof)) {
                oom = true;
                break;
            }
            if (eof) {
                cm_close_if_open(&out_pipe[0]);
            }
        }
        if (idx_err >= 0 && (pfds[idx_err].revents & (POLLIN | POLLHUP | POLLERR))) {
            bool eof = false;
            if (!cm_drain_fd(err_pipe[0], stderr_out, &eof)) {
                oom = true;
                break;
            }
            if (eof) {
                cm_close_if_open(&err_pipe[0]);
            }
        }
    }

    if (timed_out || oom) {
        (void)kill(pid, SIGKILL);
    }

    cm_close_if_open(&out_pipe[0]);
    cm_close_if_open(&err_pipe[0]);

    int child_errno = 0;
    size_t exec_bytes = 0u;
    while (exec_bytes < sizeof(child_errno)) {
        ssize_t n = read(exec_pipe[0], ((char *)&child_errno) + exec_bytes,
                         sizeof(child_errno) - exec_bytes);
        if (n > 0) {
            exec_bytes += (size_t)n;
        } else if (n == 0) {
            break;
        } else if (errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    cm_close_if_open(&exec_pipe[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }

    if (oom) {
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, NULL, "available memory exhausted");
        return CM_ERR_OOM;
    }

    if (timed_out) {
        char msg[64];
        snprintf(msg, sizeof(msg), "timed out after %d seconds", CM_TOOL_TIMEOUT_SEC);
        return cm_report_backend_error(diags, argv, false, 0, msg, stderr_out);
    }

    if (exec_bytes == sizeof(child_errno)) {
        return cm_report_backend_error(diags, argv, false, 0, strerror(child_errno), stderr_out);
    }

    if (WIFEXITED(status)) {
        int code = WEXITSTATUS(status);
        if (exit_code_out) {
            *exit_code_out = code;
        }
        if (code != 0) {
            return cm_report_backend_error(diags, argv, true, code, "tool failed", stderr_out);
        }
        return CM_OK;
    }

    if (WIFSIGNALED(status)) {
        char msg[64];
        snprintf(msg, sizeof(msg), "terminated by signal %d", WTERMSIG(status));
        return cm_report_backend_error(diags, argv, false, 0, msg, stderr_out);
    }

    return cm_report_backend_error(diags, argv, false, 0, "tool terminated abnormally", stderr_out);
}

static bool cm_write_all_fd(int fd, const char *data, size_t len, int *err_out) {
    size_t written = 0u;
    while (written < len) {
        ssize_t n = write(fd, data + written, len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            *err_out = errno;
            return false;
        }
        written += (size_t)n;
    }
    return true;
}

static CmResult cm_write_file_exact(const char *path,
                                    const char *data,
                                    size_t len,
                                    CmDiagList *diags) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        return cm_report_io_error(diags, path, errno);
    }

    int err = 0;
    if (len > 0u && !cm_write_all_fd(fd, data, len, &err)) {
        close(fd);
        return cm_report_io_error(diags, path, err);
    }

    if (close(fd) != 0) {
        return cm_report_io_error(diags, path, errno);
    }
    return CM_OK;
}

static bool cm_build_temp_dir(const char *dest_path, CmStrBuf *temp_dir_out, CmDiagList *diags) {
    cm_sb_init(temp_dir_out);

    const char *last_slash = strrchr(dest_path, '/');
    if (!last_slash) {
        if (!cm_sb_append(temp_dir_out, ".cminorcc-XXXXXX")) {
            goto oom;
        }
    } else {
        const char *end = last_slash;
        while (end > dest_path && end[-1] == '/') {
            end--;
        }
        if (end == dest_path) {
            if (!cm_sb_append(temp_dir_out, "/.cminorcc-XXXXXX")) {
                goto oom;
            }
        } else {
            if (dest_path[0] == '-' && !cm_sb_append(temp_dir_out, "./")) {
                goto oom;
            }
            if (!cm_sb_append_n(temp_dir_out, dest_path, (size_t)(end - dest_path)) ||
                !cm_sb_append(temp_dir_out, "/.cminorcc-XXXXXX")) {
                goto oom;
            }
        }
    }

    if (mkdtemp(temp_dir_out->data) == NULL) {
        int saved = errno;
        cm_sb_destroy(temp_dir_out);
        cm_diags_add_simple(diags, CM_DIAG_IO_ERROR, dest_path, strerror(saved));
        return false;
    }
    return true;

oom:
    cm_sb_destroy(temp_dir_out);
    cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, dest_path, "available memory exhausted");
    return false;
}

static void cm_cleanup_temp_dir(const char *temp_dir) {
    if (!temp_dir || temp_dir[0] == '\0') {
        return;
    }
    DIR *dir = opendir(temp_dir);
    if (dir) {
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
                continue;
            }
            CmStrBuf child;
            cm_sb_init(&child);
            if (cm_sb_appendf(&child, "%s/%s", temp_dir, ent->d_name)) {
                (void)unlink(cm_sb_cstr(&child));
            }
            cm_sb_destroy(&child);
        }
        closedir(dir);
    }
    (void)rmdir(temp_dir);
}

static bool cm_line_matches_main_label(const char *line, size_t len) {
    if (len < 5u || memcmp(line, "main:", 5u) != 0) {
        return false;
    }
    size_t i = 5u;
    while (i < len && (line[i] == ' ' || line[i] == '\t')) {
        i++;
    }
    return i == len || line[i] == '#';
}

static bool cm_line_matches_main_export(const char *line, size_t len) {
    size_t i = 0u;
    while (i < len && (line[i] == ' ' || line[i] == '\t')) {
        i++;
    }
    if (len - i < 6u || memcmp(line + i, ".globl", 6u) != 0) {
        return false;
    }
    i += 6u;
    size_t ws_start = i;
    while (i < len && (line[i] == ' ' || line[i] == '\t')) {
        i++;
    }
    if (i == ws_start) {
        return false;
    }
    if (len - i < 4u || memcmp(line + i, "main", 4u) != 0) {
        return false;
    }
    i += 4u;
    while (i < len && (line[i] == ' ' || line[i] == '\t')) {
        i++;
    }
    return i == len || line[i] == '#';
}

static bool cm_validate_assembly_contents(const char *bytes, size_t len) {
    bool has_main_label = false;
    bool has_main_export = false;

    size_t pos = 0u;
    while (pos < len) {
        size_t line_start = pos;
        while (pos < len && bytes[pos] != '\n') {
            pos++;
        }
        size_t line_len = pos - line_start;
        if (cm_line_matches_main_label(bytes + line_start, line_len)) {
            has_main_label = true;
        }
        if (cm_line_matches_main_export(bytes + line_start, line_len)) {
            has_main_export = true;
        }
        if (has_main_label && has_main_export) {
            return true;
        }
        if (pos < len && bytes[pos] == '\n') {
            pos++;
        }
    }
    return has_main_label && has_main_export;
}

static CmResult cm_read_and_validate_assembly(const char *asm_path,
                                              char *const llc_argv[],
                                              int llc_exit_code,
                                              const CmStrBuf *llc_stderr,
                                              CmDiagList *diags) {
    struct stat st;
    if (lstat(asm_path, &st) != 0) {
        char msg[256];
        snprintf(msg, sizeof(msg), "cannot read generated assembly: %s", strerror(errno));
        return cm_report_backend_error(diags, llc_argv, true, llc_exit_code, msg, llc_stderr);
    }

    if (!S_ISREG(st.st_mode)) {
        return cm_report_backend_error(
            diags, llc_argv, true, llc_exit_code,
            "invalid assembly output: expected a regular file exporting main",
            llc_stderr);
    }

    int fd = open(asm_path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        char msg[256];
        snprintf(msg, sizeof(msg), "cannot read generated assembly: %s", strerror(errno));
        return cm_report_backend_error(diags, llc_argv, true, llc_exit_code, msg, llc_stderr);
    }

    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        int saved = errno;
        close(fd);
        char msg[256];
        snprintf(msg, sizeof(msg), "cannot read generated assembly: %s", strerror(saved));
        return cm_report_backend_error(diags, llc_argv, true, llc_exit_code, msg, llc_stderr);
    }

    CmStrBuf asm_buf;
    cm_sb_init(&asm_buf);
    char tmp[4096];
    for (;;) {
        ssize_t n = read(fd, tmp, sizeof(tmp));
        if (n > 0) {
            if (!cm_sb_append_n(&asm_buf, tmp, (size_t)n)) {
                close(fd);
                cm_sb_destroy(&asm_buf);
                cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, NULL, "available memory exhausted");
                return CM_ERR_OOM;
            }
        } else if (n == 0) {
            break;
        } else if (errno == EINTR) {
            continue;
        } else {
            int saved = errno;
            close(fd);
            cm_sb_destroy(&asm_buf);
            char msg[256];
            snprintf(msg, sizeof(msg), "cannot read generated assembly: %s", strerror(saved));
            return cm_report_backend_error(diags, llc_argv, true, llc_exit_code, msg, llc_stderr);
        }
    }
    close(fd);

    bool valid = cm_validate_assembly_contents(cm_sb_cstr(&asm_buf), asm_buf.len);
    cm_sb_destroy(&asm_buf);

    if (!valid) {
        return cm_report_backend_error(
            diags, llc_argv, true, llc_exit_code,
            "invalid assembly output: expected a regular file exporting main",
            llc_stderr);
    }
    return CM_OK;
}

CmResult cm_llvm_version(CmStrBuf *out, CmDiagList *diags) {
    if (!out) {
        cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, NULL, "null output buffer");
        return CM_ERR_INTERNAL;
    }

    char arg0[] = "llc";
    char arg1[] = "--version";
    char *argv[] = {arg0, arg1, NULL};

    CmStrBuf stdout_buf;
    CmStrBuf stderr_buf;
    cm_sb_init(&stdout_buf);
    cm_sb_init(&stderr_buf);

    int exit_code = -1;
    CmResult res = cm_run_tool(argv, &stdout_buf, &stderr_buf, &exit_code, diags);
    if (res != CM_OK) {
        cm_sb_destroy(&stdout_buf);
        cm_sb_destroy(&stderr_buf);
        return res;
    }

    const char *data = cm_sb_cstr(&stdout_buf);
    size_t len = stdout_buf.len;
    size_t pos = 0u;
    bool found = false;

    while (pos < len) {
        size_t line_start = pos;
        while (pos < len && data[pos] != '\n') {
            pos++;
        }
        size_t line_end = pos;
        if (pos < len && data[pos] == '\n') {
            pos++;
        }

        /* Trim leading and trailing ASCII whitespace on this line. */
        while (line_start < line_end && cm_is_ws(data[line_start])) {
            line_start++;
        }
        while (line_end > line_start && cm_is_ws(data[line_end - 1u])) {
            line_end--;
        }

        size_t line_len = line_end - line_start;
        const char needle[] = "LLVM version";
        size_t needle_len = sizeof(needle) - 1u;
        if (line_len >= needle_len) {
            for (size_t i = 0u; i <= line_len - needle_len; i++) {
                if (memcmp(data + line_start + i, needle, needle_len) == 0) {
                    if (!cm_sb_append_n(out, data + line_start, line_len)) {
                        cm_sb_destroy(&stdout_buf);
                        cm_sb_destroy(&stderr_buf);
                        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, NULL,
                                            "available memory exhausted");
                        return CM_ERR_OOM;
                    }
                    found = true;
                    break;
                }
            }
        }
        if (found) {
            break;
        }
    }

    if (!found) {
        res = cm_report_backend_error(diags, argv, true, exit_code,
                                      "LLVM version missing from tool output", &stderr_buf);
    }

    cm_sb_destroy(&stdout_buf);
    cm_sb_destroy(&stderr_buf);
    return res;
}

CmResult cm_write_text_atomic(const char *text, size_t len, const char *dest_path, CmDiagList *diags) {
    if (!dest_path || dest_path[0] == '\0') {
        cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, NULL, "null or empty destination path");
        return CM_ERR_INTERNAL;
    }
    if (len > 0u && !text) {
        cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, dest_path, "null text buffer");
        return CM_ERR_INTERNAL;
    }

    CmStrBuf temp_dir;
    if (!cm_build_temp_dir(dest_path, &temp_dir, diags)) {
        return (diags && diags->oom) ? CM_ERR_OOM : CM_ERR_IO;
    }

    CmStrBuf temp_file;
    cm_sb_init(&temp_file);
    CmResult res = CM_OK;

    if (!cm_sb_appendf(&temp_file, "%s/output.ll", cm_sb_cstr(&temp_dir))) {
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, dest_path, "available memory exhausted");
        res = CM_ERR_OOM;
        goto cleanup;
    }

    res = cm_write_file_exact(cm_sb_cstr(&temp_file), text ? text : "", len, diags);
    if (res != CM_OK) {
        goto cleanup;
    }

    if (rename(cm_sb_cstr(&temp_file), dest_path) != 0) {
        res = cm_report_io_error(diags, dest_path, errno);
        goto cleanup;
    }

cleanup:
    cm_cleanup_temp_dir(cm_sb_cstr(&temp_dir));
    cm_sb_destroy(&temp_file);
    cm_sb_destroy(&temp_dir);
    return res;
}

CmResult cm_emit_assembly(const char *backend_ir, size_t len, const char *dest_path, CmDiagList *diags) {
    if (!dest_path || dest_path[0] == '\0') {
        cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, NULL, "null or empty destination path");
        return CM_ERR_INTERNAL;
    }
    if (len > 0u && !backend_ir) {
        cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, dest_path, "null backend IR buffer");
        return CM_ERR_INTERNAL;
    }

    CmStrBuf temp_dir;
    if (!cm_build_temp_dir(dest_path, &temp_dir, diags)) {
        return (diags && diags->oom) ? CM_ERR_OOM : CM_ERR_IO;
    }

    CmStrBuf input_ll;
    CmStrBuf output_s;
    CmStrBuf verify_o;
    CmStrBuf llc_stdout;
    CmStrBuf llc_stderr;
    CmStrBuf as_stdout;
    CmStrBuf as_stderr;

    cm_sb_init(&input_ll);
    cm_sb_init(&output_s);
    cm_sb_init(&verify_o);
    cm_sb_init(&llc_stdout);
    cm_sb_init(&llc_stderr);
    cm_sb_init(&as_stdout);
    cm_sb_init(&as_stderr);

    CmResult res = CM_OK;

    if (!cm_sb_appendf(&input_ll, "%s/input.ll", cm_sb_cstr(&temp_dir)) ||
        !cm_sb_appendf(&output_s, "%s/output.s", cm_sb_cstr(&temp_dir)) ||
        !cm_sb_appendf(&verify_o, "%s/verify.o", cm_sb_cstr(&temp_dir))) {
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, dest_path, "available memory exhausted");
        res = CM_ERR_OOM;
        goto cleanup;
    }

    res = cm_write_file_exact(cm_sb_cstr(&input_ll), backend_ir ? backend_ir : "", len, diags);
    if (res != CM_OK) {
        goto cleanup;
    }

    char llc_arg0[] = "llc";
    char llc_arg1[] = "-O0";
    char llc_arg2[] = "-mtriple=" CM_TARGET_TRIPLE;
    char llc_arg3[] = "-filetype=asm";
    char llc_arg5[] = "-o";
    char *llc_argv[] = {
        llc_arg0,
        llc_arg1,
        llc_arg2,
        llc_arg3,
        input_ll.data,
        llc_arg5,
        output_s.data,
        NULL
    };

    int llc_exit = -1;
    res = cm_run_tool(llc_argv, &llc_stdout, &llc_stderr, &llc_exit, diags);
    if (res != CM_OK) {
        goto cleanup;
    }

    res = cm_read_and_validate_assembly(cm_sb_cstr(&output_s), llc_argv, llc_exit, &llc_stderr, diags);
    if (res != CM_OK) {
        goto cleanup;
    }

    char as_arg0[] = "as";
    char as_arg1[] = "--64";
    char as_arg3[] = "-o";
    char *as_argv[] = {
        as_arg0,
        as_arg1,
        output_s.data,
        as_arg3,
        verify_o.data,
        NULL
    };

    int as_exit = -1;
    res = cm_run_tool(as_argv, &as_stdout, &as_stderr, &as_exit, diags);
    if (res != CM_OK) {
        goto cleanup;
    }

    if (rename(cm_sb_cstr(&output_s), dest_path) != 0) {
        res = cm_report_io_error(diags, dest_path, errno);
        goto cleanup;
    }

cleanup:
    cm_cleanup_temp_dir(cm_sb_cstr(&temp_dir));
    cm_sb_destroy(&as_stderr);
    cm_sb_destroy(&as_stdout);
    cm_sb_destroy(&llc_stderr);
    cm_sb_destroy(&llc_stdout);
    cm_sb_destroy(&verify_o);
    cm_sb_destroy(&output_s);
    cm_sb_destroy(&input_ll);
    cm_sb_destroy(&temp_dir);
    return res;
}
