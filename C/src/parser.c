#include "parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CM_MAX_SYNTAX_ERRORS 8u
#define CM_UNARY_PRECEDENCE 8

typedef struct CmParser {
    const CmToken *tokens;
    size_t token_count;
    size_t index;
    size_t depth;
    CmAstProgram *ast;
    CmDiagList *diags;
    const char *cached_src_path;
    const char *cached_ast_path;
    size_t error_count;
    bool abort_external;
    bool fatal_limit;
    bool oom;
} CmParser;

typedef struct CmNodeVec {
    CmAstNode **items;
    size_t count;
    size_t cap;
} CmNodeVec;

static void cm_nodevec_destroy(CmNodeVec *vec) {
    free(vec->items);
    vec->items = NULL;
    vec->count = 0u;
    vec->cap = 0u;
}

static bool cm_nodevec_push(CmNodeVec *vec, CmAstNode *node) {
    if (vec->count == vec->cap) {
        size_t next_cap = (vec->cap == 0u) ? 8u : (vec->cap * 2u);
        size_t alloc_bytes = 0u;
        if (next_cap < vec->cap || !cm_checked_mul(next_cap, sizeof(CmAstNode *), &alloc_bytes)) {
            return false;
        }
        CmAstNode **next_items = realloc(vec->items, alloc_bytes);
        if (!next_items) {
            return false;
        }
        vec->items = next_items;
        vec->cap = next_cap;
    }
    vec->items[vec->count++] = node;
    return true;
}

static const char *cm_parser_intern_path(CmParser *p, const char *raw_path) {
    const char *path = raw_path ? raw_path : "<input>";
    if (p->cached_ast_path != NULL &&
        (path == p->cached_src_path || strcmp(p->cached_ast_path, path) == 0)) {
        return p->cached_ast_path;
    }
    char *copy = cm_arena_strdup(&p->ast->arena, path);
    if (!copy) {
        p->oom = true;
        p->abort_external = true;
        return NULL;
    }
    p->cached_src_path = path;
    p->cached_ast_path = copy;
    return copy;
}

static void cm_parser_oom(CmParser *p) {
    if (!p->oom) {
        p->oom = true;
        p->abort_external = true;
        if (p->diags != NULL) {
            const char *path = p->cached_ast_path ? p->cached_ast_path : "<input>";
            cm_diags_add_simple(p->diags, CM_DIAG_LIMIT_ERROR, path, "available memory exhausted");
        }
    }
}

static CmAstNode **cm_nodevec_finish(CmNodeVec *vec, CmParser *p, size_t *out_count, bool *out_ok) {
    *out_count = vec->count;
    if (vec->count == 0u) {
        cm_nodevec_destroy(vec);
        *out_ok = true;
        return NULL;
    }
    CmAstNode **arr = cm_arena_alloc_array(&p->ast->arena, vec->count, sizeof(CmAstNode *));
    if (!arr) {
        cm_nodevec_destroy(vec);
        cm_parser_oom(p);
        *out_ok = false;
        return NULL;
    }
    memcpy(arr, vec->items, vec->count * sizeof(CmAstNode *));
    cm_nodevec_destroy(vec);
    *out_ok = true;
    return arr;
}

static const CmToken *cm_parser_current(const CmParser *p) {
    return &p->tokens[p->index];
}

static const CmToken *cm_parser_advance(CmParser *p) {
    const CmToken *tok = &p->tokens[p->index];
    if (tok->kind != CM_TOK_EOF && p->index + 1u < p->token_count) {
        p->index++;
    }
    return tok;
}

static bool cm_parser_accept(CmParser *p, CmTokenKind kind) {
    if (cm_parser_current(p)->kind != kind) {
        return false;
    }
    cm_parser_advance(p);
    return true;
}

static void cm_parser_fail(CmParser *p, CmDiagCode code, const CmToken *tok, const char *message) {
    const CmToken *target = tok ? tok : cm_parser_current(p);
    if (p->diags != NULL) {
        if (!cm_diags_add(p->diags, code, target->span, message)) {
            p->oom = true;
        }
    }
    p->abort_external = true;
    p->error_count++;
    if (code == CM_DIAG_LIMIT_ERROR) {
        p->fatal_limit = true;
    }
}

