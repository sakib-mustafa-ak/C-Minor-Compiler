#include "semantics.h"
#include "symbols.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

typedef struct CmForSpan {
    size_t start_offset;
    size_t end_offset;
    const char *path;
} CmForSpan;

typedef struct CmForSpanVec {
    CmForSpan *items;
    size_t count;
    size_t cap;
} CmForSpanVec;

typedef struct CmAstWalkStack {
    const CmAstNode **items;
    size_t count;
    size_t cap;
} CmAstWalkStack;

static bool cm_walk_push(CmAstWalkStack *st, const CmAstNode *node) {
    if (!node) {
        return true;
    }
    if (st->count == st->cap) {
        size_t next_cap = (st->cap == 0u) ? 64u : (st->cap * 2u);
        size_t bytes = 0u;
        if (next_cap < st->cap || !cm_checked_mul(next_cap, sizeof(const CmAstNode *), &bytes)) {
            return false;
        }
        const CmAstNode **next_items = realloc(st->items, bytes);
        if (!next_items) {
            return false;
        }
        st->items = next_items;
        st->cap = next_cap;
    }
    st->items[st->count++] = node;
    return true;
}

static bool cm_for_span_push(CmForSpanVec *vec, CmSpan span) {
    if (vec->count == vec->cap) {
        size_t next_cap = (vec->cap == 0u) ? 16u : (vec->cap * 2u);
        size_t bytes = 0u;
        if (next_cap < vec->cap || !cm_checked_mul(next_cap, sizeof(CmForSpan), &bytes)) {
            return false;
        }
        CmForSpan *next_items = realloc(vec->items, bytes);
        if (!next_items) {
            return false;
        }
        vec->items = next_items;
        vec->cap = next_cap;
    }
    CmForSpan entry;
    entry.start_offset = span.start.offset;
    entry.end_offset = span.end.offset;
    entry.path = span.path;
    vec->items[vec->count++] = entry;
    return true;
}

static int cm_cmp_for_span(const void *a, const void *b) {
    const CmForSpan *sa = (const CmForSpan *)a;
    const CmForSpan *sb = (const CmForSpan *)b;
    if (sa->start_offset < sb->start_offset) {
        return -1;
    }
    if (sa->start_offset > sb->start_offset) {
        return 1;
    }
    if (sa->end_offset < sb->end_offset) {
        return -1;
    }
    if (sa->end_offset > sb->end_offset) {
        return 1;
    }
    return 0;
}

static bool cm_collect_for_spans(const CmAstProgram *program, CmForSpanVec *out) {
    if (!program || !program->root) {
        return true;
    }

    CmAstWalkStack stack = {NULL, 0u, 0u};
    bool ok = cm_walk_push(&stack, program->root);
    while (ok && stack.count > 0u) {
        const CmAstNode *n = stack.items[--stack.count];
        switch (n->kind) {
        case CM_AST_PROGRAM:
            for (size_t i = n->as.program.function_count; i > 0u; i--) {
                if (!cm_walk_push(&stack, n->as.program.functions[i - 1u])) {
                    ok = false;
                    break;
                }
            }
            break;
        case CM_AST_FUNCTION:
            ok = cm_walk_push(&stack, n->as.function.body);
            break;
        case CM_AST_BLOCK:
            for (size_t i = n->as.block.item_count; i > 0u; i--) {
                const CmAstNode *item = n->as.block.items[i - 1u];
                if (item && item->kind != CM_AST_LOCAL) {
                    if (!cm_walk_push(&stack, item)) {
                        ok = false;
                        break;
                    }
                }
            }
            break;
        case CM_AST_IF:
            ok = cm_walk_push(&stack, n->as.if_stmt.else_branch) &&
                 cm_walk_push(&stack, n->as.if_stmt.then_branch);
            break;
        case CM_AST_WHILE:
            ok = cm_walk_push(&stack, n->as.while_stmt.body);
            break;
        case CM_AST_FOR:
            ok = cm_for_span_push(out, n->span) &&
                 cm_walk_push(&stack, n->as.for_stmt.body);
            break;
        default:
            break;
        }
    }

    free(stack.items);
    if (ok && out->count > 1u) {
        qsort(out->items, out->count, sizeof(CmForSpan), cm_cmp_for_span);
    }
    return ok;
}

static bool cm_is_for_scope(const CmScope *scope, const CmForSpanVec *for_spans) {
    if (!scope || scope->kind != CM_SCOPE_BLOCK || !for_spans || for_spans->count == 0u) {
        return false;
    }
    size_t lo = 0u;
    size_t hi = for_spans->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        const CmForSpan *cand = &for_spans->items[mid];
        if (cand->start_offset < scope->span.start.offset) {
            lo = mid + 1u;
        } else if (cand->start_offset > scope->span.start.offset) {
            hi = mid;
        } else if (cand->end_offset < scope->span.end.offset) {
            lo = mid + 1u;
        } else if (cand->end_offset > scope->span.end.offset) {
            hi = mid;
        } else {
            if (cand->path == scope->span.path) {
                return true;
            }
            if (cand->path != NULL && scope->span.path != NULL &&
                strcmp(cand->path, scope->span.path) == 0) {
                return true;
            }
            return false;
        }
    }
    return false;
}

