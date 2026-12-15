#include "semantics.h"
#include "symbols.h"

#include <limits.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

CmSymbol *cm_scope_lookup(const CmScope *scope, const char *name);

typedef struct CmExprWork {
    const CmAstNode *node;
    bool children_checked;
} CmExprWork;

typedef struct CmScopeEntry {
    uint32_t scope_id;
    const char *name;
    CmSymbol *symbol;
    uint64_t hash;
    bool occupied;
} CmScopeEntry;

typedef struct CmAnalyzer {
    CmSemanticModel *model;
    CmDiagList *diags;
    CmScope *file_scope;
    CmAstNode **loops;
    size_t loop_count;
    size_t loop_cap;
    CmExprWork *work;
    size_t work_count;
    size_t work_cap;
    CmScopeEntry *sym_table;
    size_t sym_table_cap;
    size_t sym_table_count;
    bool failed;
    CmResult result;
} CmAnalyzer;

static uint64_t cm_hash_scope_name(uint32_t scope_id, const char *name) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0u; i < 4u; i++) {
        h ^= (uint64_t)((scope_id >> (i * 8u)) & 0xFFu);
        h *= 1099511628211ULL;
    }
    for (const unsigned char *p = (const unsigned char *)name; *p != '\0'; p++) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h;
}

static bool cm_grow_array(void **arr, size_t *cap, size_t count, size_t elem_size, size_t init_cap) {
    if (count < *cap) {
        return true;
    }
    size_t next_cap = (*cap == 0u) ? init_cap : (*cap * 2u);
    size_t bytes = 0u;
    if (next_cap < *cap || !cm_checked_mul(next_cap, elem_size, &bytes)) {
        return false;
    }
    void *next = realloc(*arr, bytes);
    if (!next) {
        return false;
    }
    *arr = next;
    *cap = next_cap;
    return true;
}

static void cm_analyzer_oom(CmAnalyzer *a) {
    if (!a->failed) {
        a->failed = true;
        a->result = CM_ERR_OOM;
        if (a->diags != NULL) {
            const char *path = (a->model && a->model->program && a->model->program->root)
                                   ? a->model->program->root->span.path
                                   : "<input>";
            cm_diags_add_simple(a->diags, CM_DIAG_LIMIT_ERROR, path, "available memory exhausted");
        }
    }
}

static void cm_analyzer_internal(CmAnalyzer *a, CmSpan span, const char *msg) {
    if (!a->failed) {
        a->failed = true;
        a->result = CM_ERR_INTERNAL;
        if (a->diags != NULL) {
            cm_diags_add(a->diags, CM_DIAG_INTERNAL_ERROR, span, msg);
        }
    }
}

static void cm_analyzer_fail(CmAnalyzer *a,
                             CmDiagCode code,
                             CmSpan span,
                             const CmSpan *related,
                             const char *fmt,
                             ...) {
    if (a->failed) {
        return;
    }
    a->failed = true;
    a->result = CM_ERR_SOURCE;
    if (!a->diags) {
        return;
    }

    CmStrBuf sb;
    cm_sb_init(&sb);

    va_list ap;
    va_start(ap, fmt);
    bool ok = cm_sb_vappendf(&sb, fmt, ap);
    va_end(ap);

    if (ok && related != NULL) {
        const char *rel_path = related->path ? related->path : "<input>";
        ok = cm_sb_appendf(&sb, " (related declaration at %s:%zu:%zu)",
                           rel_path, related->start.line, related->start.column);
    }

    if (!ok || !cm_diags_add(a->diags, code, span, cm_sb_cstr(&sb))) {
        cm_sb_destroy(&sb);
        a->result = CM_ERR_OOM;
        return;
    }
    cm_sb_destroy(&sb);
}

static bool cm_check_node_id(CmAnalyzer *a, const CmAstNode *node) {
    if (!node || node->id >= a->model->node_count) {
        CmSpan empty = {"<input>", {0u, 0u, 0u}, {0u, 0u, 0u}};
        cm_analyzer_internal(a, node ? node->span : empty, "invalid AST node id");
        return false;
    }
    return true;
}

