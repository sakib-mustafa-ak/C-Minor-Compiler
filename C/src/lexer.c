#include "lexer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct CmLexer {
    const char *data;
    size_t len;
    const char *path;
    CmPosition pos;
    bool line_has_token;
    CmTokenList *out;
    CmDiagList *diags;
} CmLexer;

typedef struct CmKeywordEntry {
    const char *text;
    size_t len;
    CmTokenKind kind;
} CmKeywordEntry;

typedef struct CmWordEntry {
    const char *text;
    size_t len;
} CmWordEntry;

typedef enum CmPunctClass {
    CM_PUNCT_SUPPORTED = 0,
    CM_PUNCT_UNSUPPORTED,
    CM_PUNCT_DIRECTIVE
} CmPunctClass;

typedef struct CmPunctEntry {
    const char *text;
    size_t len;
    CmPunctClass pclass;
    CmTokenKind kind;
} CmPunctEntry;

static const CmKeywordEntry CM_KEYWORDS[] = {
    {"int", 3u, CM_TOK_KW_INT},
    {"void", 4u, CM_TOK_KW_VOID},
    {"if", 2u, CM_TOK_KW_IF},
    {"else", 4u, CM_TOK_KW_ELSE},
    {"while", 5u, CM_TOK_KW_WHILE},
    {"for", 3u, CM_TOK_KW_FOR},
    {"break", 5u, CM_TOK_KW_BREAK},
    {"continue", 8u, CM_TOK_KW_CONTINUE},
    {"return", 6u, CM_TOK_KW_RETURN},
};

/* C23 reserved words (matching Python/compiler/lexer.py RESERVED). */
static const CmWordEntry CM_RESERVED_WORDS[] = {
    {"alignas", 7u},
    {"alignof", 7u},
    {"auto", 4u},
    {"bool", 4u},
    {"case", 4u},
    {"char", 4u},
    {"const", 5u},
    {"constexpr", 9u},
    {"default", 7u},
    {"do", 2u},
    {"double", 6u},
    {"enum", 4u},
    {"extern", 6u},
    {"false", 5u},
    {"float", 5u},
    {"goto", 4u},
    {"inline", 6u},
    {"long", 4u},
    {"nullptr", 7u},
    {"register", 8u},
    {"restrict", 8u},
    {"short", 5u},
    {"signed", 6u},
    {"sizeof", 6u},
    {"static", 6u},
    {"static_assert", 13u},
    {"struct", 6u},
    {"switch", 6u},
    {"thread_local", 12u},
    {"true", 4u},
    {"typedef", 7u},
    {"typeof", 6u},
    {"typeof_unqual", 13u},
    {"union", 5u},
    {"unsigned", 8u},
    {"volatile", 8u},
    {"_Alignas", 8u},
    {"_Alignof", 8u},
    {"_Atomic", 7u},
    {"_BitInt", 7u},
    {"_Bool", 5u},
    {"_Complex", 8u},
    {"_Decimal32", 10u},
    {"_Decimal64", 10u},
    {"_Decimal128", 11u},
    {"_Generic", 8u},
    {"_Imaginary", 10u},
    {"_Noreturn", 9u},
    {"_Static_assert", 14u},
    {"_Thread_local", 13u},
};