static const char *cm_scope_kind_name(const CmScope *scope, const CmForSpanVec *for_spans) {
    switch (scope->kind) {
    case CM_SCOPE_FILE:
        return "file";
    case CM_SCOPE_PROTOTYPE:
        return "prototype";
    case CM_SCOPE_FUNCTION:
        return "function";
    case CM_SCOPE_BLOCK:
        return cm_is_for_scope(scope, for_spans) ? "for" : "block";
    }
    return "block";
}

static const char *cm_symbol_kind_name(CmSymbolKind kind) {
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

static const char *cm_category_name(CmCategory cat) {
    switch (cat) {
    case CM_CAT_INT:
        return "int";
    case CM_CAT_VOID:
        return "void";
    }
    return "int";
}

static const char *cm_ref_role_name(CmRefRole role) {
    switch (role) {
    case CM_REF_VARIABLE:
        return "variable";
    case CM_REF_CALL:
        return "call";
    }
    return "variable";
}

static const char *cm_span_path(CmSpan span) {
    return span.path ? span.path : "<input>";
}

static int cm_cmp_ref_by_offset(const void *a, const void *b) {
    const CmReference *ra = *(const CmReference *const *)a;
    const CmReference *rb = *(const CmReference *const *)b;
    size_t oa = ra->name->span.start.offset;
    size_t ob = rb->name->span.start.offset;
    if (oa < ob) {
        return -1;
    }
    if (oa > ob) {
        return 1;
    }
    if (ra->name->id < rb->name->id) {
        return -1;
    }
    if (ra->name->id > rb->name->id) {
        return 1;
    }
    return 0;
}

CmSymbol *cm_scope_lookup(const CmScope *scope, const char *name) {
    if (!name) {
        return NULL;
    }
    for (const CmScope *s = scope; s != NULL; s = s->parent) {
        for (size_t i = 0u; i < s->binding_count; i++) {
            CmSymbol *sym = s->bindings[i];
            if (sym && sym->name && strcmp(sym->name, name) == 0) {
                return sym;
            }
        }
    }
    return NULL;
}

void cm_semantics_destroy(CmSemanticModel *model) {
    if (!model) {
        return;
    }
    if (model->scopes != NULL) {
        for (size_t i = 0u; i < model->scope_count; i++) {
            if (model->scopes[i] != NULL) {
                free(model->scopes[i]->bindings);
                model->scopes[i]->bindings = NULL;
                model->scopes[i]->binding_count = 0u;
                model->scopes[i]->binding_cap = 0u;
            }
        }
        free(model->scopes);
        model->scopes = NULL;
    }
    if (model->symbols != NULL) {
        for (size_t i = 0u; i < model->symbol_count; i++) {
            if (model->symbols[i] != NULL) {
                free(model->symbols[i]->declarations);
                model->symbols[i]->declarations = NULL;
                model->symbols[i]->declaration_count = 0u;
                model->symbols[i]->declaration_cap = 0u;
            }
        }
        free(model->symbols);
        model->symbols = NULL;
    }
    free(model->references);
    model->references = NULL;

    cm_arena_destroy(&model->arena);

    model->program = NULL;
    model->scope_count = 0u;
    model->scope_cap = 0u;
    model->symbol_count = 0u;
    model->symbol_cap = 0u;
    model->reference_count = 0u;
    model->reference_cap = 0u;
    model->node_count = 0u;
    model->expr_info = NULL;
    model->decl_symbol = NULL;
    model->ref_by_node = NULL;
    model->jump_target = NULL;
}

CmResult cm_symbols_dump(const CmSemanticModel *model, CmStrBuf *out) {
    if (!model || !out) {
        return CM_ERR_INTERNAL;
    }

    CmForSpanVec for_spans = {NULL, 0u, 0u};
    const CmReference **sorted_refs = NULL;
    CmResult result = CM_OK;

    if (!cm_collect_for_spans(model->program, &for_spans)) {
        result = CM_ERR_OOM;
        goto cleanup;
    }

    if (!cm_sb_append(out, "Scopes\n")) {
        result = CM_ERR_OOM;
        goto cleanup;
    }

    for (size_t i = 0u; i < model->scope_count; i++) {
        const CmScope *scope = model->scopes[i];
        const char *kind_name = cm_scope_kind_name(scope, &for_spans);
        if (scope->parent != NULL) {
            if (!cm_sb_appendf(out, "  S%" PRIu32 " %s parent=S%" PRIu32 " at %s:%zu:%zu\n",
                               scope->identity, kind_name, scope->parent->identity,
                               cm_span_path(scope->span),
                               scope->span.start.line, scope->span.start.column)) {
                result = CM_ERR_OOM;
                goto cleanup;
            }
        } else {
            if (!cm_sb_appendf(out, "  S%" PRIu32 " %s parent=- at %s:%zu:%zu\n",
                               scope->identity, kind_name,
                               cm_span_path(scope->span),
                               scope->span.start.line, scope->span.start.column)) {
                result = CM_ERR_OOM;
                goto cleanup;
            }
        }
    }

    if (!cm_sb_append(out, "Symbols\n")) {
        result = CM_ERR_OOM;
        goto cleanup;
    }

    for (size_t i = 0u; i < model->symbol_count; i++) {
        const CmSymbol *sym = model->symbols[i];
        if (!cm_sb_appendf(out, "  #%" PRId32 " %s %s type=%s scope=S%" PRIu32 " at %s:%zu:%zu",
                           sym->identity,
                           cm_symbol_kind_name(sym->kind),
                           sym->name ? sym->name : "",
                           cm_category_name(sym->declared_type),
                           sym->scope ? sym->scope->identity : 0u,
                           cm_span_path(sym->span),
                           sym->span.start.line, sym->span.start.column)) {
            result = CM_ERR_OOM;
            goto cleanup;
        }
        if (sym->has_signature) {
            if (!cm_sb_appendf(out, " signature=%s (", cm_category_name(sym->signature.result))) {
                result = CM_ERR_OOM;
                goto cleanup;
            }
            if (sym->signature.arity == 0u) {
                if (!cm_sb_append(out, "void")) {
                    result = CM_ERR_OOM;
                    goto cleanup;
                }
            } else {
                for (size_t p = 0u; p < sym->signature.arity; p++) {
                    if (p > 0u && !cm_sb_append(out, ", ")) {
                        result = CM_ERR_OOM;
                        goto cleanup;
                    }
                    if (!cm_sb_append(out, "int")) {
                        result = CM_ERR_OOM;
                        goto cleanup;
                    }
                }
            }
            if (!cm_sb_append_char(out, ')')) {
                result = CM_ERR_OOM;
                goto cleanup;
            }
        }
        if (!cm_sb_append_char(out, '\n')) {
            result = CM_ERR_OOM;
            goto cleanup;
        }

        for (size_t d = 0u; d < sym->declaration_count; d++) {
            const CmAstNode *decl = sym->declarations[d];
            const char *role = (decl->as.function.body != NULL) ? "definition" : "prototype";
            CmSpan decl_span = decl->as.function.name ? decl->as.function.name->span : decl->span;
            if (!cm_sb_appendf(out, "    %s at %s:%zu:%zu\n",
                               role,
                               cm_span_path(decl_span),
                               decl_span.start.line, decl_span.start.column)) {
                result = CM_ERR_OOM;
                goto cleanup;
            }
        }
    }

    if (!cm_sb_append(out, "References\n")) {
        result = CM_ERR_OOM;
        goto cleanup;
    }

    if (model->reference_count > 0u) {
        size_t bytes = 0u;
        if (!cm_checked_mul(model->reference_count, sizeof(const CmReference *), &bytes)) {
            result = CM_ERR_OOM;
            goto cleanup;
        }
        sorted_refs = malloc(bytes);
        if (!sorted_refs) {
            result = CM_ERR_OOM;
            goto cleanup;
        }
        for (size_t i = 0u; i < model->reference_count; i++) {
            sorted_refs[i] = model->references[i];
        }
        qsort((void *)sorted_refs, model->reference_count, sizeof(const CmReference *),
              cm_cmp_ref_by_offset);

        for (size_t i = 0u; i < model->reference_count; i++) {
            const CmReference *ref = sorted_refs[i];
            const CmAstNode *name_node = ref->name;
            const char *spelling = (name_node && name_node->as.name.spelling)
                                       ? name_node->as.name.spelling
                                       : "";
            if (!cm_sb_appendf(out, "  %s %s scope=S%" PRIu32 " at %s:%zu:%zu -> #%" PRId32 "\n",
                               cm_ref_role_name(ref->role),
                               spelling,
                               ref->scope ? ref->scope->identity : 0u,
                               cm_span_path(name_node->span),
                               name_node->span.start.line, name_node->span.start.column,
                               ref->symbol ? ref->symbol->identity : 0)) {
                result = CM_ERR_OOM;
                goto cleanup;
            }
        }
    }

cleanup:
    free((void *)sorted_refs);
    free(for_spans.items);
    return result;
}
