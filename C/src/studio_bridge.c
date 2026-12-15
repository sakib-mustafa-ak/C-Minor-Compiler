#include "ast.h"
#include "common.h"
#include "diagnostics.h"
#include "ir.h"
#include "ir_generator.h"
#include "ir_validator.h"
#include "lexer.h"
#include "llvm_backend.h"
#include "parser.h"
#include "semantics.h"
#include "source.h"
#include "strbuf.h"
#include "symbols.h"
#include "tokens.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool cm_json_append_str_n(CmStrBuf *sb, const char *s, size_t len) {
    if (!cm_sb_append_char(sb, '"')) {
        return false;
    }
    if (s == NULL) {
        return cm_sb_append_char(sb, '"');
    }
    for (size_t i = 0u; i < len; i++) {
        unsigned char ch = (unsigned char)s[i];
        switch (ch) {
        case '"':
            if (!cm_sb_append(sb, "\\\"")) {
                return false;
            }
            break;
        case '\\':
            if (!cm_sb_append(sb, "\\\\")) {
                return false;
            }
            break;
        case '\b':
            if (!cm_sb_append(sb, "\\b")) {
                return false;
            }
            break;
        case '\f':
            if (!cm_sb_append(sb, "\\f")) {
                return false;
            }
            break;
        case '\n':
            if (!cm_sb_append(sb, "\\n")) {
                return false;
            }
            break;
        case '\r':
            if (!cm_sb_append(sb, "\\r")) {
                return false;
            }
            break;
        case '\t':
            if (!cm_sb_append(sb, "\\t")) {
                return false;
            }
            break;
        default:
            if (ch < 0x20u || ch >= 0x7fu) {
                if (!cm_sb_appendf(sb, "\\u%04x", (unsigned int)ch)) {
                    return false;
                }
            } else {
                if (!cm_sb_append_char(sb, (char)ch)) {
                    return false;
                }
            }
            break;
        }
    }
    return cm_sb_append_char(sb, '"');
}

static bool cm_json_append_cstr(CmStrBuf *sb, const char *s) {
    return cm_json_append_str_n(sb, s ? s : "", s ? strlen(s) : 0u);
}

static bool cm_json_append_pos(CmStrBuf *sb, CmPosition pos) {
    return cm_sb_appendf(sb,
                         "{\"offset\":%zu,\"line\":%zu,\"column\":%zu}",
                         pos.offset, pos.line, pos.column);
}

static bool cm_json_append_span(CmStrBuf *sb, CmSpan span) {
    if (!cm_sb_append(sb, "{\"path\":")) {
        return false;
    }
    if (!cm_json_append_cstr(sb, span.path ? span.path : "<input>")) {
        return false;
    }
    if (!cm_sb_append(sb, ",\"start\":")) {
        return false;
    }
    if (!cm_json_append_pos(sb, span.start)) {
        return false;
    }
    if (!cm_sb_append(sb, ",\"end\":")) {
        return false;
    }
    if (!cm_json_append_pos(sb, span.end)) {
        return false;
    }
    return cm_sb_append_char(sb, '}');
}

static bool cm_json_append_diagnostics(CmStrBuf *sb, const CmDiagList *diags) {
    if (!cm_sb_append_char(sb, '[')) {
        return false;
    }
    if (!diags || diags->count == 0u) {
        return cm_sb_append(sb, "{\"code\":\"INTERNAL_ERROR\",\"severity\":\"error\",\"message\":\"compilation failed\"}]");
    }
    for (size_t i = 0u; i < diags->count; i++) {
        const CmDiagnostic *d = &diags->items[i];
        if (i > 0u && !cm_sb_append_char(sb, ',')) {
            return false;
        }
        if (!cm_sb_append(sb, "{\"code\":")) {
            return false;
        }
        if (!cm_json_append_cstr(sb, cm_diag_code_name(d->code))) {
            return false;
        }
        if (!cm_sb_append(sb, ",\"severity\":\"error\",\"message\":")) {
            return false;
        }
        if (!cm_json_append_cstr(sb, d->message ? d->message : "")) {
            return false;
        }
        if (d->has_span) {
            if (!cm_sb_append(sb, ",\"span\":")) {
                return false;
            }
            if (!cm_json_append_span(sb, d->span)) {
                return false;
            }
        }
        if (!cm_sb_append_char(sb, '}')) {
            return false;
        }
    }
    return cm_sb_append_char(sb, ']');
}

static bool cm_json_append_tokens(CmStrBuf *sb, const CmTokenList *tokens) {
    if (!cm_sb_append_char(sb, '[')) {
        return false;
    }
    for (size_t i = 0u; i < tokens->count; i++) {
        const CmToken *tok = &tokens->items[i];
        if (i > 0u && !cm_sb_append_char(sb, ',')) {
            return false;
        }
        if (!cm_sb_append(sb, "{\"kind\":")) {
            return false;
        }
        if (!cm_json_append_cstr(sb, cm_token_kind_name(tok->kind))) {
            return false;
        }
        if (!cm_sb_append(sb, ",\"text\":")) {
            return false;
        }
        if (!cm_json_append_str_n(sb, tok->text ? tok->text : "", tok->text ? tok->text_len : 0u)) {
            return false;
        }
        if (!cm_sb_append(sb, ",\"span\":")) {
            return false;
        }
        if (!cm_json_append_span(sb, tok->span)) {
            return false;
        }
        if (!cm_sb_append_char(sb, '}')) {
            return false;
        }
    }
    return cm_sb_append_char(sb, ']');
}

/* ---------------- Flat AST serialization ---------------- */

typedef struct CmJsonAstPending {
    const CmAstNode *node;
    size_t parent_index;
    bool has_parent;
    const char *role;
} CmJsonAstPending;

typedef struct CmJsonAstNode {
    const char *kind;
    const char *role;
    CmSpan span;
    CmStrBuf attributes;
    size_t *children;
    size_t child_count;
    size_t child_cap;
} CmJsonAstNode;

