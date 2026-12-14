#include "ast.h"
#include "parser.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

typedef enum CmDumpKind {
    CM_DUMP_NODE = 0,
    CM_DUMP_LIST,
    CM_DUMP_STR,
    CM_DUMP_INT,
    CM_DUMP_NONE
} CmDumpKind;

typedef struct CmDumpItem {
    size_t depth;
    const char *label;
    CmDumpKind kind;
    union {
        const CmAstNode *node;
        struct {
            CmAstNode *const *items;
            size_t count;
        } list;
        struct {
            const char *str;
            size_t len;
        } str;
        int32_t int_val;
    } as;
} CmDumpItem;

typedef struct CmDumpStack {
    CmDumpItem *items;
    size_t count;
    size_t cap;
} CmDumpStack;

static bool cm_dump_stack_push(CmDumpStack *st, CmDumpItem item) {
    if (st->count == st->cap) {
        size_t next_cap = (st->cap == 0u) ? 64u : (st->cap * 2u);
        size_t alloc_bytes = 0u;
        if (next_cap < st->cap || !cm_checked_mul(next_cap, sizeof(CmDumpItem), &alloc_bytes)) {
            return false;
        }
        CmDumpItem *next_items = realloc(st->items, alloc_bytes);
        if (!next_items) {
            return false;
        }
        st->items = next_items;
        st->cap = next_cap;
    }
    st->items[st->count++] = item;
    return true;
}

static bool cm_dump_push_node(CmDumpStack *st, size_t depth, const char *label, const CmAstNode *node) {
    CmDumpItem item;
    item.depth = depth;
    item.label = label;
    if (node == NULL) {
        item.kind = CM_DUMP_NONE;
    } else {
        item.kind = CM_DUMP_NODE;
        item.as.node = node;
    }
    return cm_dump_stack_push(st, item);
}

static bool cm_dump_push_list(CmDumpStack *st,
                              size_t depth,
                              const char *label,
                              CmAstNode *const *items,
                              size_t count) {
    CmDumpItem item;
    item.depth = depth;
    item.label = label;
    item.kind = CM_DUMP_LIST;
    item.as.list.items = items;
    item.as.list.count = count;
    return cm_dump_stack_push(st, item);
}

static bool cm_dump_push_str(CmDumpStack *st,
                             size_t depth,
                             const char *label,
                             const char *str,
                             size_t len) {
    CmDumpItem item;
    item.depth = depth;
    item.label = label;
    item.kind = CM_DUMP_STR;
    item.as.str.str = str;
    item.as.str.len = len;
    return cm_dump_stack_push(st, item);
}

static bool cm_dump_push_cstr(CmDumpStack *st, size_t depth, const char *label, const char *str) {
    return cm_dump_push_str(st, depth, label, str, str ? strlen(str) : 0u);
}

static bool cm_dump_push_int(CmDumpStack *st, size_t depth, const char *label, int32_t value) {
    CmDumpItem item;
    item.depth = depth;
    item.label = label;
    item.kind = CM_DUMP_INT;
    item.as.int_val = value;
    return cm_dump_stack_push(st, item);
}