static bool cm_sym_table_rehash(CmAnalyzer *a, size_t new_cap) {
    size_t bytes = 0u;
    if (!cm_checked_mul(new_cap, sizeof(CmScopeEntry), &bytes)) {
        return false;
    }
    CmScopeEntry *next = calloc(new_cap, sizeof(CmScopeEntry));
    if (!next) {
        return false;
    }
    size_t mask = new_cap - 1u;
    for (size_t i = 0u; i < a->sym_table_cap; i++) {
        if (!a->sym_table[i].occupied) {
            continue;
        }
        size_t idx = (size_t)(a->sym_table[i].hash & mask);
        while (next[idx].occupied) {
            idx = (idx + 1u) & mask;
        }
        next[idx] = a->sym_table[i];
    }
    free(a->sym_table);
    a->sym_table = next;
    a->sym_table_cap = new_cap;
    return true;
}

static bool cm_sym_table_insert(CmAnalyzer *a, uint32_t scope_id, CmSymbol *sym) {
    if (a->sym_table_cap == 0u) {
        if (!cm_sym_table_rehash(a, 256u)) {
            return false;
        }
    } else if ((a->sym_table_count + 1u) * 2u > a->sym_table_cap) {
        size_t next_cap = a->sym_table_cap * 2u;
        if (next_cap < a->sym_table_cap || !cm_sym_table_rehash(a, next_cap)) {
            return false;
        }
    }

    uint64_t hash = cm_hash_scope_name(scope_id, sym->name);
    size_t mask = a->sym_table_cap - 1u;
    size_t idx = (size_t)(hash & mask);
    while (a->sym_table[idx].occupied) {
        if (a->sym_table[idx].hash == hash &&
            a->sym_table[idx].scope_id == scope_id &&
            strcmp(a->sym_table[idx].name, sym->name) == 0) {
            a->sym_table[idx].symbol = sym;
            return true;
        }
        idx = (idx + 1u) & mask;
    }
    a->sym_table[idx].scope_id = scope_id;
    a->sym_table[idx].name = sym->name;
    a->sym_table[idx].symbol = sym;
    a->sym_table[idx].hash = hash;
    a->sym_table[idx].occupied = true;
    a->sym_table_count++;
    return true;
}

static CmSymbol *cm_find_local(const CmAnalyzer *a, const CmScope *scope, const char *name) {
    if (!scope || !name || a->sym_table_cap == 0u) {
        return NULL;
    }
    uint64_t hash = cm_hash_scope_name(scope->identity, name);
    size_t mask = a->sym_table_cap - 1u;
    size_t idx = (size_t)(hash & mask);
    while (a->sym_table[idx].occupied) {
        if (a->sym_table[idx].hash == hash &&
            a->sym_table[idx].scope_id == scope->identity &&
            strcmp(a->sym_table[idx].name, name) == 0) {
            return a->sym_table[idx].symbol;
        }
        idx = (idx + 1u) & mask;
    }
    return NULL;
}

static CmSymbol *cm_lookup_lexical(const CmAnalyzer *a, const CmScope *scope, const char *name) {
    for (const CmScope *s = scope; s != NULL; s = s->parent) {
        CmSymbol *sym = cm_find_local(a, s, name);
        if (sym != NULL) {
            return sym;
        }
    }
    return NULL;
}

static CmScope *cm_new_scope(CmAnalyzer *a, CmScopeKind kind, CmSpan span, CmScope *parent) {
    if (a->model->scope_count >= (size_t)UINT32_MAX) {
        cm_analyzer_oom(a);
        return NULL;
    }
    if (!cm_grow_array((void **)&a->model->scopes, &a->model->scope_cap,
                       a->model->scope_count, sizeof(CmScope *), 16u)) {
        cm_analyzer_oom(a);
        return NULL;
    }
    CmScope *scope = cm_arena_calloc(&a->model->arena, 1u, sizeof(CmScope));
    if (!scope) {
        cm_analyzer_oom(a);
        return NULL;
    }
    scope->identity = (uint32_t)a->model->scope_count;
    scope->kind = kind;
    scope->span = span;
    scope->parent = parent;
    a->model->scopes[a->model->scope_count++] = scope;
    return scope;
}