typedef struct CmJsonAstChildSpec {
    const CmAstNode *node;
    const char *role;
} CmJsonAstChildSpec;

static const char *cm_studio_ast_kind_name(CmAstKind kind) {
    switch (kind) {
    case CM_AST_PROGRAM:
        return "Program";
    case CM_AST_FUNCTION:
        return "Function";
    case CM_AST_PARAM:
        return "Parameter";
    case CM_AST_LOCAL:
        return "Local";
    case CM_AST_BLOCK:
        return "Block";
    case CM_AST_EXPR_STMT:
        return "ExpressionStatement";
    case CM_AST_IF:
        return "If";
    case CM_AST_WHILE:
        return "While";
    case CM_AST_FOR:
        return "For";
    case CM_AST_JUMP:
        return "Jump";
    case CM_AST_RETURN:
        return "Return";
    case CM_AST_INT_LIT:
        return "Integer";
    case CM_AST_NAME:
        return "Name";
    case CM_AST_GROUP:
        return "Group";
    case CM_AST_CALL:
        return "Call";
    case CM_AST_UNARY:
        return "Unary";
    case CM_AST_BINARY:
        return "Binary";
    case CM_AST_ASSIGN:
        return "Assignment";
    }
    return "Node";
}

static const char *cm_studio_unary_op_str(CmAstUnaryOp op) {
    switch (op) {
    case CM_AST_UNOP_PLUS:
        return "+";
    case CM_AST_UNOP_MINUS:
        return "-";
    case CM_AST_UNOP_NOT:
        return "!";
    }
    return "?";
}

static const char *cm_studio_binary_op_str(CmAstBinaryOp op) {
    switch (op) {
    case CM_AST_BINOP_ADD:
        return "+";
    case CM_AST_BINOP_SUB:
        return "-";
    case CM_AST_BINOP_MUL:
        return "*";
    case CM_AST_BINOP_DIV:
        return "/";
    case CM_AST_BINOP_MOD:
        return "%";
    case CM_AST_BINOP_LT:
        return "<";
    case CM_AST_BINOP_LE:
        return "<=";
    case CM_AST_BINOP_GT:
        return ">";
    case CM_AST_BINOP_GE:
        return ">=";
    case CM_AST_BINOP_EQ:
        return "==";
    case CM_AST_BINOP_NE:
        return "!=";
    case CM_AST_BINOP_AND:
        return "&&";
    case CM_AST_BINOP_OR:
        return "||";
    }
    return "?";
}

static bool cm_attr_append_null(CmStrBuf *attrs, bool *first, const char *key) {
    if (!*first && !cm_sb_append_char(attrs, ',')) {
        return false;
    }
    *first = false;
    return cm_json_append_cstr(attrs, key) && cm_sb_append(attrs, ":null");
}

static bool cm_attr_append_str(CmStrBuf *attrs, bool *first, const char *key, const char *val, size_t len) {
    if (!*first && !cm_sb_append_char(attrs, ',')) {
        return false;
    }
    *first = false;
    return cm_json_append_cstr(attrs, key) && cm_sb_append_char(attrs, ':') && cm_json_append_str_n(attrs, val, len);
}

static bool cm_attr_append_cstr(CmStrBuf *attrs, bool *first, const char *key, const char *val) {
    return cm_attr_append_str(attrs, first, key, val ? val : "", val ? strlen(val) : 0u);
}

static bool cm_attr_append_int(CmStrBuf *attrs, bool *first, const char *key, int32_t val) {
    if (!*first && !cm_sb_append_char(attrs, ',')) {
        return false;
    }
    *first = false;
    return cm_json_append_cstr(attrs, key) && cm_sb_appendf(attrs, ":%" PRId32, val);
}

static bool cm_push_ast_pending(CmJsonAstPending **stack,
                                size_t *count,
                                size_t *cap,
                                const CmAstNode *node,
                                bool has_parent,
                                size_t parent_index,
                                const char *role) {
    if (*count == *cap) {
        size_t next_cap = (*cap == 0u) ? 64u : (*cap * 2u);
        size_t bytes = 0u;
        if (next_cap < *cap || !cm_checked_mul(next_cap, sizeof(CmJsonAstPending), &bytes)) {
            return false;
        }
        CmJsonAstPending *next = realloc(*stack, bytes);
        if (!next) {
            return false;
        }
        *stack = next;
        *cap = next_cap;
    }
    CmJsonAstPending *item = &(*stack)[(*count)++];
    item->node = node;
    item->has_parent = has_parent;
    item->parent_index = parent_index;
    item->role = role;
    return true;
}

static bool cm_push_child_spec(CmJsonAstChildSpec **buf,
                               size_t *count,
                               size_t *cap,
                               const CmAstNode *node,
                               const char *role) {
    if (!node) {
        return true;
    }
    if (*count == *cap) {
        size_t next_cap = (*cap == 0u) ? 16u : (*cap * 2u);
        size_t bytes = 0u;
        if (next_cap < *cap || !cm_checked_mul(next_cap, sizeof(CmJsonAstChildSpec), &bytes)) {
            return false;
        }
        CmJsonAstChildSpec *next = realloc(*buf, bytes);
        if (!next) {
            return false;
        }
        *buf = next;
        *cap = next_cap;
    }
    (*buf)[*count].node = node;
    (*buf)[*count].role = role;
    (*count)++;
    return true;
}

static bool cm_ast_node_add_child(CmJsonAstNode *parent, size_t child_index) {
    if (parent->child_count == parent->child_cap) {
        size_t next_cap = (parent->child_cap == 0u) ? 4u : (parent->child_cap * 2u);
        size_t bytes = 0u;
        if (next_cap < parent->child_cap || !cm_checked_mul(next_cap, sizeof(size_t), &bytes)) {
            return false;
        }
        size_t *next = realloc(parent->children, bytes);
        if (!next) {
            return false;
        }
        parent->children = next;
        parent->child_cap = next_cap;
    }
    parent->children[parent->child_count++] = child_index;
    return true;
}

