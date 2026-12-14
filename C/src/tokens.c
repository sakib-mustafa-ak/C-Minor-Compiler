#include "tokens.h"
#include "lexer.h"

#include <stdlib.h>

const char *cm_token_kind_name(CmTokenKind kind) {
    switch (kind) {
    case CM_TOK_EOF:
        return "EOF";
    case CM_TOK_IDENTIFIER:
        return "identifier";
    case CM_TOK_INTEGER:
        return "integer";
    case CM_TOK_KW_INT:
        return "int";
    case CM_TOK_KW_VOID:
        return "void";
    case CM_TOK_KW_IF:
        return "if";
    case CM_TOK_KW_ELSE:
        return "else";
    case CM_TOK_KW_WHILE:
        return "while";
    case CM_TOK_KW_FOR:
        return "for";
    case CM_TOK_KW_BREAK:
        return "break";
    case CM_TOK_KW_CONTINUE:
        return "continue";
    case CM_TOK_KW_RETURN:
        return "return";
    case CM_TOK_LBRACE:
        return "{";
    case CM_TOK_RBRACE:
        return "}";
    case CM_TOK_LPAREN:
        return "(";
    case CM_TOK_RPAREN:
        return ")";
    case CM_TOK_SEMI:
        return ";";
    case CM_TOK_COMMA:
        return ",";
    case CM_TOK_PLUS:
        return "+";
    case CM_TOK_MINUS:
        return "-";
    case CM_TOK_STAR:
        return "*";
    case CM_TOK_SLASH:
        return "/";
    case CM_TOK_PERCENT:
        return "%";
    case CM_TOK_LT:
        return "<";
    case CM_TOK_LE:
        return "<=";
    case CM_TOK_GT:
        return ">";
    case CM_TOK_GE:
        return ">=";
    case CM_TOK_EQ:
        return "==";
    case CM_TOK_NE:
        return "!=";
    case CM_TOK_BANG:
        return "!";
    case CM_TOK_AND_AND:
        return "&&";
    case CM_TOK_OR_OR:
        return "||";
    case CM_TOK_ASSIGN:
        return "=";
    }
    return "<unknown>";
}

static bool cm_append_py_repr(CmStrBuf *out, const char *text, size_t len) {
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

CmResult cm_tokens_dump(const CmTokenList *tokens, CmStrBuf *out) {
    if (!tokens || !out) {
        return CM_ERR_INTERNAL;
    }
    if (tokens->count == 0u) {
        return cm_sb_append_char(out, '\n') ? CM_OK : CM_ERR_OOM;
    }
    for (size_t i = 0u; i < tokens->count; i++) {
        const CmToken *tok = &tokens->items[i];
        const char *path = tok->span.path ? tok->span.path : "<input>";
        const char *kind = cm_token_kind_name(tok->kind);
        const char *text = tok->text ? tok->text : "";
        size_t text_len = tok->text ? tok->text_len : 0u;
        if (!cm_sb_appendf(out, "%s:%zu:%zu-%zu:%zu %s ",
                           path,
                           tok->span.start.line,
                           tok->span.start.column,
                           tok->span.end.line,
                           tok->span.end.column,
                           kind)) {
            return CM_ERR_OOM;
        }
        if (!cm_append_py_repr(out, text, text_len)) {
            return CM_ERR_OOM;
        }
        if (!cm_sb_append_char(out, '\n')) {
            return CM_ERR_OOM;
        }
    }
    return CM_OK;
}

void cm_tokens_destroy(CmTokenList *tokens) {
    if (!tokens) {
        return;
    }
    free(tokens->items);
    cm_arena_destroy(&tokens->arena);
    tokens->items = NULL;
    tokens->count = 0u;
    tokens->cap = 0u;
}