static CmSymbol *cm_new_symbol(CmAnalyzer *a,
                               const CmAstNode *name_node,
                               CmSymbolKind kind,
                               CmCategory declared_type,
                               CmScope *scope,
                               bool has_signature,
                               CmSignature signature) {
    if (a->model->symbol_count >= (size_t)INT32_MAX) {
        cm_analyzer_oom(a);
        return NULL;
    }
    if (!cm_grow_array((void **)&a->model->symbols, &a->model->symbol_cap,
                       a->model->symbol_count, sizeof(CmSymbol *), 32u) ||
        !cm_grow_array((void **)&scope->bindings, &scope->binding_cap,
                       scope->binding_count, sizeof(CmSymbol *), 8u)) {
        cm_analyzer_oom(a);
        return NULL;
    }
    CmSymbol *sym = cm_arena_calloc(&a->model->arena, 1u, sizeof(CmSymbol));
    if (!sym) {
        cm_analyzer_oom(a);
        return NULL;
    }
    sym->identity = (int32_t)(a->model->symbol_count + 1u);
    sym->name = name_node->as.name.spelling;
    sym->kind = kind;
    sym->declared_type = declared_type;
    sym->scope = scope;
    sym->span = name_node->span;
    sym->has_signature = has_signature;
    sym->signature = signature;

    if (!cm_sym_table_insert(a, scope->identity, sym)) {
        cm_analyzer_oom(a);
        return NULL;
    }

    scope->bindings[scope->binding_count++] = sym;
    a->model->symbols[a->model->symbol_count++] = sym;
    return sym;
}

static void cm_format_signature(CmSignature sig, char *buf, size_t buf_sz) {
    CmStrBuf sb;
    cm_sb_init(&sb);
    const char *ret = (sig.result == CM_CAT_VOID) ? "void" : "int";
    cm_sb_appendf(&sb, "%s (", ret);
    if (sig.arity == 0u) {
        cm_sb_append(&sb, "void");
    } else {
        for (size_t i = 0u; i < sig.arity; i++) {
            if (i > 0u) {
                cm_sb_append(&sb, ", ");
            }
            cm_sb_append(&sb, "int");
        }
    }
    cm_sb_append_char(&sb, ')');

    const char *text = cm_sb_cstr(&sb);
    size_t len = strlen(text);
    if (len >= buf_sz) {
        len = buf_sz - 1u;
    }
    memcpy(buf, text, len);
    buf[len] = '\0';
    cm_sb_destroy(&sb);
}

static CmSymbol *cm_resolve_name(CmAnalyzer *a,
                                 CmAstNode *name_node,
                                 CmScope *scope,
                                 CmRefRole role) {
    if (!cm_check_node_id(a, name_node)) {
        return NULL;
    }
    const char *spelling = name_node->as.name.spelling;
    CmSymbol *sym = cm_lookup_lexical(a, scope, spelling);
    if (!sym) {
        const char *kind = (role == CM_REF_CALL) ? "function" : "identifier";
        cm_analyzer_fail(a, CM_DIAG_NAME_ERROR, name_node->span, NULL,
                         "%s '%s' is not declared before use", kind, spelling);
        return NULL;
    }
    if (!cm_grow_array((void **)&a->model->references, &a->model->reference_cap,
                       a->model->reference_count, sizeof(CmReference *), 32u)) {
        cm_analyzer_oom(a);
        return NULL;
    }
    CmReference *ref = cm_arena_calloc(&a->model->arena, 1u, sizeof(CmReference));
    if (!ref) {
        cm_analyzer_oom(a);
        return NULL;
    }
    ref->name = name_node;
    ref->symbol = sym;
    ref->scope = scope;
    ref->role = role;
    a->model->references[a->model->reference_count++] = ref;
    a->model->ref_by_node[name_node->id] = ref;
    return sym;
}