static bool cm_json_append_ast(CmStrBuf *sb, const CmAstProgram *prog) {
    if (!prog || !prog->root) {
        return cm_sb_append(sb, "[]");
    }

    CmJsonAstNode *nodes = NULL;
    size_t node_count = 0u;
    size_t node_cap = 0u;

    CmJsonAstPending *pending = NULL;
    size_t pending_count = 0u;
    size_t pending_cap = 0u;

    CmJsonAstChildSpec *specs = NULL;
    size_t spec_cap = 0u;

    bool ok = cm_push_ast_pending(&pending, &pending_count, &pending_cap, prog->root, false, 0u, "");

    while (ok && pending_count > 0u) {
        CmJsonAstPending item = pending[--pending_count];
        size_t index = node_count;
        if (item.has_parent) {
            if (!cm_ast_node_add_child(&nodes[item.parent_index], index)) {
                ok = false;
                break;
            }
        }

        if (node_count == node_cap) {
            size_t next_cap = (node_cap == 0u) ? 64u : (node_cap * 2u);
            size_t bytes = 0u;
            if (next_cap < node_cap || !cm_checked_mul(next_cap, sizeof(CmJsonAstNode), &bytes)) {
                ok = false;
                break;
            }
            CmJsonAstNode *next = realloc(nodes, bytes);
            if (!next) {
                ok = false;
                break;
            }
            nodes = next;
            node_cap = next_cap;
        }

        CmJsonAstNode *dst = &nodes[node_count++];
        memset(dst, 0, sizeof(*dst));
        dst->kind = cm_studio_ast_kind_name(item.node->kind);
        dst->role = item.role ? item.role : "";
        dst->span = item.node->span;
        cm_sb_init(&dst->attributes);

        bool first_attr = true;
        size_t spec_count = 0u;

        ok = cm_sb_append_char(&dst->attributes, '{');
        if (!ok) {
            break;
        }

        const CmAstNode *n = item.node;
        switch (n->kind) {
        case CM_AST_PROGRAM:
            for (size_t i = 0u; i < n->as.program.function_count && ok; i++) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap,
                                        n->as.program.functions[i], "functions");
            }
            break;
        case CM_AST_FUNCTION:
            ok = cm_attr_append_cstr(&dst->attributes, &first_attr, "return_type",
                                     n->as.function.return_type == CM_CAT_VOID ? "void" : "int") &&
                 cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.function.name, "name");
            for (size_t i = 0u; i < n->as.function.param_count && ok; i++) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap,
                                        n->as.function.params[i], "parameters");
            }
            if (ok) {
                if (n->as.function.body) {
                    ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.function.body, "body");
                } else {
                    ok = cm_attr_append_null(&dst->attributes, &first_attr, "body");
                }
            }
            break;
        case CM_AST_PARAM:
            if (n->as.param.name) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.param.name, "name");
            } else {
                ok = cm_attr_append_null(&dst->attributes, &first_attr, "name");
            }
            break;
        case CM_AST_LOCAL:
            ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.local.name, "name");
            if (ok) {
                if (n->as.local.init) {
                    ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.local.init, "initializer");
                } else {
                    ok = cm_attr_append_null(&dst->attributes, &first_attr, "initializer");
                }
            }
            break;
        case CM_AST_BLOCK:
            for (size_t i = 0u; i < n->as.block.item_count && ok; i++) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.block.items[i], "items");
            }
            break;
        case CM_AST_EXPR_STMT:
            if (n->as.expr_stmt.expr) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.expr_stmt.expr, "expression");
            } else {
                ok = cm_attr_append_null(&dst->attributes, &first_attr, "expression");
            }
            break;
        case CM_AST_IF:
            ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.if_stmt.cond, "condition") &&
                 cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.if_stmt.then_branch, "then_branch");
            if (ok) {
                if (n->as.if_stmt.else_branch) {
                    ok = cm_push_child_spec(&specs, &spec_count, &spec_cap,
                                            n->as.if_stmt.else_branch, "else_branch");
                } else {
                    ok = cm_attr_append_null(&dst->attributes, &first_attr, "else_branch");
                }
            }
            break;
        case CM_AST_WHILE:
            ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.while_stmt.cond, "condition") &&
                 cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.while_stmt.body, "body");
            break;
        case CM_AST_FOR:
            if (n->as.for_stmt.init) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.for_stmt.init, "initializer");
            } else {
                ok = cm_attr_append_null(&dst->attributes, &first_attr, "initializer");
            }
            if (ok) {
                if (n->as.for_stmt.cond) {
                    ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.for_stmt.cond, "condition");
                } else {
                    ok = cm_attr_append_null(&dst->attributes, &first_attr, "condition");
                }
            }
            if (ok) {
                if (n->as.for_stmt.update) {
                    ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.for_stmt.update, "update");
                } else {
                    ok = cm_attr_append_null(&dst->attributes, &first_attr, "update");
                }
            }
            if (ok) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.for_stmt.body, "body");
            }
            break;
        case CM_AST_JUMP:
            ok = cm_attr_append_cstr(&dst->attributes, &first_attr, "kind",
                                     n->as.jump.kind == CM_JUMP_CONTINUE ? "continue" : "break");
            break;
        case CM_AST_RETURN:
            if (n->as.ret.expr) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.ret.expr, "expression");
            } else {
                ok = cm_attr_append_null(&dst->attributes, &first_attr, "expression");
            }
            break;
        case CM_AST_INT_LIT:
            ok = cm_attr_append_int(&dst->attributes, &first_attr, "value", n->as.int_lit.value);
            break;
        case CM_AST_NAME:
            ok = cm_attr_append_str(&dst->attributes, &first_attr, "spelling",
                                    n->as.name.spelling ? n->as.name.spelling : "",
                                    n->as.name.spelling ? n->as.name.spelling_len : 0u);
            break;
        case CM_AST_GROUP:
            ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.group.expr, "expression");
            break;
        case CM_AST_CALL:
            ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.call.callee, "callee");
            for (size_t i = 0u; i < n->as.call.arg_count && ok; i++) {
                ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.call.args[i], "arguments");
            }
            break;
        case CM_AST_UNARY:
            ok = cm_attr_append_cstr(&dst->attributes, &first_attr, "operator",
                                     cm_studio_unary_op_str(n->as.unary.op)) &&
                 cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.unary.operand, "operand");
            break;
        case CM_AST_BINARY:
            ok = cm_attr_append_cstr(&dst->attributes, &first_attr, "operator",
                                     cm_studio_binary_op_str(n->as.binary.op)) &&
                 cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.binary.left, "left") &&
                 cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.binary.right, "right");
            break;
        case CM_AST_ASSIGN:
            ok = cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.assign.target, "target") &&
                 cm_push_child_spec(&specs, &spec_count, &spec_cap, n->as.assign.value, "value");
            break;
        }

        if (ok) {
            ok = cm_sb_append_char(&dst->attributes, '}');
        }

        for (size_t i = spec_count; i > 0u && ok; i--) {
            ok = cm_push_ast_pending(&pending, &pending_count, &pending_cap,
                                     specs[i - 1u].node, true, index, specs[i - 1u].role);
        }
    }

    if (ok) {
        ok = cm_sb_append_char(sb, '[');
        for (size_t i = 0u; i < node_count && ok; i++) {
            const CmJsonAstNode *node = &nodes[i];
            if (i > 0u && !cm_sb_append_char(sb, ',')) {
                ok = false;
                break;
            }
            ok = cm_sb_append(sb, "{\"kind\":") &&
                 cm_json_append_cstr(sb, node->kind) &&
                 cm_sb_append(sb, ",\"role\":") &&
                 cm_json_append_cstr(sb, node->role) &&
                 cm_sb_append(sb, ",\"span\":") &&
                 cm_json_append_span(sb, node->span) &&
                 cm_sb_append(sb, ",\"attributes\":") &&
                 cm_sb_append(sb, cm_sb_cstr(&node->attributes)) &&
                 cm_sb_append(sb, ",\"children\":[");
            for (size_t c = 0u; c < node->child_count && ok; c++) {
                if (c > 0u && !cm_sb_append_char(sb, ',')) {
                    ok = false;
                    break;
                }
                ok = cm_sb_appendf(sb, "%zu", node->children[c]);
            }
            if (ok) {
                ok = cm_sb_append(sb, "]}");
            }
        }
        if (ok) {
            ok = cm_sb_append_char(sb, ']');
        }
    }

    for (size_t i = 0u; i < node_count; i++) {
        cm_sb_destroy(&nodes[i].attributes);
        free(nodes[i].children);
    }
    free(nodes);
    free(pending);
    free(specs);
    return ok;
}

