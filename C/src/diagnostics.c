#include "diagnostics.h"

#include <stdio.h>
#include <stdlib.h>

CmSpan cm_span_through(CmSpan first, CmSpan last) {
    CmSpan out;
    out.path = first.path ? first.path : last.path;
    out.start = first.start;
    out.end = last.end;
    return out;
}

const char *cm_diag_code_name(CmDiagCode code) {
    switch (code) {
    case CM_DIAG_LEXICAL_ERROR:
        return "LEXICAL_ERROR";
    case CM_DIAG_SYNTAX_ERROR:
        return "SYNTAX_ERROR";
    case CM_DIAG_NAME_ERROR:
        return "NAME_ERROR";
    case CM_DIAG_TYPE_ERROR:
        return "TYPE_ERROR";
    case CM_DIAG_CALL_ERROR:
        return "CALL_ERROR";
    case CM_DIAG_RETURN_ERROR:
        return "RETURN_ERROR";
    case CM_DIAG_CONTROL_FLOW_ERROR:
        return "CONTROL_FLOW_ERROR";
    case CM_DIAG_UNSUPPORTED_FEATURE:
        return "UNSUPPORTED_FEATURE";
    case CM_DIAG_UNSUPPORTED_PREPROCESSING_DIRECTIVE:
        return "UNSUPPORTED_PREPROCESSING_DIRECTIVE";
    case CM_DIAG_UNSUPPORTED_LINE_SPLICING:
        return "UNSUPPORTED_LINE_SPLICING";
    case CM_DIAG_LIMIT_ERROR:
        return "LIMIT_ERROR";
    case CM_DIAG_IO_ERROR:
        return "IO_ERROR";
    case CM_DIAG_BACKEND_ERROR:
        return "BACKEND_ERROR";
    case CM_DIAG_COMMAND_ERROR:
        return "COMMAND_ERROR";
    case CM_DIAG_INTERNAL_ERROR:
        return "INTERNAL_ERROR";
    }
    return "INTERNAL_ERROR";
}

void cm_diags_init(CmDiagList *diags) {
    if (!diags) {
        return;
    }
    cm_arena_init(&diags->arena, 0u);
    diags->items = NULL;
    diags->count = 0u;
    diags->cap = 0u;
    diags->oom = false;
}

void cm_diags_destroy(CmDiagList *diags) {
    if (!diags) {
        return;
    }
    free(diags->items);
    cm_arena_destroy(&diags->arena);
    diags->items = NULL;
    diags->count = 0u;
    diags->cap = 0u;
    diags->oom = false;
}

static bool cm_diags_push(CmDiagList *diags, CmDiagCode code, bool has_span, CmSpan span, const char *message) {
    if (!diags) {
        return false;
    }
    if (diags->count == diags->cap) {
        size_t next_cap = (diags->cap == 0u) ? 8u : (diags->cap * 2u);
        size_t alloc_bytes = 0u;
        if (next_cap < diags->cap || !cm_checked_mul(next_cap, sizeof(CmDiagnostic), &alloc_bytes)) {
            diags->oom = true;
            return false;
        }
        CmDiagnostic *next_items = realloc(diags->items, alloc_bytes);
        if (!next_items) {
            diags->oom = true;
            return false;
        }
        diags->items = next_items;
        diags->cap = next_cap;
    }

    char *path_copy = NULL;
    if (span.path != NULL) {
        path_copy = cm_arena_strdup(&diags->arena, span.path);
        if (!path_copy) {
            diags->oom = true;
            return false;
        }
    }
    char *msg_copy = cm_arena_strdup(&diags->arena, message ? message : "");
    if (!msg_copy) {
        diags->oom = true;
        return false;
    }

    CmDiagnostic *dst = &diags->items[diags->count++];
    dst->code = code;
    dst->has_span = has_span;
    dst->span = span;
    dst->span.path = path_copy;
    dst->message = msg_copy;
    return true;
}

bool cm_diags_add(CmDiagList *diags, CmDiagCode code, CmSpan span, const char *message) {
    bool has_span = (span.start.line > 0u && span.start.column > 0u);
    return cm_diags_push(diags, code, has_span, span, message);
}

bool cm_diags_add_simple(CmDiagList *diags, CmDiagCode code, const char *path, const char *message) {
    CmSpan span = {path, {0u, 0u, 0u}, {0u, 0u, 0u}};
    return cm_diags_push(diags, code, false, span, message);
}

size_t cm_diags_count(const CmDiagList *diags) {
    return diags ? diags->count : 0u;
}

bool cm_diags_format(const CmDiagList *diags, CmStrBuf *out) {
    if (!diags || !out) {
        return false;
    }
    for (size_t i = 0u; i < diags->count; i++) {
        const CmDiagnostic *d = &diags->items[i];
        const char *code_str = cm_diag_code_name(d->code);
        bool ok = false;
        if (d->has_span) {
            const char *path = d->span.path ? d->span.path : "cminorcc";
            ok = cm_sb_appendf(out, "%s:%zu:%zu: error [%s]: %s\n",
                               path, d->span.start.line, d->span.start.column,
                               code_str, d->message);
        } else if (d->span.path != NULL) {
            ok = cm_sb_appendf(out, "%s: error [%s]: %s\n",
                               d->span.path, code_str, d->message);
        } else {
            ok = cm_sb_appendf(out, "cminorcc: error [%s]: %s\n",
                               code_str, d->message);
        }
        if (!ok) {
            return false;
        }
    }
    return true;
}

void cm_diags_print_stderr(const CmDiagList *diags) {
    if (!diags) {
        return;
    }
    CmStrBuf sb;
    cm_sb_init(&sb);
    if (!cm_diags_format(diags, &sb)) {
        fputs("cminorcc: error [LIMIT_ERROR]: available memory exhausted\n", stderr);
        cm_sb_destroy(&sb);
        return;
    }
    if (sb.len > 0u) {
        fwrite(sb.data, 1u, sb.len, stderr);
    } else if (diags->oom) {
        fputs("cminorcc: error [LIMIT_ERROR]: available memory exhausted\n", stderr);
    }
    cm_sb_destroy(&sb);
}