static const char *cm_sym_kind_label(CmSymbolKind kind) {
    switch (kind) {
    case CM_SYM_FUNCTION:
        return "function";
    case CM_SYM_PARAMETER:
        return "parameter";
    case CM_SYM_LOCAL:
        return "local";
    }
    return "local";
}

static void cm_bind_call(CmAnalyzer *a, const CmAstNode *call_node, CmScope *scope) {
    CmAstNode *callee = call_node->as.call.callee;
    CmSymbol *sym = cm_resolve_name(a, callee, scope, CM_REF_CALL);
    if (!sym) {
        return;
    }
    if (!sym->has_signature) {
        cm_analyzer_fail(a, CM_DIAG_CALL_ERROR, callee->span, &sym->span,
                         "'%s' resolves to a %s, not a function",
                         sym->name, cm_sym_kind_label(sym->kind));
        return;
    }
    if (call_node->as.call.arg_count != sym->signature.arity) {
        cm_analyzer_fail(a, CM_DIAG_CALL_ERROR, callee->span, &sym->span,
                         "'%s' expects %zu argument(s), got %zu",
                         sym->name, sym->signature.arity, call_node->as.call.arg_count);
    }
}

static void cm_require_int(CmAnalyzer *a,
                           const CmAstNode *expr_node,
                           const char *context,
                           CmDiagCode code) {
    if (!cm_check_node_id(a, expr_node)) {
        return;
    }
    const CmExprInfo *info = &a->model->expr_info[expr_node->id];
    if (!info->present) {
        cm_analyzer_internal(a, expr_node->span, "missing expression classification");
        return;
    }
    if (info->category != CM_CAT_INT) {
        cm_analyzer_fail(a, code, expr_node->span, NULL,
                         "%s requires int, found void", context);
    }
}

static CmExprInfo cm_classify_expr(CmAnalyzer *a, CmAstNode *node, CmScope *scope) {
    CmExprInfo result = {true, CM_CAT_INT, false, NULL};
    switch (node->kind) {
    case CM_AST_INT_LIT:
        return result;
    case CM_AST_NAME: {
        CmSymbol *sym = cm_resolve_name(a, node, scope, CM_REF_VARIABLE);
        if (!sym) {
            return result;
        }
        if (sym->kind == CM_SYM_FUNCTION) {
            cm_analyzer_fail(a, CM_DIAG_TYPE_ERROR, node->span, &sym->span,
                             "function names are only valid in direct calls");
            return result;
        }
        result.modifiable_lvalue = true;
        result.symbol = sym;
        return result;
    }
    case CM_AST_GROUP: {
        const CmAstNode *inner = node->as.group.expr;
        if (!cm_check_node_id(a, inner)) {
            return result;
        }
        return a->model->expr_info[inner->id];
    }
    case CM_AST_UNARY:
        cm_require_int(a, node->as.unary.operand, "unary operand", CM_DIAG_TYPE_ERROR);
        return result;
    case CM_AST_BINARY:
        cm_require_int(a, node->as.binary.left, "left operand", CM_DIAG_TYPE_ERROR);
        if (!a->failed) {
            cm_require_int(a, node->as.binary.right, "right operand", CM_DIAG_TYPE_ERROR);
        }
        return result;
    case CM_AST_ASSIGN: {
        const CmAstNode *target = node->as.assign.target;
        const CmAstNode *value = node->as.assign.value;
        if (!cm_check_node_id(a, target)) {
            return result;
        }
        if (!a->model->expr_info[target->id].modifiable_lvalue) {
            cm_analyzer_fail(a, CM_DIAG_TYPE_ERROR, target->span, NULL,
                             "assignment target must be a modifiable int identifier");
            return result;
        }
        cm_require_int(a, value, "assignment value", CM_DIAG_TYPE_ERROR);
        return result;
    }
    case CM_AST_CALL: {
        for (size_t i = 0u; i < node->as.call.arg_count; i++) {
            cm_require_int(a, node->as.call.args[i], "function argument", CM_DIAG_CALL_ERROR);
            if (a->failed) {
                return result;
            }
        }
        const CmAstNode *callee = node->as.call.callee;
        if (!cm_check_node_id(a, callee)) {
            return result;
        }
        CmReference *ref = a->model->ref_by_node[callee->id];
        if (!ref || !ref->symbol) {
            cm_analyzer_internal(a, callee->span, "missing call reference");
            return result;
        }
        result.category = ref->symbol->declared_type;
        return result;
    }
    default:
        cm_analyzer_internal(a, node->span, "unhandled expression node kind");
        return result;
    }
}