/* ---------------- Semantic JSON serialization ---------------- */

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

static bool cm_studio_walk_push(const CmAstNode ***stack, size_t *count, size_t *cap, const CmAstNode *n) {
    if (!n) {
        return true;
    }
    if (*count == *cap) {
        size_t next_cap = (*cap == 0u) ? 64u : (*cap * 2u);
        size_t bytes = 0u;
        if (next_cap < *cap || !cm_checked_mul(next_cap, sizeof(const CmAstNode *), &bytes)) {
            return false;
        }
        const CmAstNode **next = realloc((void *)*stack, bytes);
        if (!next) {
            return false;
        }
        *stack = next;
        *cap = next_cap;
    }
    (*stack)[(*count)++] = n;
    return true;
}

static bool cm_studio_for_span_push(CmForSpanVec *vec, CmSpan span) {
    if (vec->count == vec->cap) {
        size_t next_cap = (vec->cap == 0u) ? 16u : (vec->cap * 2u);
        size_t bytes = 0u;
        if (next_cap < vec->cap || !cm_checked_mul(next_cap, sizeof(CmForSpan), &bytes)) {
            return false;
        }
        CmForSpan *next = realloc(vec->items, bytes);
        if (!next) {
            return false;
        }
        vec->items = next;
        vec->cap = next_cap;
    }
    vec->items[vec->count].start_offset = span.start.offset;
    vec->items[vec->count].end_offset = span.end.offset;
    vec->items[vec->count].path = span.path;
    vec->count++;
    return true;
}

static int cm_studio_cmp_for_span(const void *a, const void *b) {
    const CmForSpan *sa = (const CmForSpan *)a;
    const CmForSpan *sb = (const CmForSpan *)b;
    if (sa->start_offset != sb->start_offset) {
        return (sa->start_offset < sb->start_offset) ? -1 : 1;
    }
    if (sa->end_offset != sb->end_offset) {
        return (sa->end_offset < sb->end_offset) ? -1 : 1;
    }
    return 0;
}