/* Ordered longest-first so multi-character operators never split. */
static const CmPunctEntry CM_PUNCTUATORS[] = {
    {"%:%:", 4u, CM_PUNCT_DIRECTIVE, CM_TOK_EOF},

    {"<<=", 3u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {">>=", 3u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"...", 3u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},

    {"<=", 2u, CM_PUNCT_SUPPORTED, CM_TOK_LE},
    {">=", 2u, CM_PUNCT_SUPPORTED, CM_TOK_GE},
    {"==", 2u, CM_PUNCT_SUPPORTED, CM_TOK_EQ},
    {"!=", 2u, CM_PUNCT_SUPPORTED, CM_TOK_NE},
    {"&&", 2u, CM_PUNCT_SUPPORTED, CM_TOK_AND_AND},
    {"||", 2u, CM_PUNCT_SUPPORTED, CM_TOK_OR_OR},
    {"++", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"--", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"+=", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"-=", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"*=", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"/=", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"%=", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"<<", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {">>", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"&=", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"|=", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"^=", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"->", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"<:", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {":>", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"<%", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"%>", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"::", 2u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"%:", 2u, CM_PUNCT_DIRECTIVE, CM_TOK_EOF},
    {"##", 2u, CM_PUNCT_DIRECTIVE, CM_TOK_EOF},

    {"{", 1u, CM_PUNCT_SUPPORTED, CM_TOK_LBRACE},
    {"}", 1u, CM_PUNCT_SUPPORTED, CM_TOK_RBRACE},
    {"(", 1u, CM_PUNCT_SUPPORTED, CM_TOK_LPAREN},
    {")", 1u, CM_PUNCT_SUPPORTED, CM_TOK_RPAREN},
    {";", 1u, CM_PUNCT_SUPPORTED, CM_TOK_SEMI},
    {",", 1u, CM_PUNCT_SUPPORTED, CM_TOK_COMMA},
    {"+", 1u, CM_PUNCT_SUPPORTED, CM_TOK_PLUS},
    {"-", 1u, CM_PUNCT_SUPPORTED, CM_TOK_MINUS},
    {"*", 1u, CM_PUNCT_SUPPORTED, CM_TOK_STAR},
    {"/", 1u, CM_PUNCT_SUPPORTED, CM_TOK_SLASH},
    {"%", 1u, CM_PUNCT_SUPPORTED, CM_TOK_PERCENT},
    {"<", 1u, CM_PUNCT_SUPPORTED, CM_TOK_LT},
    {">", 1u, CM_PUNCT_SUPPORTED, CM_TOK_GT},
    {"!", 1u, CM_PUNCT_SUPPORTED, CM_TOK_BANG},
    {"=", 1u, CM_PUNCT_SUPPORTED, CM_TOK_ASSIGN},
    {"&", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"|", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"^", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"~", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"?", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {":", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"[", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"]", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {".", 1u, CM_PUNCT_UNSUPPORTED, CM_TOK_EOF},
    {"#", 1u, CM_PUNCT_DIRECTIVE, CM_TOK_EOF},
};

static bool cm_is_ident_start(unsigned char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
}

static bool cm_is_digit(unsigned char ch) {
    return ch >= '0' && ch <= '9';
}

static bool cm_is_ident_cont(unsigned char ch) {
    return cm_is_ident_start(ch) || cm_is_digit(ch);
}

static void cm_lex_advance(CmLexer *lx, size_t length) {
    CmPosition start = lx->pos;
    size_t lines = 0u;
    size_t last_nl = 0u;
    for (size_t i = 0u; i < length; i++) {
        if (lx->data[start.offset + i] == '\n') {
            lines++;
            last_nl = i;
        }
    }
    size_t column;
    if (lines > 0u) {
        column = length - last_nl;
        lx->line_has_token = false;
    } else {
        column = start.column + length;
    }
    lx->pos.offset = start.offset + length;
    lx->pos.line = start.line + lines;
    lx->pos.column = column;
}

static CmResult cm_lex_oom(CmLexer *lx) {
    if (lx->diags != NULL) {
        cm_diags_add_simple(lx->diags, CM_DIAG_LIMIT_ERROR, lx->path, "available memory exhausted");
    }
    cm_tokens_destroy(lx->out);
    return CM_ERR_OOM;
}

static CmResult cm_lex_fail(CmLexer *lx, CmPosition start, CmDiagCode code, const char *message) {
    CmSpan span = {lx->path, start, lx->pos};
    if (lx->diags != NULL && !cm_diags_add(lx->diags, code, span, message)) {
        cm_tokens_destroy(lx->out);
        return CM_ERR_OOM;
    }
    cm_tokens_destroy(lx->out);
    return CM_ERR_SOURCE;
}

static CmResult cm_lex_push_token(CmLexer *lx,
                                  CmTokenKind kind,
                                  const char *text,
                                  size_t text_len,
                                  CmSpan span) {
    CmTokenList *list = lx->out;
    if (list->count == list->cap) {
        size_t next_cap = (list->cap == 0u) ? 64u : (list->cap * 2u);
        size_t alloc_bytes = 0u;
        if (next_cap < list->cap || !cm_checked_mul(next_cap, sizeof(CmToken), &alloc_bytes)) {
            return cm_lex_oom(lx);
        }
        CmToken *next_items = realloc(list->items, alloc_bytes);
        if (!next_items) {
            return cm_lex_oom(lx);
        }
        list->items = next_items;
        list->cap = next_cap;
    }
    CmToken *dst = &list->items[list->count++];
    dst->kind = kind;
    dst->text = text;
    dst->text_len = text_len;
    dst->span = span;
    return CM_OK;
}

static CmResult cm_lex_comment(CmLexer *lx, size_t end_offset) {
    for (size_t i = lx->pos.offset; i < end_offset; i++) {
        unsigned char ch = (unsigned char)lx->data[i];
        if (ch == '\0' || ch >= 0x80u) {
            cm_lex_advance(lx, i - lx->pos.offset);
            CmPosition start = lx->pos;
            cm_lex_advance(lx, 1u);
            return cm_lex_fail(lx, start, CM_DIAG_LEXICAL_ERROR,
                               (ch == '\0') ? "embedded NUL byte in source"
                                            : "non-ASCII source character");
        }
    }
    cm_lex_advance(lx, end_offset - lx->pos.offset);
    return CM_OK;
}

static bool cm_match_line_splice(const char *data, size_t len, size_t offset, size_t *out_len) {
    if (offset >= len || data[offset] != '\\') {
        return false;
    }
    if (offset + 1u < len && data[offset + 1u] == '\n') {
        *out_len = 2u;
        return true;
    }
    if (offset + 2u < len && data[offset + 1u] == '\r' && data[offset + 2u] == '\n') {
        *out_len = 3u;
        return true;
    }
    return false;
}

static bool cm_match_quote_prefix(const char *data,
                                  size_t len,
                                  size_t offset,
                                  size_t *out_prefix_len,
                                  char *out_quote) {
    if (offset >= len) {
        return false;
    }
    char c0 = data[offset];
    if (c0 == '\'' || c0 == '"') {
        *out_prefix_len = 1u;
        *out_quote = c0;
        return true;
    }
    if ((c0 == 'u' || c0 == 'U' || c0 == 'L') && offset + 1u < len) {
        char c1 = data[offset + 1u];
        if (c1 == '\'' || c1 == '"') {
            *out_prefix_len = 2u;
            *out_quote = c1;
            return true;
        }
    }
    if (c0 == 'u' && offset + 2u < len && data[offset + 1u] == '8') {
        char c2 = data[offset + 2u];
        if (c2 == '\'' || c2 == '"') {
            *out_prefix_len = 3u;
            *out_quote = c2;
            return true;
        }
    }
    return false;
}

static CmResult cm_lex_quoted(CmLexer *lx, CmPosition start, size_t prefix_len, char quote_char) {
    cm_lex_advance(lx, prefix_len);
    bool escaped = false;
    while (lx->pos.offset < lx->len) {
        size_t splice_len = 0u;
        if (cm_match_line_splice(lx->data, lx->len, lx->pos.offset, &splice_len)) {
            CmPosition splice = lx->pos;
            cm_lex_advance(lx, splice_len);
            return cm_lex_fail(lx, splice, CM_DIAG_UNSUPPORTED_LINE_SPLICING,
                               "line splicing is outside C Minor");
        }
        unsigned char ch = (unsigned char)lx->data[lx->pos.offset];
        if (ch == '\r' || ch == '\n') {
            break;
        }
        if (ch == '\0' || ch >= 0x80u) {
            CmPosition invalid = lx->pos;
            cm_lex_advance(lx, 1u);
            return cm_lex_fail(lx, invalid, CM_DIAG_LEXICAL_ERROR,
                               (ch == '\0') ? "embedded NUL byte in source"
                                            : "non-ASCII source character");
        }
        cm_lex_advance(lx, 1u);
        if ((char)ch == quote_char && !escaped) {
            return cm_lex_fail(lx, start, CM_DIAG_UNSUPPORTED_FEATURE,
                               "quoted literals are outside C Minor");
        }
        escaped = ((char)ch == '\\') && !escaped;
    }
    return cm_lex_fail(lx, start, CM_DIAG_LEXICAL_ERROR, "unterminated quoted literal");
}

static bool cm_lookup_keyword(const char *s, size_t len, const CmKeywordEntry **out_entry) {
    size_t count = sizeof(CM_KEYWORDS) / sizeof(CM_KEYWORDS[0]);
    for (size_t i = 0u; i < count; i++) {
        if (CM_KEYWORDS[i].len == len && memcmp(CM_KEYWORDS[i].text, s, len) == 0) {
            *out_entry = &CM_KEYWORDS[i];
            return true;
        }
    }
    return false;
}

static bool cm_is_reserved_word(const char *s, size_t len) {
    size_t count = sizeof(CM_RESERVED_WORDS) / sizeof(CM_RESERVED_WORDS[0]);
    for (size_t i = 0u; i < count; i++) {
        if (CM_RESERVED_WORDS[i].len == len && memcmp(CM_RESERVED_WORDS[i].text, s, len) == 0) {
            return true;
        }
    }
    return false;
}

static bool cm_is_valid_decimal_int(const char *s, size_t len) {
    if (len == 0u) {
        return false;
    }
    if (len == 1u) {
        return s[0] >= '0' && s[0] <= '9';
    }
    if (s[0] < '1' || s[0] > '9') {
        return false;
    }
    for (size_t i = 1u; i < len; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
    }
    if (len > 10u) {
        return false;
    }
    if (len == 10u && memcmp(s, "2147483647", 10u) > 0) {
        return false;
    }
    return true;
}

static const CmPunctEntry *cm_match_punctuator(const char *data, size_t len, size_t offset) {
    size_t count = sizeof(CM_PUNCTUATORS) / sizeof(CM_PUNCTUATORS[0]);
    for (size_t i = 0u; i < count; i++) {
        const CmPunctEntry *e = &CM_PUNCTUATORS[i];
        if (offset + e->len <= len && memcmp(data + offset, e->text, e->len) == 0) {
            return e;
        }
    }
    return NULL;
}

static CmResult cm_lex_token(CmLexer *lx) {
    CmPosition start = lx->pos;
    size_t off = start.offset;

    size_t splice_len = 0u;
    if (cm_match_line_splice(lx->data, lx->len, off, &splice_len)) {
        cm_lex_advance(lx, splice_len);
        return cm_lex_fail(lx, start, CM_DIAG_UNSUPPORTED_LINE_SPLICING,
                           "line splicing is outside C Minor");
    }

    size_t quote_prefix_len = 0u;
    char quote_char = '\0';
    if (cm_match_quote_prefix(lx->data, lx->len, off, &quote_prefix_len, &quote_char)) {
        return cm_lex_quoted(lx, start, quote_prefix_len, quote_char);
    }

    unsigned char ch = (unsigned char)lx->data[off];
    if (cm_is_ident_start(ch)) {
        size_t pos = off + 1u;
        while (pos < lx->len && cm_is_ident_cont((unsigned char)lx->data[pos])) {
            pos++;
        }
        size_t tok_len = pos - off;
        cm_lex_advance(lx, tok_len);

        const CmKeywordEntry *kw = NULL;
        if (cm_lookup_keyword(lx->data + off, tok_len, &kw)) {
            lx->line_has_token = true;
            CmSpan span = {lx->path, start, lx->pos};
            return cm_lex_push_token(lx, kw->kind, kw->text, kw->len, span);
        }
        if (cm_is_reserved_word(lx->data + off, tok_len)) {
            char msg[96];
            snprintf(msg, sizeof(msg), "keyword '%.*s' is outside C Minor", (int)tok_len, lx->data + off);
            return cm_lex_fail(lx, start, CM_DIAG_UNSUPPORTED_FEATURE, msg);
        }
        char *copy = cm_arena_strndup(&lx->out->arena, lx->data + off, tok_len);
        if (!copy) {
            return cm_lex_oom(lx);
        }
        lx->line_has_token = true;
        CmSpan span = {lx->path, start, lx->pos};
        return cm_lex_push_token(lx, CM_TOK_IDENTIFIER, copy, tok_len, span);
    }

    if (cm_is_digit(ch) ||
        (ch == '.' && off + 1u < lx->len && cm_is_digit((unsigned char)lx->data[off + 1u]))) {
        size_t pos = off + (ch == '.' ? 2u : 1u);
        while (pos < lx->len) {
            unsigned char c = (unsigned char)lx->data[pos];
            if ((c == 'e' || c == 'E' || c == 'p' || c == 'P') &&
                pos + 1u < lx->len &&
                (lx->data[pos + 1u] == '+' || lx->data[pos + 1u] == '-')) {
                pos += 2u;
            } else if (c == '\'' &&
                       pos + 1u < lx->len &&
                       cm_is_ident_cont((unsigned char)lx->data[pos + 1u])) {
                pos += 2u;
            } else if (cm_is_ident_cont(c) || c == '.') {
                pos += 1u;
            } else {
                break;
            }
        }
        size_t tok_len = pos - off;
        cm_lex_advance(lx, tok_len);
        if (!cm_is_valid_decimal_int(lx->data + off, tok_len)) {
            char preview[44];
            if (tok_len > 40u) {
                memcpy(preview, lx->data + off, 40u);
                memcpy(preview + 40u, "...", 4u);
            } else {
                memcpy(preview, lx->data + off, tok_len);
                preview[tok_len] = '\0';
            }
            char msg[128];
            snprintf(msg, sizeof(msg), "integer literal '%s' is outside C Minor", preview);
            return cm_lex_fail(lx, start, CM_DIAG_UNSUPPORTED_FEATURE, msg);
        }
        char *copy = cm_arena_strndup(&lx->out->arena, lx->data + off, tok_len);
        if (!copy) {
            return cm_lex_oom(lx);
        }
        lx->line_has_token = true;
        CmSpan span = {lx->path, start, lx->pos};
        return cm_lex_push_token(lx, CM_TOK_INTEGER, copy, tok_len, span);
    }

    const CmPunctEntry *punct = cm_match_punctuator(lx->data, lx->len, off);
    if (punct != NULL) {
        cm_lex_advance(lx, punct->len);
        if (punct->pclass == CM_PUNCT_DIRECTIVE) {
            if (!lx->line_has_token) {
                return cm_lex_fail(lx, start, CM_DIAG_UNSUPPORTED_PREPROCESSING_DIRECTIVE,
                                   "preprocessing directives are outside C Minor");
            }
            char msg[96];
            snprintf(msg, sizeof(msg), "unexpected '%s' outside a directive position", punct->text);
            return cm_lex_fail(lx, start, CM_DIAG_LEXICAL_ERROR, msg);
        }
        if (punct->pclass == CM_PUNCT_UNSUPPORTED) {
            char msg[96];
            snprintf(msg, sizeof(msg), "punctuator '%s' is outside C Minor", punct->text);
            return cm_lex_fail(lx, start, CM_DIAG_UNSUPPORTED_FEATURE, msg);
        }
        lx->line_has_token = true;
        CmSpan span = {lx->path, start, lx->pos};
        return cm_lex_push_token(lx, punct->kind, punct->text, punct->len, span);
    }

    cm_lex_advance(lx, 1u);
    if (ch == '\0') {
        return cm_lex_fail(lx, start, CM_DIAG_LEXICAL_ERROR, "embedded NUL byte in source");
    }
    if (ch >= 0x80u) {
        return cm_lex_fail(lx, start, CM_DIAG_LEXICAL_ERROR, "non-ASCII source character");
    }
    char msg[64];
    if (ch >= 0x20u && ch < 0x7fu) {
        snprintf(msg, sizeof(msg), "unexpected source character '%c'", (char)ch);
    } else {
        snprintf(msg, sizeof(msg), "unexpected source character '\\x%02x'", (unsigned int)ch);
    }
    return cm_lex_fail(lx, start, CM_DIAG_LEXICAL_ERROR, msg);
}

static size_t cm_find_block_comment_end(const char *data, size_t len, size_t from) {
    for (size_t i = from; i + 1u < len; i++) {
        if (data[i] == '*' && data[i + 1u] == '/') {
            return i;
        }
    }
    return len;
}

CmResult cm_lex(const CmSource *src, CmTokenList *out, CmDiagList *diags) {
    if (!out) {
        if (diags != NULL) {
            cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, src ? src->path : NULL,
                                "null token list");
        }
        return CM_ERR_INTERNAL;
    }

    cm_arena_init(&out->arena, 0u);
    out->items = NULL;
    out->count = 0u;
    out->cap = 0u;

    if (!src || (src->len > 0u && !src->data)) {
        if (diags != NULL) {
            cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, src ? src->path : NULL,
                                "invalid lexer source");
        }
        cm_tokens_destroy(out);
        return CM_ERR_INTERNAL;
    }

    const char *raw_path = src->path ? src->path : "<input>";
    char *path_copy = cm_arena_strdup(&out->arena, raw_path);
    if (!path_copy) {
        if (diags != NULL) {
            cm_diags_add_simple(diags, CM_DIAG_LIMIT_ERROR, raw_path,
                                "available memory exhausted");
        }
        cm_tokens_destroy(out);
        return CM_ERR_OOM;
    }

    CmLexer lx;
    lx.data = src->data ? src->data : "";
    lx.len = src->len;
    lx.path = path_copy;
    lx.pos.offset = 0u;
    lx.pos.line = 1u;
    lx.pos.column = 1u;
    lx.line_has_token = false;
    lx.out = out;
    lx.diags = diags;

    while (lx.pos.offset < lx.len) {
        size_t off = lx.pos.offset;
        unsigned char c = (unsigned char)lx.data[off];

        if (c == '\r' && off + 1u < lx.len && lx.data[off + 1u] == '\n') {
            cm_lex_advance(&lx, 2u);
        } else if (c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\n') {
            cm_lex_advance(&lx, 1u);
        } else if (c == '/' && off + 1u < lx.len && lx.data[off + 1u] == '/') {
            const void *nl = memchr(lx.data + off + 2u, '\n', lx.len - (off + 2u));
            size_t end = nl ? (size_t)((const char *)nl - lx.data) : lx.len;
            CmResult rc = cm_lex_comment(&lx, end);
            if (rc != CM_OK) {
                return rc;
            }
        } else if (c == '/' && off + 1u < lx.len && lx.data[off + 1u] == '*') {
            size_t end = cm_find_block_comment_end(lx.data, lx.len, off + 2u);
            if (end == lx.len) {
                CmPosition start = lx.pos;
                cm_lex_advance(&lx, lx.len - off);
                return cm_lex_fail(&lx, start, CM_DIAG_LEXICAL_ERROR,
                                   "unterminated block comment");
            }
            CmResult rc = cm_lex_comment(&lx, end + 2u);
            if (rc != CM_OK) {
                return rc;
            }
        } else {
            CmResult rc = cm_lex_token(&lx);
            if (rc != CM_OK) {
                return rc;
            }
        }
    }

    CmSpan eof_span = {lx.path, lx.pos, lx.pos};
    return cm_lex_push_token(&lx, CM_TOK_EOF, "", 0u, eof_span);
}