static bool cm_push_work(CmAnalyzer *a, const CmAstNode *node, bool checked) {
    if (!cm_grow_array((void **)&a->work, &a->work_cap,
                       a->work_count, sizeof(CmExprWork), 64u)) {
        cm_analyzer_oom(a);
        return false;
    }
    a->work[a->work_count].node = node;
    a->work[a->work_count].children_checked = checked;
    a->work_count++;
    return true;
}

static void cm_analyze_expression(CmAnalyzer *a, const CmAstNode *root, CmScope *scope) {
    a->work_count = 0u;
    if (!cm_push_work(a, root, false)) {
        return;
    }

    while (!a->failed && a->work_count > 0u) {
        CmExprWork item = a->work[--a->work_count];
        CmAstNode *node = (CmAstNode *)(uintptr_t)item.node;
        if (!cm_check_node_id(a, node)) {
            return;
        }
        if (item.children_checked) {
            CmExprInfo info = cm_classify_expr(a, node, scope);
            if (a->failed) {
                return;
            }
            a->model->expr_info[node->id] = info;
            continue;
        }
        if (!cm_push_work(a, node, true)) {
            return;
        }
        switch (node->kind) {
        case CM_AST_INT_LIT:
        case CM_AST_NAME:
            break;
        case CM_AST_GROUP:
            if (!cm_push_work(a, node->as.group.expr, false)) {
                return;
            }
            break;
        case CM_AST_UNARY:
            if (!cm_push_work(a, node->as.unary.operand, false)) {
                return;
            }
            break;
        case CM_AST_BINARY:
            if (!cm_push_work(a, node->as.binary.right, false) ||
                !cm_push_work(a, node->as.binary.left, false)) {
                return;
            }
            break;
        case CM_AST_ASSIGN:
            if (!cm_push_work(a, node->as.assign.value, false) ||
                !cm_push_work(a, node->as.assign.target, false)) {
                return;
            }
            break;
        case CM_AST_CALL:
            cm_bind_call(a, node, scope);
            if (a->failed) {
                return;
            }
            for (size_t i = node->as.call.arg_count; i > 0u; i--) {
                if (!cm_push_work(a, node->as.call.args[i - 1u], false)) {
                    return;
                }
            }
            break;
        default:
            cm_analyzer_internal(a, node->span, "unhandled expression node kind");
            return;
        }
    }
}

static void cm_analyze_variable(CmAnalyzer *a,
                                const CmAstNode *decl_node,
                                const CmAstNode *name_node,
                                CmSymbolKind kind,
                                CmScope *scope) {
    if (!cm_check_node_id(a, decl_node)) {
        return;
    }
    const char *spelling = name_node->as.name.spelling;
    CmSymbol *prev = cm_find_local(a, scope, spelling);
    if (prev != NULL) {
        cm_analyzer_fail(a, CM_DIAG_NAME_ERROR, name_node->span, &prev->span,
                         "duplicate declaration of '%s'", spelling);
        return;
    }
    CmSignature empty_sig = {CM_CAT_INT, 0u};
    CmSymbol *sym = cm_new_symbol(a, name_node, kind, CM_CAT_INT, scope, false, empty_sig);
    if (!sym) {
        return;
    }
    a->model->decl_symbol[decl_node->id] = sym;
}

static void cm_analyze_local(CmAnalyzer *a, const CmAstNode *node, CmScope *scope) {
    cm_analyze_variable(a, node, node->as.local.name, CM_SYM_LOCAL, scope);
    if (a->failed) {
        return;
    }
    if (node->as.local.init != NULL) {
        cm_analyze_expression(a, node->as.local.init, scope);
        if (!a->failed) {
            cm_require_int(a, node->as.local.init, "initializer", CM_DIAG_TYPE_ERROR);
        }
    }
}

