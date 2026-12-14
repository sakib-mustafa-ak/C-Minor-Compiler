#ifndef CMINOR_DIAGNOSTICS_H
#define CMINOR_DIAGNOSTICS_H

#include "arena.h"
#include "common.h"
#include "strbuf.h"

typedef struct CmPosition {
    size_t offset;
    size_t line;
    size_t column;
} CmPosition;

typedef struct CmSpan {
    const char *path;
    CmPosition start;
    CmPosition end;
} CmSpan;

typedef enum CmDiagCode {
    CM_DIAG_LEXICAL_ERROR = 0,
    CM_DIAG_SYNTAX_ERROR,
    CM_DIAG_NAME_ERROR,
    CM_DIAG_TYPE_ERROR,
    CM_DIAG_CALL_ERROR,
    CM_DIAG_RETURN_ERROR,
    CM_DIAG_CONTROL_FLOW_ERROR,
    CM_DIAG_UNSUPPORTED_FEATURE,
    CM_DIAG_UNSUPPORTED_PREPROCESSING_DIRECTIVE,
    CM_DIAG_UNSUPPORTED_LINE_SPLICING,
    CM_DIAG_LIMIT_ERROR,
    CM_DIAG_IO_ERROR,
    CM_DIAG_BACKEND_ERROR,
    CM_DIAG_COMMAND_ERROR,
    CM_DIAG_INTERNAL_ERROR
} CmDiagCode;

typedef struct CmDiagnostic {
    CmDiagCode code;
    bool has_span;
    CmSpan span;
    char *message;
} CmDiagnostic;

typedef struct CmDiagList {
    CmArena arena;
    CmDiagnostic *items;
    size_t count;
    size_t cap;
    bool oom;
} CmDiagList;

CmSpan cm_span_through(CmSpan first, CmSpan last);
const char *cm_diag_code_name(CmDiagCode code);

void cm_diags_init(CmDiagList *diags);
void cm_diags_destroy(CmDiagList *diags);
bool cm_diags_add(CmDiagList *diags, CmDiagCode code, CmSpan span, const char *message);
bool cm_diags_add_simple(CmDiagList *diags, CmDiagCode code, const char *path, const char *message);
size_t cm_diags_count(const CmDiagList *diags);
bool cm_diags_format(const CmDiagList *diags, CmStrBuf *out);
void cm_diags_print_stderr(const CmDiagList *diags);

#endif /* CMINOR_DIAGNOSTICS_H */