static bool cm_parser_append_py_repr(CmStrBuf *out, const char *text, size_t len) {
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

static const CmToken *cm_parser_expect(CmParser *p, CmTokenKind kind) {
    const CmToken *cur = cm_parser_current(p);
    if (cur->kind == kind) {
        return cm_parser_advance(p);
    }

    CmStrBuf sb;
    cm_sb_init(&sb);
    bool ok = cm_sb_append(&sb, "expected ");
    if (ok) {
        if (kind == CM_TOK_IDENTIFIER) {
            ok = cm_sb_append(&sb, "identifier");
        } else {
            const char *kname = cm_token_kind_name(kind);
            ok = cm_parser_append_py_repr(&sb, kname, strlen(kname));
        }
    }
    if (ok) {
        ok = cm_sb_append(&sb, ", found ");
    }
    if (ok) {
        if (cur->kind == CM_TOK_EOF) {
            ok = cm_sb_append(&sb, "end of input");
        } else {
            const char *txt = cur->text ? cur->text : "";
            size_t len = cur->text ? cur->text_len : 0u;
            ok = cm_parser_append_py_repr(&sb, txt, len);
        }
    }
    if (!ok) {
        cm_sb_destroy(&sb);
        cm_parser_oom(p);
        return NULL;
    }
    cm_parser_fail(p, CM_DIAG_SYNTAX_ERROR, cur, cm_sb_cstr(&sb));
    cm_sb_destroy(&sb);
    return NULL;
}

static bool cm_parser_enter(CmParser *p) {
    if (p->depth >= CM_MAX_NESTING) {
        char msg[64];
        snprintf(msg, sizeof(msg), "parser nesting exceeds %u", CM_MAX_NESTING);
        cm_parser_fail(p, CM_DIAG_LIMIT_ERROR, cm_parser_current(p), msg);
        return false;
    }
    p->depth++;
    return true;
}

static CmAstNode *cm_parser_alloc_node(CmParser *p, CmAstKind kind, CmSpan span) {
    if (p->ast->node_count == UINT32_MAX) {
        cm_parser_fail(p, CM_DIAG_LIMIT_ERROR, cm_parser_current(p),
                       "AST node count exceeds 32-bit identity limit");
        return NULL;
    }
    const char *path = cm_parser_intern_path(p, span.path);
    if (!path) {
        cm_parser_oom(p);
        return NULL;
    }
    CmAstNode *node = cm_arena_calloc(&p->ast->arena, 1u, sizeof(CmAstNode));
    if (!node) {
        cm_parser_oom(p);
        return NULL;
    }
    node->id = p->ast->node_count++;
    node->kind = kind;
    node->span = span;
    node->span.path = path;
    return node;
}

static CmAstNode *cm_parse_name(CmParser *p) {
    const CmToken *tok = cm_parser_expect(p, CM_TOK_IDENTIFIER);
    if (!tok) {
        return NULL;
    }
    const char *txt = tok->text ? tok->text : "";
    size_t len = tok->text ? tok->text_len : 0u;
    char *copy = cm_arena_strndup(&p->ast->arena, txt, len);
    if (!copy) {
        cm_parser_oom(p);
        return NULL;
    }
    CmAstNode *node = cm_parser_alloc_node(p, CM_AST_NAME, tok->span);
    if (!node) {
        return NULL;
    }
    node->as.name.spelling = copy;
    node->as.name.spelling_len = strlen(copy);
    return node;
}

static CmAstNode *cm_parse_declared_name(CmParser *p) {
    if (cm_parser_current(p)->kind == CM_TOK_STAR) {
        cm_parser_fail(p, CM_DIAG_UNSUPPORTED_FEATURE, cm_parser_current(p),
                       "pointer declarators are outside C Minor");
        return NULL;
    }
    return cm_parse_name(p);
}

static CmAstNode *cm_parse_expression(CmParser *p, int minimum);
static CmAstNode *cm_parse_statement(CmParser *p);
static CmAstNode *cm_parse_block(CmParser *p);

static CmAstNode *cm_parse_optional_expression(CmParser *p, CmTokenKind end_kind) {
    if (cm_parser_current(p)->kind == end_kind) {
        return NULL;
    }
    return cm_parse_expression(p, 1);
}

static bool cm_parse_int_literal(CmParser *p, const CmToken *tok, int32_t *out_val) {
    if (!tok->text || tok->text_len == 0u) {
        cm_parser_fail(p, CM_DIAG_SYNTAX_ERROR, tok, "invalid integer literal");
        return false;
    }
    uint64_t val = 0u;
    for (size_t i = 0u; i < tok->text_len; i++) {
        unsigned char ch = (unsigned char)tok->text[i];
        if (ch < '0' || ch > '9') {
            cm_parser_fail(p, CM_DIAG_UNSUPPORTED_FEATURE, tok,
                           "unsupported integer literal");
            return false;
        }
        val = val * 10u + (uint64_t)(ch - '0');
        if (val > (uint64_t)INT32_MAX) {
            cm_parser_fail(p, CM_DIAG_UNSUPPORTED_FEATURE, tok,
                           "integer literal exceeds 32-bit signed int range");
            return false;
        }
    }
    *out_val = (int32_t)val;
    return true;
}

static CmAstNode *cm_parse_prefix(CmParser *p) {
    const CmToken *start = cm_parser_advance(p);
    if (start->kind == CM_TOK_PLUS || start->kind == CM_TOK_MINUS || start->kind == CM_TOK_BANG) {
        CmAstUnaryOp op = CM_AST_UNOP_PLUS;
        if (start->kind == CM_TOK_MINUS) {
            op = CM_AST_UNOP_MINUS;
        } else if (start->kind == CM_TOK_BANG) {
            op = CM_AST_UNOP_NOT;
        }
        CmAstNode *operand = cm_parse_expression(p, CM_UNARY_PRECEDENCE);
        if (!operand) {
            return NULL;
        }
        CmAstNode *node = cm_parser_alloc_node(p, CM_AST_UNARY,
                                               cm_span_through(start->span, operand->span));
        if (!node) {
            return NULL;
        }
        node->as.unary.op = op;
        node->as.unary.operand = operand;
        return node;
    }

    if (start->kind == CM_TOK_INTEGER) {
        int32_t value = 0;
        if (!cm_parse_int_literal(p, start, &value)) {
            return NULL;
        }
        CmAstNode *node = cm_parser_alloc_node(p, CM_AST_INT_LIT, start->span);
        if (!node) {
            return NULL;
        }
        node->as.int_lit.value = value;
        return node;
    }

    if (start->kind == CM_TOK_IDENTIFIER) {
        const char *txt = start->text ? start->text : "";
        size_t len = start->text ? start->text_len : 0u;
        char *copy = cm_arena_strndup(&p->ast->arena, txt, len);
        if (!copy) {
            cm_parser_oom(p);
            return NULL;
        }
        CmAstNode *name = cm_parser_alloc_node(p, CM_AST_NAME, start->span);
        if (!name) {
            return NULL;
        }
        name->as.name.spelling = copy;
        name->as.name.spelling_len = strlen(copy);

        if (!cm_parser_accept(p, CM_TOK_LPAREN)) {
            return name;
        }

        CmNodeVec args = {NULL, 0u, 0u};
        if (cm_parser_current(p)->kind != CM_TOK_RPAREN) {
            CmAstNode *first_arg = cm_parse_expression(p, 1);
            if (!first_arg) {
                cm_nodevec_destroy(&args);
                return NULL;
            }
            if (!cm_nodevec_push(&args, first_arg)) {
                cm_nodevec_destroy(&args);
                cm_parser_oom(p);
                return NULL;
            }
            while (cm_parser_accept(p, CM_TOK_COMMA)) {
                CmAstNode *arg = cm_parse_expression(p, 1);
                if (!arg) {
                    cm_nodevec_destroy(&args);
                    return NULL;
                }
                if (!cm_nodevec_push(&args, arg)) {
                    cm_nodevec_destroy(&args);
                    cm_parser_oom(p);
                    return NULL;
                }
            }
        }
        const CmToken *end = cm_parser_expect(p, CM_TOK_RPAREN);
        if (!end) {
            cm_nodevec_destroy(&args);
            return NULL;
        }

        size_t arg_count = 0u;
        bool ok = false;
        CmAstNode **arg_arr = cm_nodevec_finish(&args, p, &arg_count, &ok);
        if (!ok) {
            return NULL;
        }

        CmAstNode *call = cm_parser_alloc_node(p, CM_AST_CALL,
                                               cm_span_through(start->span, end->span));
        if (!call) {
            return NULL;
        }
        call->as.call.callee = name;
        call->as.call.args = arg_arr;
        call->as.call.arg_count = arg_count;
        return call;
    }

    if (start->kind == CM_TOK_LPAREN) {
        CmTokenKind next_kind = cm_parser_current(p)->kind;
        if (next_kind == CM_TOK_KW_INT || next_kind == CM_TOK_KW_VOID) {
            cm_parser_fail(p, CM_DIAG_UNSUPPORTED_FEATURE, cm_parser_current(p),
                           "cast expressions are outside C Minor");
            return NULL;
        }
        CmAstNode *expr = cm_parse_expression(p, 1);
        if (!expr) {
            return NULL;
        }
        const CmToken *end = cm_parser_expect(p, CM_TOK_RPAREN);
        if (!end) {
            return NULL;
        }
        CmAstNode *group = cm_parser_alloc_node(p, CM_AST_GROUP,
                                                cm_span_through(start->span, end->span));
        if (!group) {
            return NULL;
        }
        group->as.group.expr = expr;
        return group;
    }

    if (start->kind == CM_TOK_STAR) {
        cm_parser_fail(p, CM_DIAG_UNSUPPORTED_FEATURE, start,
                       "pointer expressions are outside C Minor");
        return NULL;
    }

    cm_parser_fail(p, CM_DIAG_SYNTAX_ERROR, start, "expected an expression");
    return NULL;
}

static int cm_binary_precedence(CmTokenKind kind, CmAstBinaryOp *out_op) {
    switch (kind) {
    case CM_TOK_ASSIGN:
        return 1;
    case CM_TOK_OR_OR:
        *out_op = CM_AST_BINOP_OR;
        return 2;
    case CM_TOK_AND_AND:
        *out_op = CM_AST_BINOP_AND;
        return 3;
    case CM_TOK_EQ:
        *out_op = CM_AST_BINOP_EQ;
        return 4;
    case CM_TOK_NE:
        *out_op = CM_AST_BINOP_NE;
        return 4;
    case CM_TOK_LT:
        *out_op = CM_AST_BINOP_LT;
        return 5;
    case CM_TOK_LE:
        *out_op = CM_AST_BINOP_LE;
        return 5;
    case CM_TOK_GT:
        *out_op = CM_AST_BINOP_GT;
        return 5;
    case CM_TOK_GE:
        *out_op = CM_AST_BINOP_GE;
        return 5;
    case CM_TOK_PLUS:
        *out_op = CM_AST_BINOP_ADD;
        return 6;
    case CM_TOK_MINUS:
        *out_op = CM_AST_BINOP_SUB;
        return 6;
    case CM_TOK_STAR:
        *out_op = CM_AST_BINOP_MUL;
        return 7;
    case CM_TOK_SLASH:
        *out_op = CM_AST_BINOP_DIV;
        return 7;
    case CM_TOK_PERCENT:
        *out_op = CM_AST_BINOP_MOD;
        return 7;
    default:
        return 0;
    }
}

static CmAstNode *cm_parse_expression(CmParser *p, int minimum) {
    if (!cm_parser_enter(p)) {
        return NULL;
    }

    CmAstNode *left = cm_parse_prefix(p);
    if (!left) {
        p->depth--;
        return NULL;
    }

    for (;;) {
        CmAstBinaryOp bin_op = CM_AST_BINOP_ADD;
        CmTokenKind op_kind = cm_parser_current(p)->kind;
        int prec = cm_binary_precedence(op_kind, &bin_op);
        if (prec < minimum || prec == 0) {
            break;
        }
        cm_parser_advance(p);
        /* Equal precedence stays on the RHS only for right-associative assignment. */
        int rhs_min = (op_kind == CM_TOK_ASSIGN) ? prec : (prec + 1);
        CmAstNode *right = cm_parse_expression(p, rhs_min);
        if (!right) {
            p->depth--;
            return NULL;
        }
        CmSpan span = cm_span_through(left->span, right->span);
        if (op_kind == CM_TOK_ASSIGN) {
            CmAstNode *assign = cm_parser_alloc_node(p, CM_AST_ASSIGN, span);
            if (!assign) {
                p->depth--;
                return NULL;
            }
            assign->as.assign.target = left;
            assign->as.assign.value = right;
            left = assign;
        } else {
            CmAstNode *binary = cm_parser_alloc_node(p, CM_AST_BINARY, span);
            if (!binary) {
                p->depth--;
                return NULL;
            }
            binary->as.binary.op = bin_op;
            binary->as.binary.left = left;
            binary->as.binary.right = right;
            left = binary;
        }
    }

    p->depth--;
    return left;
}

static CmAstNode *cm_parse_local(CmParser *p) {
    const CmToken *start = cm_parser_expect(p, CM_TOK_KW_INT);
    if (!start) {
        return NULL;
    }
    CmAstNode *name = cm_parse_declared_name(p);
    if (!name) {
        return NULL;
    }
    CmAstNode *init = NULL;
    if (cm_parser_accept(p, CM_TOK_ASSIGN)) {
        init = cm_parse_expression(p, 1);
        if (!init) {
            return NULL;
        }
    }
    if (cm_parser_current(p)->kind == CM_TOK_COMMA) {
        cm_parser_fail(p, CM_DIAG_UNSUPPORTED_FEATURE, cm_parser_current(p),
                       "multiple declarators are outside C Minor");
        return NULL;
    }
    const CmToken *end = cm_parser_expect(p, CM_TOK_SEMI);
    if (!end) {
        return NULL;
    }
    CmAstNode *node = cm_parser_alloc_node(p, CM_AST_LOCAL,
                                           cm_span_through(start->span, end->span));
    if (!node) {
        return NULL;
    }
    node->as.local.name = name;
    node->as.local.init = init;
    return node;
}

static CmAstNode *cm_parse_condition(CmParser *p) {
    if (!cm_parser_expect(p, CM_TOK_LPAREN)) {
        return NULL;
    }
    CmAstNode *cond = cm_parse_expression(p, 1);
    if (!cond) {
        return NULL;
    }
    if (!cm_parser_expect(p, CM_TOK_RPAREN)) {
        return NULL;
    }
    return cond;
}

static CmAstNode *cm_parse_for_statement(CmParser *p, const CmToken *start) {
    if (!cm_parser_expect(p, CM_TOK_LPAREN)) {
        return NULL;
    }
    CmAstNode *init = NULL;
    if (cm_parser_current(p)->kind == CM_TOK_KW_INT) {
        init = cm_parse_local(p);
        if (!init) {
            return NULL;
        }
    } else {
        init = cm_parse_optional_expression(p, CM_TOK_SEMI);
        if (p->abort_external || p->oom) {
            return NULL;
        }
        if (!cm_parser_expect(p, CM_TOK_SEMI)) {
            return NULL;
        }
    }

    CmAstNode *cond = cm_parse_optional_expression(p, CM_TOK_SEMI);
    if (p->abort_external || p->oom) {
        return NULL;
    }
    if (!cm_parser_expect(p, CM_TOK_SEMI)) {
        return NULL;
    }

    CmAstNode *update = cm_parse_optional_expression(p, CM_TOK_RPAREN);
    if (p->abort_external || p->oom) {
        return NULL;
    }
    if (!cm_parser_expect(p, CM_TOK_RPAREN)) {
        return NULL;
    }

    CmAstNode *body = cm_parse_statement(p);
    if (!body) {
        return NULL;
    }
    CmAstNode *node = cm_parser_alloc_node(p, CM_AST_FOR,
                                           cm_span_through(start->span, body->span));
    if (!node) {
        return NULL;
    }
    node->as.for_stmt.init = init;
    node->as.for_stmt.cond = cond;
    node->as.for_stmt.update = update;
    node->as.for_stmt.body = body;
    return node;
}

static CmAstNode *cm_parse_read_statement(CmParser *p) {
    const CmToken *start = cm_parser_current(p);
    if (start->kind == CM_TOK_LBRACE) {
        return cm_parse_block(p);
    }
    if (cm_parser_accept(p, CM_TOK_KW_IF)) {
        CmAstNode *cond = cm_parse_condition(p);
        if (!cond) {
            return NULL;
        }
        CmAstNode *then_branch = cm_parse_statement(p);
        if (!then_branch) {
            return NULL;
        }
        CmAstNode *else_branch = NULL;
        if (cm_parser_accept(p, CM_TOK_KW_ELSE)) {
            else_branch = cm_parse_statement(p);
            if (!else_branch) {
                return NULL;
            }
        }
        CmSpan end_span = else_branch ? else_branch->span : then_branch->span;
        CmAstNode *node = cm_parser_alloc_node(p, CM_AST_IF,
                                               cm_span_through(start->span, end_span));
        if (!node) {
            return NULL;
        }
        node->as.if_stmt.cond = cond;
        node->as.if_stmt.then_branch = then_branch;
        node->as.if_stmt.else_branch = else_branch;
        return node;
    }
    if (cm_parser_accept(p, CM_TOK_KW_WHILE)) {
        CmAstNode *cond = cm_parse_condition(p);
        if (!cond) {
            return NULL;
        }
        CmAstNode *body = cm_parse_statement(p);
        if (!body) {
            return NULL;
        }
        CmAstNode *node = cm_parser_alloc_node(p, CM_AST_WHILE,
                                               cm_span_through(start->span, body->span));
        if (!node) {
            return NULL;
        }
        node->as.while_stmt.cond = cond;
        node->as.while_stmt.body = body;
        return node;
    }
    if (cm_parser_accept(p, CM_TOK_KW_FOR)) {
        return cm_parse_for_statement(p, start);
    }
    if (start->kind == CM_TOK_KW_BREAK || start->kind == CM_TOK_KW_CONTINUE) {
        cm_parser_advance(p);
        const CmToken *end = cm_parser_expect(p, CM_TOK_SEMI);
        if (!end) {
            return NULL;
        }
        CmAstNode *node = cm_parser_alloc_node(p, CM_AST_JUMP,
                                               cm_span_through(start->span, end->span));
        if (!node) {
            return NULL;
        }
        node->as.jump.kind = (start->kind == CM_TOK_KW_CONTINUE) ? CM_JUMP_CONTINUE : CM_JUMP_BREAK;
        return node;
    }
    if (cm_parser_accept(p, CM_TOK_KW_RETURN)) {
        CmAstNode *expr = cm_parse_optional_expression(p, CM_TOK_SEMI);
        if (p->abort_external || p->oom) {
            return NULL;
        }
        const CmToken *end = cm_parser_expect(p, CM_TOK_SEMI);
        if (!end) {
            return NULL;
        }
        CmAstNode *node = cm_parser_alloc_node(p, CM_AST_RETURN,
                                               cm_span_through(start->span, end->span));
        if (!node) {
            return NULL;
        }
        node->as.ret.expr = expr;
        return node;
    }

    CmAstNode *expr = cm_parse_optional_expression(p, CM_TOK_SEMI);
    if (p->abort_external || p->oom) {
        return NULL;
    }
    const CmToken *end = cm_parser_expect(p, CM_TOK_SEMI);
    if (!end) {
        return NULL;
    }
    CmAstNode *node = cm_parser_alloc_node(p, CM_AST_EXPR_STMT,
                                           cm_span_through(start->span, end->span));
    if (!node) {
        return NULL;
    }
    node->as.expr_stmt.expr = expr;
    return node;
}

static CmAstNode *cm_parse_statement(CmParser *p) {
    if (!cm_parser_enter(p)) {
        return NULL;
    }
    CmAstNode *stmt = cm_parse_read_statement(p);
    p->depth--;
    return stmt;
}

static CmAstNode *cm_parse_block(CmParser *p) {
    const CmToken *start = cm_parser_expect(p, CM_TOK_LBRACE);
    if (!start) {
        return NULL;
    }
    CmNodeVec items = {NULL, 0u, 0u};
    while (cm_parser_current(p)->kind != CM_TOK_RBRACE &&
           cm_parser_current(p)->kind != CM_TOK_EOF) {
        CmAstNode *item = (cm_parser_current(p)->kind == CM_TOK_KW_INT)
                              ? cm_parse_local(p)
                              : cm_parse_statement(p);
        if (!item) {
            cm_nodevec_destroy(&items);
            return NULL;
        }
        if (!cm_nodevec_push(&items, item)) {
            cm_nodevec_destroy(&items);
            cm_parser_oom(p);
            return NULL;
        }
    }
    const CmToken *close = cm_parser_expect(p, CM_TOK_RBRACE);
    if (!close) {
        cm_nodevec_destroy(&items);
        return NULL;
    }
    size_t item_count = 0u;
    bool ok = false;
    CmAstNode **item_arr = cm_nodevec_finish(&items, p, &item_count, &ok);
    if (!ok) {
        return NULL;
    }
    CmAstNode *block = cm_parser_alloc_node(p, CM_AST_BLOCK,
                                            cm_span_through(start->span, close->span));
    if (!block) {
        return NULL;
    }
    block->as.block.items = item_arr;
    block->as.block.item_count = item_count;
    return block;
}

static CmAstNode *cm_parse_external(CmParser *p) {
    CmTokenKind start_kind = cm_parser_current(p)->kind;
    if (start_kind != CM_TOK_KW_INT && start_kind != CM_TOK_KW_VOID) {
        cm_parser_fail(p, CM_DIAG_SYNTAX_ERROR, cm_parser_current(p),
                       "expected a function declaration or definition");
        return NULL;
    }
    const CmToken *start = cm_parser_advance(p);
    CmCategory ret_type = (start->kind == CM_TOK_KW_VOID) ? CM_CAT_VOID : CM_CAT_INT;

    CmAstNode *name = cm_parse_declared_name(p);
    if (!name) {
        return NULL;
    }
    CmTokenKind after_name = cm_parser_current(p)->kind;
    if (after_name == CM_TOK_SEMI || after_name == CM_TOK_ASSIGN || after_name == CM_TOK_COMMA) {
        cm_parser_fail(p, CM_DIAG_UNSUPPORTED_FEATURE, &p->tokens[p->index - 1u],
                       "global objects are outside C Minor");
        return NULL;
    }
    if (!cm_parser_expect(p, CM_TOK_LPAREN)) {
        return NULL;
    }

    CmNodeVec params = {NULL, 0u, 0u};
    const CmToken *unnamed = NULL;
    if (!cm_parser_accept(p, CM_TOK_KW_VOID)) {
        for (;;) {
            const CmToken *param_tok = cm_parser_expect(p, CM_TOK_KW_INT);
            if (!param_tok) {
                cm_nodevec_destroy(&params);
                return NULL;
            }
            CmAstNode *param_name = NULL;
            CmTokenKind cur_kind = cm_parser_current(p)->kind;
            if (cur_kind == CM_TOK_IDENTIFIER || cur_kind == CM_TOK_STAR) {
                param_name = cm_parse_declared_name(p);
                if (!param_name) {
                    cm_nodevec_destroy(&params);
                    return NULL;
                }
            } else if (!unnamed) {
                unnamed = param_tok;
            }
            CmSpan pspan = param_name ? cm_span_through(param_tok->span, param_name->span)
                                      : param_tok->span;
            CmAstNode *pnode = cm_parser_alloc_node(p, CM_AST_PARAM, pspan);
            if (!pnode) {
                cm_nodevec_destroy(&params);
                return NULL;
            }
            pnode->as.param.name = param_name;
            if (!cm_nodevec_push(&params, pnode)) {
                cm_nodevec_destroy(&params);
                cm_parser_oom(p);
                return NULL;
            }
            if (!cm_parser_accept(p, CM_TOK_COMMA)) {
                break;
            }
        }
    }

    if (!cm_parser_expect(p, CM_TOK_RPAREN)) {
        cm_nodevec_destroy(&params);
        return NULL;
    }

    if (cm_parser_accept(p, CM_TOK_SEMI)) {
        const CmToken *end_tok = &p->tokens[p->index - 1u];
        size_t param_count = 0u;
        bool ok = false;
        CmAstNode **param_arr = cm_nodevec_finish(&params, p, &param_count, &ok);
        if (!ok) {
            return NULL;
        }
        CmAstNode *fn = cm_parser_alloc_node(p, CM_AST_FUNCTION,
                                             cm_span_through(start->span, end_tok->span));
        if (!fn) {
            return NULL;
        }
        fn->as.function.return_type = ret_type;
        fn->as.function.name = name;
        fn->as.function.params = param_arr;
        fn->as.function.param_count = param_count;
        fn->as.function.body = NULL;
        return fn;
    }

    if (cm_parser_current(p)->kind == CM_TOK_LBRACE && unnamed != NULL) {
        cm_nodevec_destroy(&params);
        cm_parser_fail(p, CM_DIAG_SYNTAX_ERROR, unnamed,
                       "function definition parameters require names");
        return NULL;
    }

    CmAstNode *body = cm_parse_block(p);
    if (!body) {
        cm_nodevec_destroy(&params);
        return NULL;
    }
    size_t param_count = 0u;
    bool ok = false;
    CmAstNode **param_arr = cm_nodevec_finish(&params, p, &param_count, &ok);
    if (!ok) {
        return NULL;
    }
    CmAstNode *fn = cm_parser_alloc_node(p, CM_AST_FUNCTION,
                                         cm_span_through(start->span, body->span));
    if (!fn) {
        return NULL;
    }
    fn->as.function.return_type = ret_type;
    fn->as.function.name = name;
    fn->as.function.params = param_arr;
    fn->as.function.param_count = param_count;
    fn->as.function.body = body;
    return fn;
}

static void cm_parser_recover_external(CmParser *p, size_t start) {
    /* Resume at a plausible file-level function header, past the failing start. */
    size_t braces = 0u;
    p->index = start;
    while (cm_parser_current(p)->kind != CM_TOK_EOF) {
        CmTokenKind kind = cm_parser_current(p)->kind;
        if (p->index > start && braces == 0u &&
            (kind == CM_TOK_KW_INT || kind == CM_TOK_KW_VOID) &&
            p->index + 1u < p->token_count &&
            p->tokens[p->index + 1u].kind == CM_TOK_IDENTIFIER &&
            p->index + 2u < p->token_count &&
            p->tokens[p->index + 2u].kind == CM_TOK_LPAREN) {
            return;
        }
        if (kind == CM_TOK_LBRACE) {
            braces++;
        } else if (kind == CM_TOK_RBRACE) {
            if (braces > 0u) {
                braces--;
            }
        }
        cm_parser_advance(p);
    }
}

CmResult cm_parse(const CmTokenList *tokens, CmAstProgram *out, CmDiagList *diags) {
    if (!out) {
        if (diags != NULL) {
            cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, NULL, "null AST program");
        }
        return CM_ERR_INTERNAL;
    }

    cm_arena_init(&out->arena, 0u);
    out->root = NULL;
    out->node_count = 0u;

    if (!tokens || !tokens->items || tokens->count == 0u ||
        tokens->items[tokens->count - 1u].kind != CM_TOK_EOF) {
        if (diags != NULL) {
            cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, NULL, "invalid token stream");
        }
        cm_ast_destroy(out);
        return CM_ERR_INTERNAL;
    }

    CmParser p;
    p.tokens = tokens->items;
    p.token_count = tokens->count;
    p.index = 0u;
    p.depth = 0u;
    p.ast = out;
    p.diags = diags;
    p.cached_src_path = NULL;
    p.cached_ast_path = NULL;
    p.error_count = 0u;
    p.abort_external = false;
    p.fatal_limit = false;
    p.oom = false;

    CmSpan first_span = cm_parser_current(&p)->span;
    CmAstNode *prog_node = cm_parser_alloc_node(&p, CM_AST_PROGRAM, first_span);
    if (!prog_node) {
        cm_ast_destroy(out);
        return p.fatal_limit ? CM_ERR_LIMIT : CM_ERR_OOM;
    }

    CmNodeVec functions = {NULL, 0u, 0u};
    while (cm_parser_current(&p)->kind != CM_TOK_EOF) {
        size_t start = p.index;
        CmAstNode *fn = cm_parse_external(&p);
        if (p.oom) {
            cm_nodevec_destroy(&functions);
            cm_ast_destroy(out);
            return CM_ERR_OOM;
        }
        if (p.abort_external) {
            if (p.error_count >= CM_MAX_SYNTAX_ERRORS || p.fatal_limit) {
                break;
            }
            cm_parser_recover_external(&p, start);
            p.abort_external = false;
            p.depth = 0u;
            continue;
        }
        if (!cm_nodevec_push(&functions, fn)) {
            cm_nodevec_destroy(&functions);
            cm_parser_oom(&p);
            cm_ast_destroy(out);
            return CM_ERR_OOM;
        }
    }

    if (p.oom) {
        cm_nodevec_destroy(&functions);
        cm_ast_destroy(out);
        return CM_ERR_OOM;
    }
    if (p.error_count > 0u) {
        cm_nodevec_destroy(&functions);
        cm_ast_destroy(out);
        return p.fatal_limit ? CM_ERR_LIMIT : CM_ERR_SOURCE;
    }

    size_t fn_count = 0u;
    bool ok = false;
    CmAstNode **fn_arr = cm_nodevec_finish(&functions, &p, &fn_count, &ok);
    if (!ok) {
        cm_ast_destroy(out);
        return CM_ERR_OOM;
    }

    prog_node->span = cm_span_through(first_span, cm_parser_current(&p)->span);
    prog_node->span.path = cm_parser_intern_path(&p, first_span.path);
    if (!prog_node->span.path) {
        cm_ast_destroy(out);
        return CM_ERR_OOM;
    }
    prog_node->as.program.functions = fn_arr;
    prog_node->as.program.function_count = fn_count;
    out->root = prog_node;
    return CM_OK;
}