static void cm_analyze_condition(CmAnalyzer *a, const CmAstNode *expr, CmScope *scope) {
    cm_analyze_expression(a, expr, scope);
    if (!a->failed) {
        cm_require_int(a, expr, "condition", CM_DIAG_TYPE_ERROR);
    }
}

static void cm_analyze_statement(CmAnalyzer *a,
                                 const CmAstNode *node,
                                 CmScope *scope,
                                 CmCategory result);

static void cm_analyze_block(CmAnalyzer *a,
                             const CmAstNode *node,
                             CmScope *scope,
                             CmCategory result) {
    for (size_t i = 0u; i < node->as.block.item_count; i++) {
        const CmAstNode *item = node->as.block.items[i];
        if (item->kind == CM_AST_LOCAL) {
            cm_analyze_local(a, item, scope);
        } else {
            cm_analyze_statement(a, item, scope, result);
        }
        if (a->failed) {
            return;
        }
    }
}

static void cm_analyze_loop_body(CmAnalyzer *a,
                                 CmAstNode *loop_node,
                                 const CmAstNode *body,
                                 CmScope *scope,
                                 CmCategory result) {
    if (!cm_grow_array((void **)&a->loops, &a->loop_cap,
                       a->loop_count, sizeof(CmAstNode *), 16u)) {
        cm_analyzer_oom(a);
        return;
    }
    a->loops[a->loop_count++] = loop_node;
    cm_analyze_statement(a, body, scope, result);
    if (a->loop_count > 0u) {
        a->loop_count--;
    }
}

static void cm_analyze_statement(CmAnalyzer *a,
                                 const CmAstNode *node,
                                 CmScope *scope,
                                 CmCategory result) {
    if (!cm_check_node_id(a, node)) {
        return;
    }
    switch (node->kind) {
    case CM_AST_BLOCK: {
        CmScope *block_scope = cm_new_scope(a, CM_SCOPE_BLOCK, node->span, scope);
        if (!block_scope) {
            return;
        }
        cm_analyze_block(a, node, block_scope, result);
        break;
    }
    case CM_AST_EXPR_STMT:
        if (node->as.expr_stmt.expr != NULL) {
            cm_analyze_expression(a, node->as.expr_stmt.expr, scope);
        }
        break;
    case CM_AST_IF:
        cm_analyze_condition(a, node->as.if_stmt.cond, scope);
        if (a->failed) {
            return;
        }
        cm_analyze_statement(a, node->as.if_stmt.then_branch, scope, result);
        if (a->failed) {
            return;
        }
        if (node->as.if_stmt.else_branch != NULL) {
            cm_analyze_statement(a, node->as.if_stmt.else_branch, scope, result);
        }
        break;
    case CM_AST_WHILE:
        cm_analyze_condition(a, node->as.while_stmt.cond, scope);
        if (!a->failed) {
            cm_analyze_loop_body(a, (CmAstNode *)(uintptr_t)node,
                                 node->as.while_stmt.body, scope, result);
        }
        break;
    case CM_AST_FOR: {
        CmScope *loop_scope = cm_new_scope(a, CM_SCOPE_BLOCK, node->span, scope);
        if (!loop_scope) {
            return;
        }
        const CmAstNode *init = node->as.for_stmt.init;
        if (init != NULL) {
            if (init->kind == CM_AST_LOCAL) {
                cm_analyze_local(a, init, loop_scope);
            } else {
                cm_analyze_expression(a, init, loop_scope);
            }
            if (a->failed) {
                return;
            }
        }
        if (node->as.for_stmt.cond != NULL) {
            cm_analyze_condition(a, node->as.for_stmt.cond, loop_scope);
            if (a->failed) {
                return;
            }
        }
        if (node->as.for_stmt.update != NULL) {
            cm_analyze_expression(a, node->as.for_stmt.update, loop_scope);
            if (a->failed) {
                return;
            }
        }
        cm_analyze_loop_body(a, (CmAstNode *)(uintptr_t)node,
                             node->as.for_stmt.body, loop_scope, result);
        break;
    }
    case CM_AST_JUMP: {
        if (a->loop_count == 0u) {
            const char *kw = (node->as.jump.kind == CM_JUMP_BREAK) ? "break" : "continue";
            cm_analyzer_fail(a, CM_DIAG_CONTROL_FLOW_ERROR, node->span, NULL,
                             "%s is only valid inside a loop", kw);
            return;
        }
        a->model->jump_target[node->id] = a->loops[a->loop_count - 1u];
        break;
    }
    case CM_AST_RETURN: {
        const CmAstNode *expr = node->as.ret.expr;
        if (result == CM_CAT_VOID) {
            if (expr != NULL) {
                cm_analyzer_fail(a, CM_DIAG_RETURN_ERROR, node->span, NULL,
                                 "void function requires return without an expression");
            }
        } else if (expr == NULL) {
            cm_analyzer_fail(a, CM_DIAG_RETURN_ERROR, node->span, NULL,
                             "int function requires a return expression");
        } else {
            cm_analyze_expression(a, expr, scope);
            if (!a->failed) {
                cm_require_int(a, expr, "return value", CM_DIAG_RETURN_ERROR);
            }
        }
        break;
    }
    default:
        cm_analyzer_internal(a, node->span, "unhandled statement node kind");
        break;
    }
}

