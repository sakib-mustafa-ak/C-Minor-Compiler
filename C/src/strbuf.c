#include "strbuf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool cm_sb_reserve(CmStrBuf *sb, size_t extra) {
    if (!sb || sb->failed) {
        return false;
    }
    size_t without_nul = 0u;
    size_t needed = 0u;
    if (!cm_checked_add(sb->len, extra, &without_nul) ||
        !cm_checked_add(without_nul, 1u, &needed)) {
        sb->failed = true;
        return false;
    }
    if (needed <= sb->cap) {
        return true;
    }

    size_t new_cap = (sb->cap == 0u) ? 64u : sb->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }

    char *new_data = realloc(sb->data, new_cap);
    if (!new_data) {
        sb->failed = true;
        return false;
    }
    sb->data = new_data;
    sb->cap = new_cap;
    if (sb->len == 0u) {
        sb->data[0] = '\0';
    }
    return true;
}

void cm_sb_init(CmStrBuf *sb) {
    if (!sb) {
        return;
    }
    sb->data = NULL;
    sb->len = 0u;
    sb->cap = 0u;
    sb->failed = false;
}

bool cm_sb_append_n(CmStrBuf *sb, const char *s, size_t n) {
    if (!sb || sb->failed) {
        return false;
    }
    if (n == 0u) {
        return cm_sb_reserve(sb, 0u);
    }
    if (!s) {
        sb->failed = true;
        return false;
    }
    if (!cm_sb_reserve(sb, n)) {
        return false;
    }
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

bool cm_sb_append(CmStrBuf *sb, const char *s) {
    if (!sb || sb->failed) {
        return false;
    }
    if (!s) {
        sb->failed = true;
        return false;
    }
    return cm_sb_append_n(sb, s, strlen(s));
}

bool cm_sb_append_char(CmStrBuf *sb, char c) {
    if (!cm_sb_reserve(sb, 1u)) {
        return false;
    }
    sb->data[sb->len++] = c;
    sb->data[sb->len] = '\0';
    return true;
}

bool cm_sb_vappendf(CmStrBuf *sb, const char *fmt, va_list ap) {
    if (!sb || sb->failed || !fmt) {
        if (sb) {
            sb->failed = true;
        }
        return false;
    }
    va_list copy;
    va_copy(copy, ap);
    int n = vsnprintf(NULL, 0u, fmt, copy);
    va_end(copy);
    if (n < 0) {
        sb->failed = true;
        return false;
    }
    size_t extra = (size_t)n;
    if (!cm_sb_reserve(sb, extra)) {
        return false;
    }
    int written = vsnprintf(sb->data + sb->len, extra + 1u, fmt, ap);
    if (written < 0) {
        sb->failed = true;
        return false;
    }
    sb->len += extra;
    return true;
}

bool cm_sb_appendf(CmStrBuf *sb, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    bool ok = cm_sb_vappendf(sb, fmt, ap);
    va_end(ap);
    return ok;
}

const char *cm_sb_cstr(const CmStrBuf *sb) {
    if (!sb || !sb->data) {
        return "";
    }
    return sb->data;
}

char *cm_sb_take(CmStrBuf *sb) {
    if (!sb || sb->failed) {
        cm_sb_destroy(sb);
        return NULL;
    }
    char *result = sb->data;
    if (!result) {
        result = malloc(1u);
        if (!result) {
            cm_sb_init(sb);
            return NULL;
        }
        result[0] = '\0';
    }
    cm_sb_init(sb);
    return result;
}

void cm_sb_destroy(CmStrBuf *sb) {
    if (!sb) {
        return;
    }
    free(sb->data);
    cm_sb_init(sb);
}
