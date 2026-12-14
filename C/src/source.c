#include "source.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char *cm_heap_strdup(const char *s) {
    size_t len = strlen(s);
    char *copy = malloc(len + 1u);
    if (!copy) {
        return NULL;
    }
    memcpy(copy, s, len + 1u);
    return copy;
}

static void cm_emit_limit_1_1(CmDiagList *diags, const char *path) {
    CmSpan span = {path, {0u, 1u, 1u}, {0u, 1u, 1u}};
    char msg[96];
    snprintf(msg, sizeof(msg), "source exceeds %u bytes", CM_MAX_SOURCE_BYTES);
    cm_diags_add(diags, CM_DIAG_LIMIT_ERROR, span, msg);
}

CmResult cm_source_load_file(const char *path, CmSource *out, CmDiagList *diags) {
    if (!out) {
        return CM_ERR_INTERNAL;
    }
    out->path = NULL;
    out->data = NULL;
    out->len = 0u;

    if (!path) {
        cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, NULL, "null source path");
        return CM_ERR_INTERNAL;
    }

    /* Nonblocking open prevents hanging on FIFOs or blocking device nodes. */
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        cm_diags_add_simple(diags, CM_DIAG_IO_ERROR, path, strerror(errno));
        return CM_ERR_IO;
    }

    struct stat st;
    if (fstat(fd, &st) != 0) {
        int saved = errno;
        close(fd);
        cm_diags_add_simple(diags, CM_DIAG_IO_ERROR, path, strerror(saved));
        return CM_ERR_IO;
    }

    if (!S_ISREG(st.st_mode)) {
        close(fd);
        cm_diags_add_simple(diags, CM_DIAG_IO_ERROR, path, "source must be a regular file");
        return CM_ERR_IO;
    }

    size_t max_read = (size_t)CM_MAX_SOURCE_BYTES + 1u;
    size_t cap = 4096u;
    if (st.st_size > 0) {
        uint64_t sz = (uint64_t)st.st_size;
        if (sz + 2u <= (uint64_t)max_read + 1u) {
            cap = (size_t)sz + 2u;
        } else {
            cap = max_read + 1u;
        }
    }
    if (cap < 64u) {
        cap = 64u;
    }

    char *buf = malloc(cap);
    if (!buf) {
        close(fd);
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, path, "available memory exhausted");
        return CM_ERR_OOM;
    }

    size_t total = 0u;
    for (;;) {
        if (total >= max_read) {
            break;
        }
        if (total + 1u >= cap) {
            size_t next_cap = cap * 2u;
            if (next_cap > max_read + 1u) {
                next_cap = max_read + 1u;
            }
            char *next_buf = realloc(buf, next_cap);
            if (!next_buf) {
                free(buf);
                close(fd);
                cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, path, "available memory exhausted");
                return CM_ERR_OOM;
            }
            buf = next_buf;
            cap = next_cap;
        }
        size_t avail = (cap - 1u) - total;
        size_t want = max_read - total;
        if (avail > want) {
            avail = want;
        }
        ssize_t n = read(fd, buf + total, avail);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            int saved = errno;
            free(buf);
            close(fd);
            cm_diags_add_simple(diags, CM_DIAG_IO_ERROR, path, strerror(saved));
            return CM_ERR_IO;
        }
        if (n == 0) {
            break;
        }
        total += (size_t)n;
    }

    close(fd);

    if (total > CM_MAX_SOURCE_BYTES) {
        free(buf);
        cm_emit_limit_1_1(diags, path);
        return CM_ERR_LIMIT;
    }

    buf[total] = '\0';
    char *path_copy = cm_heap_strdup(path);
    if (!path_copy) {
        free(buf);
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, path, "available memory exhausted");
        return CM_ERR_OOM;
    }

    out->path = path_copy;
    out->data = buf;
    out->len = total;
    return CM_OK;
}

CmResult cm_source_from_memory(const char *path, const char *data, size_t len, CmSource *out, CmDiagList *diags) {
    if (!out) {
        return CM_ERR_INTERNAL;
    }
    out->path = NULL;
    out->data = NULL;
    out->len = 0u;

    const char *eff_path = path ? path : "<memory>";
    if (len > 0u && !data) {
        cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, eff_path, "null source buffer");
        return CM_ERR_INTERNAL;
    }
    if (len > CM_MAX_SOURCE_BYTES) {
        cm_emit_limit_1_1(diags, eff_path);
        return CM_ERR_LIMIT;
    }

    char *buf = malloc(len + 1u);
    if (!buf) {
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, eff_path, "available memory exhausted");
        return CM_ERR_OOM;
    }
    if (len > 0u) {
        memcpy(buf, data, len);
    }
    buf[len] = '\0';

    char *path_copy = cm_heap_strdup(eff_path);
    if (!path_copy) {
        free(buf);
        cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, eff_path, "available memory exhausted");
        return CM_ERR_OOM;
    }

    out->path = path_copy;
    out->data = buf;
    out->len = len;
    return CM_OK;
}

void cm_source_destroy(CmSource *src) {
    if (!src) {
        return;
    }
    free(src->path);
    free(src->data);
    src->path = NULL;
    src->data = NULL;
    src->len = 0u;
}