static bool cm_studio_collect_for_spans(const CmAstProgram *program, CmForSpanVec *out) {
    if (!program || !program->root) {
        return true;
    }
    const CmAstNode **stack = NULL;
    size_t count = 0u;
    size_t cap = 0u;
    bool ok = cm_studio_walk_push(&stack, &count, &cap, program->root);
    while (ok && count > 0u) {
        const CmAstNode *n = stack[--count];
        switch (n->kind) {
        case CM_AST_PROGRAM:
            for (size_t i = n->as.program.function_count; i > 0u && ok; i--) {
                ok = cm_studio_walk_push(&stack, &count, &cap, n->as.program.functions[i - 1u]);
            }
            break;
        case CM_AST_FUNCTION:
            ok = cm_studio_walk_push(&stack, &count, &cap, n->as.function.body);
            break;
        case CM_AST_BLOCK:
            for (size_t i = n->as.block.item_count; i > 0u && ok; i--) {
                const CmAstNode *item = n->as.block.items[i - 1u];
                if (item && item->kind != CM_AST_LOCAL) {
                    ok = cm_studio_walk_push(&stack, &count, &cap, item);
                }
            }
            break;
        case CM_AST_IF:
            ok = cm_studio_walk_push(&stack, &count, &cap, n->as.if_stmt.else_branch) &&
                 cm_studio_walk_push(&stack, &count, &cap, n->as.if_stmt.then_branch);
            break;
        case CM_AST_WHILE:
            ok = cm_studio_walk_push(&stack, &count, &cap, n->as.while_stmt.body);
            break;
        case CM_AST_FOR:
            ok = cm_studio_for_span_push(out, n->span) &&
                 cm_studio_walk_push(&stack, &count, &cap, n->as.for_stmt.body);
            break;
        default:
            break;
        }
    }
    free((void *)stack);
    if (ok && out->count > 1u) {
        qsort(out->items, out->count, sizeof(CmForSpan), cm_studio_cmp_for_span);
    }
    return ok;
}

static bool cm_studio_is_for_scope(const CmScope *scope, const CmForSpanVec *for_spans) {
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
            if (cand->path && scope->span.path && strcmp(cand->path, scope->span.path) == 0) {
                return true;
            }
            return false;
        }
    }
    return false;
}

static const char *cm_studio_scope_kind(const CmScope *scope, const CmForSpanVec *for_spans) {
    switch (scope->kind) {
    case CM_SCOPE_FILE:
        return "file";
    case CM_SCOPE_PROTOTYPE:
        return "prototype";
    case CM_SCOPE_FUNCTION:
        return "function";
    case CM_SCOPE_BLOCK:
        return cm_studio_is_for_scope(scope, for_spans) ? "for" : "block";
    }
    return "block";
}