static void cm_analyze_function(CmAnalyzer *a, CmAstNode *node) {
    if (!cm_check_node_id(a, node)) {
        return;
    }
    const CmAstNode *name = node->as.function.name;
    CmSignature sig = {node->as.function.return_type, node->as.function.param_count};
    if (sig.arity > CM_MAX_PARAMS) {
        cm_analyzer_fail(a, CM_DIAG_CALL_ERROR,
                         node->as.function.params[CM_MAX_PARAMS]->span, NULL,
                         "functions may have at most six parameters");
        return;
    }
    if (strcmp(name->as.name.spelling, "main") == 0 &&
        (sig.result != CM_CAT_INT || sig.arity != 0u)) {
        cm_analyzer_fail(a, CM_DIAG_TYPE_ERROR, name->span, NULL,
                         "main must have signature int main(void)");
        return;
    }

    CmSymbol *sym = cm_find_local(a, a->file_scope, name->as.name.spelling);
    if (!sym) {
        sym = cm_new_symbol(a, name, CM_SYM_FUNCTION, node->as.function.return_type,
                            a->file_scope, true, sig);
        if (!sym) {
            return;
        }
    } else if (sym->signature.result != sig.result || sym->signature.arity != sig.arity) {
        char got_buf[64];
        char exp_buf[64];
        cm_format_signature(sig, got_buf, sizeof(got_buf));
        cm_format_signature(sym->signature, exp_buf, sizeof(exp_buf));
        cm_analyzer_fail(a, CM_DIAG_TYPE_ERROR, name->span, &sym->span,
                         "conflicting signature for '%s': %s, expected %s",
                         name->as.name.spelling, got_buf, exp_buf);
        return;
    }

    if (node->as.function.body != NULL && sym->definition != NULL) {
        CmSpan rel = sym->definition->as.function.name->span;
        cm_analyzer_fail(a, CM_DIAG_NAME_ERROR, name->span, &rel,
                         "duplicate definition of '%s'", name->as.name.spelling);
        return;
    }

    if (!cm_grow_array((void **)&sym->declarations, &sym->declaration_cap,
                       sym->declaration_count, sizeof(CmAstNode *), 4u)) {
        cm_analyzer_oom(a);
        return;
    }
    sym->declarations[sym->declaration_count++] = node;
    a->model->decl_symbol[node->id] = sym;

    CmScopeKind scope_kind = (node->as.function.body == NULL) ? CM_SCOPE_PROTOTYPE : CM_SCOPE_FUNCTION;
    CmScope *fn_scope = cm_new_scope(a, scope_kind, node->span, a->file_scope);
    if (!fn_scope) {
        return;
    }

    for (size_t i = 0u; i < node->as.function.param_count; i++) {
        const CmAstNode *param = node->as.function.params[i];
        if (param->as.param.name != NULL) {
            cm_analyze_variable(a, param, param->as.param.name, CM_SYM_PARAMETER, fn_scope);
            if (a->failed) {
                return;
            }
        }
    }

    if (node->as.function.body == NULL) {
        return;
    }

    sym->definition = node;
    cm_analyze_block(a, node->as.function.body, fn_scope, node->as.function.return_type);
    if (a->failed) {
        return;
    }

    if (node->as.function.return_type == CM_CAT_INT) {
        const CmAstNode *body = node->as.function.body;
        const CmAstNode *final_item = (body->as.block.item_count > 0u)
                                          ? body->as.block.items[body->as.block.item_count - 1u]
                                          : NULL;
        if (!final_item || final_item->kind != CM_AST_RETURN) {
            CmSpan err_span = final_item ? final_item->span : body->span;
            cm_analyzer_fail(a, CM_DIAG_RETURN_ERROR, err_span, NULL,
                             "int function requires an explicit final top-level return expression");
        }
    }
}