static const char *cm_ast_kind_name(CmAstKind kind) {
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

static const char *cm_ast_unary_op_str(CmAstUnaryOp op) {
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

static const char *cm_ast_binary_op_str(CmAstBinaryOp op) {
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

static bool cm_ast_append_py_repr(CmStrBuf *out, const char *text, size_t len) {
    bool has_single = false;
    bool has_double = false;
    for (size_t i = 0u; i < len; i++) {
        if (text[i] == '\'') {
            has_single = true;
        } else if (text[i] == '"') {
            has_double = true;
        }
    }

    char quote = (has_single && !has_double) ? '"' : '\'';
    if (!cm_sb_append_char(out, quote)) {
        return false;
    }
    for (size_t i = 0u; i < len; i++) {
        unsigned char ch = (unsigned char)text[i];
        if (ch == '\\') {
            if (!cm_sb_append(out, "\\\\")) {
                return false;
            }
        } else if (ch == (unsigned char)quote) {
            if (!cm_sb_append_char(out, '\\') || !cm_sb_append_char(out, (char)ch)) {
                return false;
            }
        } else if (ch == '\n') {
            if (!cm_sb_append(out, "\\n")) {
                return false;
            }
        } else if (ch == '\r') {
            if (!cm_sb_append(out, "\\r")) {
                return false;
            }
        } else if (ch == '\t') {
            if (!cm_sb_append(out, "\\t")) {
                return false;
            }
        } else if (ch < 0x20u || ch >= 0x7fu) {
            if (!cm_sb_appendf(out, "\\x%02x", (unsigned int)ch)) {
                return false;
            }
        } else {
            if (!cm_sb_append_char(out, (char)ch)) {
                return false;
            }
        }
    }
    return cm_sb_append_char(out, quote);
}

static bool cm_ast_append_indent(CmStrBuf *out, size_t depth) {
    size_t spaces = (depth < 24u) ? depth : 24u;
    for (size_t i = 0u; i < spaces; i++) {
        if (!cm_sb_append_n(out, "  ", 2u)) {
            return false;
        }
    }
    if (depth > 24u) {
        if (!cm_sb_appendf(out, "[depth %zu] ", depth)) {
            return false;
        }
    }
    return true;
}

static bool cm_ast_append_prefix(CmStrBuf *out, size_t depth, const char *label) {
    if (!cm_ast_append_indent(out, depth)) {
        return false;
    }
    if (label && label[0] != '\0') {
        if (!cm_sb_append(out, label) || !cm_sb_append_char(out, ' ')) {
            return false;
        }
    }
    return true;
}

static bool cm_ast_push_node_fields(CmDumpStack *st, size_t depth, const CmAstNode *node) {
    size_t next_depth = depth + 1u;
    switch (node->kind) {
    case CM_AST_PROGRAM:
        return cm_dump_push_list(st, next_depth, "functions",
                                 node->as.program.functions,
                                 node->as.program.function_count);
    case CM_AST_FUNCTION: {
        const char *ret_str = (node->as.function.return_type == CM_CAT_VOID) ? "void" : "int";
        return cm_dump_push_node(st, next_depth, "body", node->as.function.body) &&
               cm_dump_push_list(st, next_depth, "parameters",
                                 node->as.function.params,
                                 node->as.function.param_count) &&
               cm_dump_push_node(st, next_depth, "name", node->as.function.name) &&
               cm_dump_push_cstr(st, next_depth, "return_type", ret_str);
    }
    case CM_AST_PARAM:
        return cm_dump_push_node(st, next_depth, "name", node->as.param.name);
    case CM_AST_LOCAL:
        return cm_dump_push_node(st, next_depth, "initializer", node->as.local.init) &&
               cm_dump_push_node(st, next_depth, "name", node->as.local.name);
    case CM_AST_BLOCK:
        return cm_dump_push_list(st, next_depth, "items",
                                 node->as.block.items,
                                 node->as.block.item_count);
    case CM_AST_EXPR_STMT:
        return cm_dump_push_node(st, next_depth, "expression", node->as.expr_stmt.expr);
    case CM_AST_IF:
        return cm_dump_push_node(st, next_depth, "else_branch", node->as.if_stmt.else_branch) &&
               cm_dump_push_node(st, next_depth, "then_branch", node->as.if_stmt.then_branch) &&
               cm_dump_push_node(st, next_depth, "condition", node->as.if_stmt.cond);
    case CM_AST_WHILE:
        return cm_dump_push_node(st, next_depth, "body", node->as.while_stmt.body) &&
               cm_dump_push_node(st, next_depth, "condition", node->as.while_stmt.cond);
    case CM_AST_FOR:
        return cm_dump_push_node(st, next_depth, "body", node->as.for_stmt.body) &&
               cm_dump_push_node(st, next_depth, "update", node->as.for_stmt.update) &&
               cm_dump_push_node(st, next_depth, "condition", node->as.for_stmt.cond) &&
               cm_dump_push_node(st, next_depth, "initializer", node->as.for_stmt.init);
    case CM_AST_JUMP: {
        const char *jump_str = (node->as.jump.kind == CM_JUMP_CONTINUE) ? "continue" : "break";
        return cm_dump_push_cstr(st, next_depth, "kind", jump_str);
    }
    case CM_AST_RETURN:
        return cm_dump_push_node(st, next_depth, "expression", node->as.ret.expr);
    case CM_AST_INT_LIT:
        return cm_dump_push_int(st, next_depth, "value", node->as.int_lit.value);
    case CM_AST_NAME:
        return cm_dump_push_str(st, next_depth, "spelling",
                                node->as.name.spelling ? node->as.name.spelling : "",
                                node->as.name.spelling ? node->as.name.spelling_len : 0u);
    case CM_AST_GROUP:
        return cm_dump_push_node(st, next_depth, "expression", node->as.group.expr);
    case CM_AST_CALL:
        return cm_dump_push_list(st, next_depth, "arguments",
                                 node->as.call.args,
                                 node->as.call.arg_count) &&
               cm_dump_push_node(st, next_depth, "callee", node->as.call.callee);
    case CM_AST_UNARY:
        return cm_dump_push_node(st, next_depth, "operand", node->as.unary.operand) &&
               cm_dump_push_cstr(st, next_depth, "operator", cm_ast_unary_op_str(node->as.unary.op));
    case CM_AST_BINARY:
        return cm_dump_push_node(st, next_depth, "right", node->as.binary.right) &&
               cm_dump_push_node(st, next_depth, "left", node->as.binary.left) &&
               cm_dump_push_cstr(st, next_depth, "operator", cm_ast_binary_op_str(node->as.binary.op));
    case CM_AST_ASSIGN:
        return cm_dump_push_node(st, next_depth, "value", node->as.assign.value) &&
               cm_dump_push_node(st, next_depth, "target", node->as.assign.target);
    }
    return false;
}

CmResult cm_ast_dump(const CmAstProgram *prog, CmStrBuf *out) {
    if (!prog || !prog->root || !out) {
        return CM_ERR_INTERNAL;
    }

    CmDumpStack st = {NULL, 0u, 0u};
    if (!cm_dump_push_node(&st, 0u, "", prog->root)) {
        free(st.items);
        return CM_ERR_OOM;
    }

    CmResult result = CM_OK;
    while (st.count > 0u) {
        CmDumpItem item = st.items[--st.count];
        switch (item.kind) {
        case CM_DUMP_NODE: {
            const CmAstNode *node = item.as.node;
            const char *path = node->span.path ? node->span.path : "<input>";
            if (!cm_ast_append_prefix(out, item.depth, item.label) ||
                !cm_sb_appendf(out, "%s @%s:%zu:%zu-%zu:%zu\n",
                               cm_ast_kind_name(node->kind),
                               path,
                               node->span.start.line,
                               node->span.start.column,
                               node->span.end.line,
                               node->span.end.column)) {
                result = CM_ERR_OOM;
                goto done;
            }
            if (!cm_ast_push_node_fields(&st, item.depth, node)) {
                result = CM_ERR_OOM;
                goto done;
            }
            break;
        }
        case CM_DUMP_LIST:
            if (item.as.list.count > 0u) {
                if (item.label && item.label[0] != '\0') {
                    if (!cm_ast_append_indent(out, item.depth) ||
                        !cm_sb_append(out, item.label) ||
                        !cm_sb_append_char(out, '\n')) {
                        result = CM_ERR_OOM;
                        goto done;
                    }
                } else {
                    /* Match Python prefix.rstrip() when label is empty. */
                    if (item.depth > 24u) {
                        for (size_t i = 0u; i < 24u; i++) {
                            if (!cm_sb_append_n(out, "  ", 2u)) {
                                result = CM_ERR_OOM;
                                goto done;
                            }
                        }
                        if (!cm_sb_appendf(out, "[depth %zu]\n", item.depth)) {
                            result = CM_ERR_OOM;
                            goto done;
                        }
                    } else if (!cm_sb_append_char(out, '\n')) {
                        result = CM_ERR_OOM;
                        goto done;
                    }
                }
                for (size_t i = item.as.list.count; i > 0u; i--) {
                    if (!cm_dump_push_node(&st, item.depth + 1u, "", item.as.list.items[i - 1u])) {
                        result = CM_ERR_OOM;
                        goto done;
                    }
                }
            } else {
                if (!cm_ast_append_prefix(out, item.depth, item.label) ||
                    !cm_sb_append(out, "()\n")) {
                    result = CM_ERR_OOM;
                    goto done;
                }
            }
            break;
        case CM_DUMP_STR:
            if (!cm_ast_append_prefix(out, item.depth, item.label) ||
                !cm_ast_append_py_repr(out, item.as.str.str, item.as.str.len) ||
                !cm_sb_append_char(out, '\n')) {
                result = CM_ERR_OOM;
                goto done;
            }
            break;
        case CM_DUMP_INT:
            if (!cm_ast_append_prefix(out, item.depth, item.label) ||
                !cm_sb_appendf(out, "%" PRId32 "\n", item.as.int_val)) {
                result = CM_ERR_OOM;
                goto done;
            }
            break;
        case CM_DUMP_NONE:
            if (!cm_ast_append_prefix(out, item.depth, item.label) ||
                !cm_sb_append(out, "None\n")) {
                result = CM_ERR_OOM;
                goto done;
            }
            break;
        }
    }

done:
    free(st.items);
    return result;
}

void cm_ast_destroy(CmAstProgram *prog) {
    if (!prog) {
        return;
    }
    cm_arena_destroy(&prog->arena);
    prog->root = NULL;
    prog->node_count = 0u;
}