static const char *cm_studio_symbol_kind(CmSymbolKind kind) {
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

static const char *cm_studio_cat(CmCategory cat) {
    return (cat == CM_CAT_VOID) ? "void" : "int";
}

static const char *cm_studio_ref_role(CmRefRole role) {
    return (role == CM_REF_CALL) ? "call" : "variable";
}

static int cm_studio_cmp_ref(const void *a, const void *b) {
    const CmReference *ra = *(const CmReference *const *)a;
    const CmReference *rb = *(const CmReference *const *)b;
    int32_t ida = ra->symbol ? ra->symbol->identity : 0;
    int32_t idb = rb->symbol ? rb->symbol->identity : 0;
    if (ida != idb) {
        return (ida < idb) ? -1 : 1;
    }
    size_t oa = ra->name ? ra->name->span.start.offset : 0u;
    size_t ob = rb->name ? rb->name->span.start.offset : 0u;
    if (oa != ob) {
        return (oa < ob) ? -1 : 1;
    }
    uint32_t na = ra->name ? ra->name->id : 0u;
    uint32_t nb = rb->name ? rb->name->id : 0u;
    if (na != nb) {
        return (na < nb) ? -1 : 1;
    }
    return 0;
}

static size_t cm_studio_find_first_ref(const CmReference *const *refs, size_t count, int32_t sym_id) {
    size_t lo = 0u;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        int32_t mid_id = refs[mid]->symbol ? refs[mid]->symbol->identity : 0;
        if (mid_id < sym_id) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static bool cm_json_append_semantic(CmStrBuf *sb, const CmSemanticModel *model) {
    CmForSpanVec for_spans = {NULL, 0u, 0u};
    const CmReference **sorted_refs = NULL;
    CmStrBuf sig_buf;
    cm_sb_init(&sig_buf);

    bool ok = cm_studio_collect_for_spans(model->program, &for_spans);
    if (ok && model->reference_count > 0u) {
        size_t bytes = 0u;
        if (!cm_checked_mul(model->reference_count, sizeof(const CmReference *), &bytes)) {
            ok = false;
        } else {
            sorted_refs = malloc(bytes);
            if (!sorted_refs) {
                ok = false;
            } else {
                for (size_t i = 0u; i < model->reference_count; i++) {
                    sorted_refs[i] = model->references[i];
                }
                qsort((void *)sorted_refs, model->reference_count, sizeof(const CmReference *),
                      cm_studio_cmp_ref);
            }
        }
    }

    if (ok) {
        ok = cm_sb_append(sb, "{\"scopes\":[");
    }
    for (size_t i = 0u; i < model->scope_count && ok; i++) {
        const CmScope *s = model->scopes[i];
        if (i > 0u && !cm_sb_append_char(sb, ',')) {
            ok = false;
            break;
        }
        ok = cm_sb_appendf(sb, "{\"id\":%" PRIu32 ",\"kind\":", s->identity) &&
             cm_json_append_cstr(sb, cm_studio_scope_kind(s, &for_spans)) &&
             cm_sb_append(sb, ",\"parent\":");
        if (ok) {
            if (s->parent) {
                ok = cm_sb_appendf(sb, "%" PRIu32, s->parent->identity);
            } else {
                ok = cm_sb_append(sb, "null");
            }
        }
        if (ok) {
            ok = cm_sb_append(sb, ",\"span\":") &&
                 cm_json_append_span(sb, s->span) &&
                 cm_sb_append_char(sb, '}');
        }
    }

    if (ok) {
        ok = cm_sb_append(sb, "],\"symbols\":[");
    }

    for (size_t i = 0u; i < model->symbol_count && ok; i++) {
        const CmSymbol *sym = model->symbols[i];
        if (i > 0u && !cm_sb_append_char(sb, ',')) {
            ok = false;
            break;
        }
        sig_buf.len = 0u;
        if (sig_buf.data) {
            sig_buf.data[0] = '\0';
        }
        if (sym->has_signature) {
            ok = cm_sb_appendf(&sig_buf, "%s (", cm_studio_cat(sym->signature.result));
            if (ok && sym->signature.arity == 0u) {
                ok = cm_sb_append(&sig_buf, "void");
            } else {
                for (size_t p = 0u; p < sym->signature.arity && ok; p++) {
                    if (p > 0u) {
                        ok = cm_sb_append(&sig_buf, ", ");
                    }
                    if (ok) {
                        ok = cm_sb_append(&sig_buf, "int");
                    }
                }
            }
            if (ok) {
                ok = cm_sb_append_char(&sig_buf, ')');
            }
        }
        if (!ok) {
            break;
        }

        ok = cm_sb_appendf(sb, "{\"id\":%" PRId32 ",\"name\":", sym->identity) &&
             cm_json_append_cstr(sb, sym->name ? sym->name : "") &&
             cm_sb_append(sb, ",\"kind\":") &&
             cm_json_append_cstr(sb, cm_studio_symbol_kind(sym->kind)) &&
             cm_sb_append(sb, ",\"type\":") &&
             cm_json_append_cstr(sb, cm_studio_cat(sym->declared_type)) &&
             cm_sb_append(sb, ",\"signature\":") &&
             cm_json_append_cstr(sb, cm_sb_cstr(&sig_buf)) &&
             cm_sb_appendf(sb, ",\"scope\":%" PRIu32 ",\"span\":",
                           sym->scope ? sym->scope->identity : 0u) &&
             cm_json_append_span(sb, sym->span) &&
             cm_sb_append(sb, ",\"declarations\":[");

        for (size_t d = 0u; d < sym->declaration_count && ok; d++) {
            const CmAstNode *decl = sym->declarations[d];
            CmSpan dspan = (decl && decl->as.function.name) ? decl->as.function.name->span : decl->span;
            if (d > 0u && !cm_sb_append_char(sb, ',')) {
                ok = false;
                break;
            }
            ok = cm_json_append_span(sb, dspan);
        }

        if (ok) {
            ok = cm_sb_append(sb, "],\"references\":[");
        }
        if (ok && sorted_refs) {
            size_t r = cm_studio_find_first_ref(sorted_refs, model->reference_count, sym->identity);
            bool first_ref = true;
            while (r < model->reference_count && ok) {
                const CmReference *ref = sorted_refs[r];
                int32_t rid = ref->symbol ? ref->symbol->identity : 0;
                if (rid != sym->identity) {
                    break;
                }
                if (!first_ref && !cm_sb_append_char(sb, ',')) {
                    ok = false;
                    break;
                }
                first_ref = false;
                ok = cm_sb_append(sb, "{\"role\":") &&
                     cm_json_append_cstr(sb, cm_studio_ref_role(ref->role)) &&
                     cm_sb_appendf(sb, ",\"scope\":%" PRIu32 ",\"span\":",
                                   ref->scope ? ref->scope->identity : 0u) &&
                     cm_json_append_span(sb, ref->name->span) &&
                     cm_sb_append_char(sb, '}');
                r++;
            }
        }
        if (ok) {
            ok = cm_sb_append(sb, "]}");
        }
    }

    if (ok) {
        ok = cm_sb_append(sb, "]}");
    }

    cm_sb_destroy(&sig_buf);
    free((void *)sorted_refs);
    free(for_spans.items);
    return ok;
}

/* ---------------- IR JSON serialization ---------------- */

static bool cm_studio_append_slot(CmStrBuf *out, int32_t identity) {
    if (identity > 0) {
        return cm_sb_appendf(out, "v%" PRId32, identity);
    }
    uint32_t mag = (uint32_t)0 - (uint32_t)identity;
    return cm_sb_appendf(out, "merge%" PRIu32, mag);
}

static bool cm_studio_append_operand(CmStrBuf *out, CmIrOperand op) {
    if (op.kind == CM_IR_OP_CONSTANT) {
        return cm_sb_appendf(out, "%" PRId32, op.as.constant);
    }
    return cm_sb_appendf(out, "t%" PRIu32, op.as.temp_id);
}

static bool cm_studio_format_inst(CmStrBuf *out, const CmIrInst *inst) {
    switch (inst->kind) {
    case CM_IR_INST_READ:
        return cm_sb_appendf(out, "t%" PRIu32 " = read ", inst->as.read.result_temp) &&
               cm_studio_append_slot(out, inst->as.read.slot);
    case CM_IR_INST_WRITE:
        return cm_sb_append(out, "write ") &&
               cm_studio_append_slot(out, inst->as.write.slot) &&
               cm_sb_append(out, ", ") &&
               cm_studio_append_operand(out, inst->as.write.value);
    case CM_IR_INST_UNARY: {
        const char *op = cm_ir_unary_op_str(inst->as.unary.op);
        return op != NULL &&
               cm_sb_appendf(out, "t%" PRIu32 " = %s ", inst->as.unary.result_temp, op) &&
               cm_studio_append_operand(out, inst->as.unary.operand);
    }
    case CM_IR_INST_BINARY: {
        const char *op = cm_ir_binary_op_str(inst->as.binary.op);
        return op != NULL &&
               cm_sb_appendf(out, "t%" PRIu32 " = ", inst->as.binary.result_temp) &&
               cm_studio_append_operand(out, inst->as.binary.left) &&
               cm_sb_appendf(out, " %s ", op) &&
               cm_studio_append_operand(out, inst->as.binary.right);
    }
    case CM_IR_INST_CALL:
        if (inst->as.call.has_result &&
            !cm_sb_appendf(out, "t%" PRIu32 " = ", inst->as.call.result_temp)) {
            return false;
        }
        if (!cm_sb_appendf(out, "call #%" PRId32 "(", inst->as.call.function_id)) {
            return false;
        }
        for (size_t i = 0u; i < inst->as.call.arg_count; i++) {
            if (i > 0u && !cm_sb_append(out, ", ")) {
                return false;
            }
            if (!cm_studio_append_operand(out, inst->as.call.args[i])) {
                return false;
            }
        }
        return cm_sb_append_char(out, ')');
    }
    return false;
}

static bool cm_studio_format_term(CmStrBuf *out, const CmIrTerm *term) {
    switch (term->kind) {
    case CM_IR_TERM_JUMP:
        return term->as.jump.target && cm_sb_appendf(out, "jump %s", term->as.jump.target);
    case CM_IR_TERM_BRANCH:
        return term->as.branch.nonzero && term->as.branch.zero &&
               cm_sb_append(out, "branch ") &&
               cm_studio_append_operand(out, term->as.branch.cond) &&
               cm_sb_appendf(out, " ? %s : %s", term->as.branch.nonzero, term->as.branch.zero);
    case CM_IR_TERM_RETURN:
        if (!term->as.ret.has_value) {
            return cm_sb_append(out, "return");
        }
        return cm_sb_append(out, "return ") && cm_studio_append_operand(out, term->as.ret.value);
    }
    return false;
}

static bool cm_json_append_ir(CmStrBuf *sb, const CmIrModule *mod) {
    CmStrBuf text_buf;
    CmStrBuf line_buf;
    cm_sb_init(&text_buf);
    cm_sb_init(&line_buf);

    bool ok = (cm_ir_dump(mod, &text_buf) == CM_OK) &&
              cm_sb_append(sb, "{\"text\":") &&
              cm_json_append_str_n(sb, cm_sb_cstr(&text_buf), text_buf.len) &&
              cm_sb_append(sb, ",\"functions\":[");

    for (size_t f = 0u; f < mod->function_count && ok; f++) {
        const CmIrFunction *fn = &mod->functions[f];
        if (f > 0u && !cm_sb_append_char(sb, ',')) {
            ok = false;
            break;
        }
        ok = cm_sb_appendf(sb, "{\"id\":%" PRId32 ",\"name\":", fn->identity) &&
             cm_json_append_cstr(sb, fn->name ? fn->name : "") &&
             cm_sb_append(sb, ",\"entry\":") &&
             cm_json_append_cstr(sb, fn->entry ? fn->entry : "") &&
             cm_sb_append(sb, ",\"blocks\":[");

        for (size_t b = 0u; b < fn->block_count && ok; b++) {
            const CmIrBlock *blk = &fn->blocks[b];
            if (b > 0u && !cm_sb_append_char(sb, ',')) {
                ok = false;
                break;
            }
            ok = cm_sb_append(sb, "{\"label\":") &&
                 cm_json_append_cstr(sb, blk->label ? blk->label : "") &&
                 cm_sb_append(sb, ",\"lines\":[");

            for (size_t k = 0u; k < blk->inst_count && ok; k++) {
                if (k > 0u && !cm_sb_append_char(sb, ',')) {
                    ok = false;
                    break;
                }
                line_buf.len = 0u;
                if (line_buf.data) {
                    line_buf.data[0] = '\0';
                }
                ok = cm_studio_format_inst(&line_buf, &blk->instructions[k]) &&
                     cm_json_append_str_n(sb, cm_sb_cstr(&line_buf), line_buf.len);
            }

            if (ok && blk->has_terminator) {
                if (blk->inst_count > 0u && !cm_sb_append_char(sb, ',')) {
                    ok = false;
                } else {
                    line_buf.len = 0u;
                    if (line_buf.data) {
                        line_buf.data[0] = '\0';
                    }
                    ok = cm_studio_format_term(&line_buf, &blk->terminator) &&
                         cm_json_append_str_n(sb, cm_sb_cstr(&line_buf), line_buf.len);
                }
            }

            if (ok) {
                ok = cm_sb_append(sb, "]}");
            }
        }

        if (ok) {
            ok = cm_sb_append(sb, "],\"edges\":[");
        }

        bool first_edge = true;
        for (size_t b = 0u; b < fn->block_count && ok; b++) {
            const CmIrBlock *blk = &fn->blocks[b];
            if (!blk->has_terminator) {
                continue;
            }
            if (blk->terminator.kind == CM_IR_TERM_JUMP) {
                if (!first_edge && !cm_sb_append_char(sb, ',')) {
                    ok = false;
                    break;
                }
                first_edge = false;
                ok = cm_sb_append(sb, "{\"from\":") &&
                     cm_json_append_cstr(sb, blk->label) &&
                     cm_sb_append(sb, ",\"to\":") &&
                     cm_json_append_cstr(sb, blk->terminator.as.jump.target) &&
                     cm_sb_append(sb, ",\"label\":\"Jump\"}");
            } else if (blk->terminator.kind == CM_IR_TERM_BRANCH) {
                if (!first_edge && !cm_sb_append_char(sb, ',')) {
                    ok = false;
                    break;
                }
                first_edge = false;
                ok = cm_sb_append(sb, "{\"from\":") &&
                     cm_json_append_cstr(sb, blk->label) &&
                     cm_sb_append(sb, ",\"to\":") &&
                     cm_json_append_cstr(sb, blk->terminator.as.branch.nonzero) &&
                     cm_sb_append(sb, ",\"label\":\"True\"}") &&
                     cm_sb_append(sb, ",{\"from\":") &&
                     cm_json_append_cstr(sb, blk->label) &&
                     cm_sb_append(sb, ",\"to\":") &&
                     cm_json_append_cstr(sb, blk->terminator.as.branch.zero) &&
                     cm_sb_append(sb, ",\"label\":\"False\"}");
            }
        }

        if (ok) {
            ok = cm_sb_append(sb, "]}");
        }
    }

    if (ok) {
        ok = cm_sb_append(sb, "]}");
    }

    cm_sb_destroy(&line_buf);
    cm_sb_destroy(&text_buf);
    return ok;
}

static bool cm_write_json_stdout(const CmStrBuf *out) {
    if (out->len > 0u) {
        if (fwrite(out->data, 1u, out->len, stdout) != out->len) {
            return false;
        }
    }
    if (fputc('\n', stdout) == EOF || fflush(stdout) != 0) {
        return false;
    }
    return true;
}

int main(int argc, char **argv) {
    bool check_only = false;
    bool end_of_opts = false;
    const char *source_path = NULL;
    const char *cmd_err = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!arg) {
            continue;
        }
        if (!end_of_opts && strcmp(arg, "--") == 0) {
            end_of_opts = true;
            continue;
        }
        if (!end_of_opts && strcmp(arg, "--check") == 0) {
            check_only = true;
            continue;
        }
        if (!end_of_opts && arg[0] == '-' && arg[1] != '\0') {
            cmd_err = "usage: cminor-studio-inspect [--check] <file>";
            break;
        }
        if (source_path != NULL) {
            cmd_err = "expected a single input source file";
            break;
        }
        source_path = arg;
    }

    if (!cmd_err && !source_path) {
        cmd_err = "usage: cminor-studio-inspect [--check] <file>";
    }

    if (cmd_err) {
        CmStrBuf err_json;
        cm_sb_init(&err_json);
        if (cm_sb_append(&err_json, "{\"ok\":false,\"stage\":\"lex\",\"diagnostics\":[{\"code\":\"COMMAND_ERROR\",\"severity\":\"error\",\"message\":") &&
            cm_json_append_cstr(&err_json, cmd_err) &&
            cm_sb_append(&err_json, "}]}")) {
            (void)cm_write_json_stdout(&err_json);
        }
        cm_sb_destroy(&err_json);
        return 2;
    }

    int exit_code = 1;
    const char *failed_stage = NULL;

    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmAstProgram ast;
    CmSemanticModel model;
    CmIrModule ir_mod;
    CmStrBuf llvm_buf;
    CmStrBuf out;

    bool has_src = false;
    bool has_tokens = false;
    bool has_ast = false;
    bool has_model = false;
    bool has_ir = false;
    bool has_llvm = false;

    cm_diags_init(&diags);
    cm_sb_init(&llvm_buf);
    cm_sb_init(&out);
    memset(&src, 0, sizeof(src));
    memset(&tokens, 0, sizeof(tokens));
    memset(&ast, 0, sizeof(ast));
    memset(&model, 0, sizeof(model));
    memset(&ir_mod, 0, sizeof(ir_mod));

    if (cm_source_load_file(source_path, &src, &diags) != CM_OK) {
        failed_stage = "lex";
        goto serialize;
    }
    has_src = true;

    if (cm_lex(&src, &tokens, &diags) != CM_OK) {
        failed_stage = "lex";
        goto serialize;
    }
    has_tokens = true;

    if (cm_parse(&tokens, &ast, &diags) != CM_OK) {
        failed_stage = "parse";
        goto serialize;
    }
    has_ast = true;

    if (cm_analyze(&ast, &model, &diags) != CM_OK) {
        failed_stage = "semantic";
        goto serialize;
    }
    has_model = true;

    if (!check_only) {
        if (cm_ir_generate(&model, &ir_mod, &diags) != CM_OK ||
            cm_ir_validate(&ir_mod, &diags) != CM_OK) {
            failed_stage = "ir";
            goto serialize;
        }
        has_ir = true;

        if (cm_llvm_emit(&ir_mod, &llvm_buf, &diags) != CM_OK) {
            failed_stage = "llvm";
            goto serialize;
        }
        has_llvm = true;
    }

serialize:
    {
        bool ok = cm_sb_append(&out, failed_stage ? "{\"ok\":false,\"stage\":\"" : "{\"ok\":true");
        if (ok && failed_stage) {
            ok = cm_sb_append(&out, failed_stage) && cm_sb_append_char(&out, '"');
        }
        if (ok && has_tokens) {
            ok = cm_sb_append(&out, ",\"tokens\":") && cm_json_append_tokens(&out, &tokens);
        }
        if (ok && has_ast) {
            ok = cm_sb_append(&out, ",\"ast\":") && cm_json_append_ast(&out, &ast);
        }
        if (ok && has_model) {
            ok = cm_sb_append(&out, ",\"semantic\":") && cm_json_append_semantic(&out, &model);
        }
        if (ok && has_ir) {
            ok = cm_sb_append(&out, ",\"ir\":") && cm_json_append_ir(&out, &ir_mod);
        }
        if (ok && has_llvm) {
            ok = cm_sb_append(&out, ",\"llvm\":") &&
                 cm_json_append_str_n(&out, cm_sb_cstr(&llvm_buf), llvm_buf.len);
        }
        if (ok && failed_stage) {
            ok = cm_sb_append(&out, ",\"diagnostics\":") && cm_json_append_diagnostics(&out, &diags);
        }
        if (ok) {
            ok = cm_sb_append_char(&out, '}');
        }

        if (ok && cm_write_json_stdout(&out)) {
            exit_code = failed_stage ? 1 : 0;
        } else {
            fputs("{\"ok\":false,\"stage\":\"lex\",\"diagnostics\":[{\"code\":\"LIMIT_ERROR\",\"severity\":\"error\",\"message\":\"available memory exhausted\"}]}\n", stdout);
            exit_code = 1;
        }
    }

    cm_sb_destroy(&out);
    cm_sb_destroy(&llvm_buf);
    if (has_ir) {
        cm_ir_destroy(&ir_mod);
    }
    if (has_model) {
        cm_semantics_destroy(&model);
    }
    if (has_ast) {
        cm_ast_destroy(&ast);
    }
    if (has_tokens) {
        cm_tokens_destroy(&tokens);
    }
    if (has_src) {
        cm_source_destroy(&src);
    }
    cm_diags_destroy(&diags);
    return exit_code;
}
