#ifndef CMINOR_COMMON_H
#define CMINOR_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CM_MAX_SOURCE_BYTES (1024u * 1024u)
#define CM_MAX_NESTING 128u
#define CM_MAX_PARAMS 6u
#define CM_TOOL_TIMEOUT_SEC 15
#define CM_TARGET_TRIPLE "x86_64-pc-linux-gnu"
#define CM_VERSION "cminorcc 2.0.0-c17 (C Minor SRS 1.0)"

typedef enum CmResult {
    CM_OK = 0,
    CM_ERR_SOURCE,
    CM_ERR_IO,
    CM_ERR_LIMIT,
    CM_ERR_BACKEND,
    CM_ERR_INTERNAL,
    CM_ERR_COMMAND,
    CM_ERR_OOM
} CmResult;

static inline bool cm_checked_add(size_t a, size_t b, size_t *out) {
    if (a > SIZE_MAX - b) {
        return false;
    }
    *out = a + b;
    return true;
}

static inline bool cm_checked_mul(size_t a, size_t b, size_t *out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return false;
    }
    *out = a * b;
    return true;
}

#endif /* CMINOR_COMMON_H */