CmResult cm_analyze(const CmAstProgram *prog, CmSemanticModel *out, CmDiagList *diags) {
    if (!out) {
        return CM_ERR_INTERNAL;
    }

    memset(out, 0, sizeof(*out));
    cm_arena_init(&out->arena, 0u);

    if (!prog || !prog->root || prog->root->kind != CM_AST_PROGRAM || prog->node_count == 0u) {
        if (diags != NULL) {
            cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, "<input>", "invalid AST program");
        }
        cm_semantics_destroy(out);
        return CM_ERR_INTERNAL;
    }

    out->program = prog;
    out->node_count = prog->node_count;
    out->expr_info = cm_arena_calloc(&out->arena, prog->node_count, sizeof(CmExprInfo));
    out->decl_symbol = cm_arena_calloc(&out->arena, prog->node_count, sizeof(CmSymbol *));
    out->ref_by_node = cm_arena_calloc(&out->arena, prog->node_count, sizeof(CmReference *));
    out->jump_target = cm_arena_calloc(&out->arena, prog->node_count, sizeof(CmAstNode *));
    if (!out->expr_info || !out->decl_symbol || !out->ref_by_node || !out->jump_target) {
        if (diags != NULL) {
            cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, prog->root->span.path,
                                "available memory exhausted");
        }
        cm_semantics_destroy(out);
        return CM_ERR_OOM;
    }

    CmAnalyzer a;
    memset(&a, 0, sizeof(a));
    a.model = out;
    a.diags = diags;
    a.result = CM_OK;
    a.file_scope = cm_new_scope(&a, CM_SCOPE_FILE, prog->root->span, NULL);

    if (!a.failed) {
        const CmAstNode *root = prog->root;
        for (size_t i = 0u; i < root->as.program.function_count; i++) {
            cm_analyze_function(&a, root->as.program.functions[i]);
            if (a.failed) {
                break;
            }
        }
    }

    if (!a.failed) {
        CmSymbol *main_sym = cm_find_local(&a, a.file_scope, "main");
        if (!main_sym || main_sym->definition == NULL) {
            CmSpan err_span = main_sym ? main_sym->span : prog->root->span;
            cm_analyzer_fail(&a, CM_DIAG_NAME_ERROR, err_span, NULL,
                             "missing definition of int main(void)");
        }
    }

    if (!a.failed) {
        for (size_t i = 0u; i < a.file_scope->binding_count; i++) {
            CmSymbol *sym = a.file_scope->bindings[i];
            if (sym && sym->definition == NULL) {
                cm_analyzer_fail(&a, CM_DIAG_NAME_ERROR, sym->span, NULL,
                                 "function '%s' has no definition", sym->name);
                break;
            }
        }
    }

    free(a.loops);
    free(a.work);
    free(a.sym_table);

    if (a.failed) {
        cm_semantics_destroy(out);
        return a.result;
    }
    return CM_OK;
}
