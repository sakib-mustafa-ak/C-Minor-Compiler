#ifndef CMINOR_TOKENS_H
#define CMINOR_TOKENS_H

#include "arena.h"
#include "common.h"
#include "diagnostics.h"

typedef enum CmTokenKind {
    CM_TOK_EOF = 0,
    CM_TOK_IDENTIFIER,
    CM_TOK_INTEGER,
    /* Keywords (9) */
    CM_TOK_KW_INT,
    CM_TOK_KW_VOID,
    CM_TOK_KW_IF,
    CM_TOK_KW_ELSE,
    CM_TOK_KW_WHILE,
    CM_TOK_KW_FOR,
    CM_TOK_KW_BREAK,
    CM_TOK_KW_CONTINUE,
    CM_TOK_KW_RETURN,
    /* Punctuators and operators (21) */
    CM_TOK_LBRACE,
    CM_TOK_RBRACE,
    CM_TOK_LPAREN,
    CM_TOK_RPAREN,
    CM_TOK_SEMI,
    CM_TOK_COMMA,
    CM_TOK_PLUS,
    CM_TOK_MINUS,
    CM_TOK_STAR,
    CM_TOK_SLASH,
    CM_TOK_PERCENT,
    CM_TOK_LT,
    CM_TOK_LE,
    CM_TOK_GT,
    CM_TOK_GE,
    CM_TOK_EQ,
    CM_TOK_NE,
    CM_TOK_BANG,
    CM_TOK_AND_AND,
    CM_TOK_OR_OR,
    CM_TOK_ASSIGN
} CmTokenKind;

typedef struct CmToken {
    CmTokenKind kind;
    const char *text;
    size_t text_len;
    CmSpan span;
} CmToken;

typedef struct CmTokenList {
    CmArena arena;
    CmToken *items;
    size_t count;
    size_t cap;
} CmTokenList;

const char *cm_token_kind_name(CmTokenKind kind);

#endif /* CMINOR_TOKENS_H */
