#include "common.h"
#include "diagnostics.h"
#include "lexer.h"
#include "source.h"
#include "strbuf.h"
#include "tokens.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void lex_ok(const char *path, const char *text, size_t len, CmTokenList *out) {
    CmDiagList diags;
    CmSource src;
    cm_diags_init(&diags);
    assert(cm_source_from_memory(path, text, len, &src, &diags) == CM_OK);
    CmResult rc = cm_lex(&src, out, &diags);
    assert(rc == CM_OK);
    assert(cm_diags_count(&diags) == 0u);
    cm_source_destroy(&src);
    cm_diags_destroy(&diags);
}

static void expect_lex_error(const char *path,
                             const char *text,
                             size_t len,
                             CmDiagCode expected_code,
                             size_t expected_line,
                             size_t expected_col,
                             size_t expected_end_offset) {
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;

    /* Pre-fill tokens with non-zero pattern to prove cm_lex initializes & cleans up. */
    memset(&tokens, 0xA5, sizeof(tokens));

    cm_diags_init(&diags);
    assert(cm_source_from_memory(path, text, len, &src, &diags) == CM_OK);
    CmResult rc = cm_lex(&src, &tokens, &diags);
    assert(rc == CM_ERR_SOURCE);
    assert(tokens.items == NULL);
    assert(tokens.count == 0u);
    assert(tokens.cap == 0u);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == expected_code);
    assert(diags.items[0].has_span);
    assert(strcmp(diags.items[0].span.path, path) == 0);
    assert(diags.items[0].span.start.line == expected_line);
    assert(diags.items[0].span.start.column == expected_col);
    if (expected_end_offset != (size_t)-1) {
        assert(diags.items[0].span.end.offset == expected_end_offset);
    }

    cm_tokens_destroy(&tokens); /* idempotent on cleaned-up list */
    cm_source_destroy(&src);
    cm_diags_destroy(&diags);
}

static void test_token_kind_names(void) {
    assert(strcmp(cm_token_kind_name(CM_TOK_EOF), "EOF") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_IDENTIFIER), "identifier") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_INTEGER), "integer") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_INT), "int") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_VOID), "void") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_IF), "if") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_ELSE), "else") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_WHILE), "while") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_FOR), "for") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_BREAK), "break") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_CONTINUE), "continue") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_KW_RETURN), "return") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_LBRACE), "{") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_RBRACE), "}") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_LPAREN), "(") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_RPAREN), ")") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_SEMI), ";") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_COMMA), ",") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_PLUS), "+") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_MINUS), "-") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_STAR), "*") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_SLASH), "/") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_PERCENT), "%") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_LT), "<") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_LE), "<=") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_GT), ">") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_GE), ">=") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_EQ), "==") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_NE), "!=") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_BANG), "!") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_AND_AND), "&&") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_OR_OR), "||") == 0);
    assert(strcmp(cm_token_kind_name(CM_TOK_ASSIGN), "=") == 0);
}

static void test_keywords_and_identifiers(void) {
    const char *src =
        "int void if else while for break continue return "
        "intx _int return0 true_ cm_print_int _x09 u8x";
    CmTokenList list;
    lex_ok("kw.cm", src, strlen(src), &list);

    const CmTokenKind expected[] = {
        CM_TOK_KW_INT, CM_TOK_KW_VOID, CM_TOK_KW_IF, CM_TOK_KW_ELSE,
        CM_TOK_KW_WHILE, CM_TOK_KW_FOR, CM_TOK_KW_BREAK, CM_TOK_KW_CONTINUE,
        CM_TOK_KW_RETURN,
        CM_TOK_IDENTIFIER, CM_TOK_IDENTIFIER, CM_TOK_IDENTIFIER,
        CM_TOK_IDENTIFIER, CM_TOK_IDENTIFIER, CM_TOK_IDENTIFIER,
        CM_TOK_IDENTIFIER, CM_TOK_EOF
    };
    assert(list.count == sizeof(expected) / sizeof(expected[0]));
    for (size_t i = 0u; i < list.count; i++) {
        assert(list.items[i].kind == expected[i]);
    }
    assert(strcmp(list.items[15].text, "u8x") == 0);
    cm_tokens_destroy(&list);

    static const char *const reserved[] = {
        "alignas", "alignof", "auto", "bool", "case", "char", "const",
        "constexpr", "default", "do", "double", "enum", "extern", "false",
        "float", "goto", "inline", "long", "nullptr", "register", "restrict",
        "short", "signed", "sizeof", "static", "static_assert", "struct",
        "switch", "thread_local", "true", "typedef", "typeof", "typeof_unqual",
        "union", "unsigned", "volatile", "_Alignas", "_Alignof", "_Atomic",
        "_BitInt", "_Bool", "_Complex", "_Decimal32", "_Decimal64",
        "_Decimal128", "_Generic", "_Imaginary", "_Noreturn", "_Static_assert",
        "_Thread_local"
    };
    for (size_t i = 0u; i < sizeof(reserved) / sizeof(reserved[0]); i++) {
        expect_lex_error("res.cm", reserved[i], strlen(reserved[i]),
                         CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, strlen(reserved[i]));
    }
}

static void test_integers(void) {
    const char *ok_src = "0 1 42 2147483647 -3";
    CmTokenList list;
    lex_ok("int.cm", ok_src, strlen(ok_src), &list);
    assert(list.count == 7u);
    assert(list.items[0].kind == CM_TOK_INTEGER && strcmp(list.items[0].text, "0") == 0);
    assert(list.items[1].kind == CM_TOK_INTEGER && strcmp(list.items[1].text, "1") == 0);
    assert(list.items[2].kind == CM_TOK_INTEGER && strcmp(list.items[2].text, "42") == 0);
    assert(list.items[3].kind == CM_TOK_INTEGER && strcmp(list.items[3].text, "2147483647") == 0);
    assert(list.items[4].kind == CM_TOK_MINUS);
    assert(list.items[5].kind == CM_TOK_INTEGER && strcmp(list.items[5].text, "3") == 0);
    assert(list.items[6].kind == CM_TOK_EOF);
    cm_tokens_destroy(&list);

    static const char *const bad_nums[] = {
        "00", "012", "0x10", "0b10", "0X", "4u", "3LL", "42wb",
        "1.0", "1.5", ".5", "1.", "2e-3", "0x1p+2", "1'000", "1'234",
        "2147483648", "9999999999999999"
    };
    for (size_t i = 0u; i < sizeof(bad_nums) / sizeof(bad_nums[0]); i++) {
        char buf[64];
        snprintf(buf, sizeof(buf), " %s", bad_nums[i]);
        expect_lex_error("example.cm", buf, strlen(buf),
                         CM_DIAG_UNSUPPORTED_FEATURE, 1u, 2u, 1u + strlen(bad_nums[i]));
    }

    char huge[4098];
    huge[0] = ' ';
    memset(huge + 1, '9', 4096u);
    huge[4097] = '\0';
    expect_lex_error("example.cm", huge, 4097u,
                     CM_DIAG_UNSUPPORTED_FEATURE, 1u, 2u, 4097u);
}

static void test_punctuators(void) {
    const char *accepted = "{ } ( ) ; , + - * / % < <= > >= == != ! && || =";
    CmTokenList list;
    lex_ok("punct.cm", accepted, strlen(accepted), &list);
    const CmTokenKind expected[] = {
        CM_TOK_LBRACE, CM_TOK_RBRACE, CM_TOK_LPAREN, CM_TOK_RPAREN,
        CM_TOK_SEMI, CM_TOK_COMMA, CM_TOK_PLUS, CM_TOK_MINUS,
        CM_TOK_STAR, CM_TOK_SLASH, CM_TOK_PERCENT, CM_TOK_LT,
        CM_TOK_LE, CM_TOK_GT, CM_TOK_GE, CM_TOK_EQ,
        CM_TOK_NE, CM_TOK_BANG, CM_TOK_AND_AND, CM_TOK_OR_OR,
        CM_TOK_ASSIGN, CM_TOK_EOF
    };
    assert(list.count == sizeof(expected) / sizeof(expected[0]));
    for (size_t i = 0u; i < list.count; i++) {
        assert(list.items[i].kind == expected[i]);
    }
    cm_tokens_destroy(&list);

    static const char *const unsupported[] = {
        "++", "--", "+=", "-=", "*=", "/=", "%=", "<<", ">>",
        "<<=", ">>=", "&=", "|=", "^=", "->", "...", "&", "|",
        "^", "~", "?", ":", "[", "]", ".", "<:", ":>", "<%", "%>", "::"
    };
    for (size_t i = 0u; i < sizeof(unsupported) / sizeof(unsupported[0]); i++) {
        expect_lex_error("example.cm", unsupported[i], strlen(unsupported[i]),
                         CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, strlen(unsupported[i]));
    }

    /* Two dots is not '...', so longest match is '.' */
    expect_lex_error("example.cm", "..", 2u, CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, 1u);
}

static void test_directives_and_splices(void) {
    static const char *const directives[] = {
        "#include", "%:define", "#if", "#ifdef", "#pragma", "#embed", "##", "%:%:"
    };
    for (size_t i = 0u; i < sizeof(directives) / sizeof(directives[0]); i++) {
        char buf[128];
        snprintf(buf, sizeof(buf), "token /* line\r\n*/ %s", directives[i]);
        expect_lex_error("example.cm", buf, strlen(buf),
                         CM_DIAG_UNSUPPORTED_PREPROCESSING_DIRECTIVE, 2u, 4u, (size_t)-1);
    }

    expect_lex_error("example.cm", "/* ok */ #include", 17u,
                     CM_DIAG_UNSUPPORTED_PREPROCESSING_DIRECTIVE, 1u, 10u, 10u);
    expect_lex_error("example.cm", "x #", 3u, CM_DIAG_LEXICAL_ERROR, 1u, 3u, 3u);
    expect_lex_error("example.cm", "x %:", 4u, CM_DIAG_LEXICAL_ERROR, 1u, 3u, 4u);
    expect_lex_error("example.cm", "x ##", 4u, CM_DIAG_LEXICAL_ERROR, 1u, 3u, 4u);
    expect_lex_error("example.cm", "x %:%:", 6u, CM_DIAG_LEXICAL_ERROR, 1u, 3u, 6u);

    expect_lex_error("example.cm", "x\\\ny", 4u, CM_DIAG_UNSUPPORTED_LINE_SPLICING, 1u, 2u, 3u);
    expect_lex_error("example.cm", "x\\\r\ny", 5u, CM_DIAG_UNSUPPORTED_LINE_SPLICING, 1u, 2u, 4u);
    expect_lex_error("example.cm", "\"a\\\nb\"", 6u, CM_DIAG_UNSUPPORTED_LINE_SPLICING, 1u, 3u, 4u);
    expect_lex_error("example.cm", "'a\\\r\nb'", 7u, CM_DIAG_UNSUPPORTED_LINE_SPLICING, 1u, 3u, 5u);

    /* Line splice inside // or block comment is allowed */
    CmTokenList list;
    lex_ok("c.cm", "// \\\ny", 6u, &list);
    assert(list.count == 2u && list.items[0].kind == CM_TOK_IDENTIFIER &&
           strcmp(list.items[0].text, "y") == 0);
    cm_tokens_destroy(&list);

    lex_ok("c2.cm", "/* \\\r\n */ z", 11u, &list);
    assert(list.count == 2u && list.items[0].kind == CM_TOK_IDENTIFIER &&
           strcmp(list.items[0].text, "z") == 0);
    cm_tokens_destroy(&list);
}

static void test_line_endings_comments_and_spans(void) {
    const char *src = "a/**/b // #include\r\n\t/* %:define\n*/_c1\v\f0 /* \\ \n */";
    CmTokenList list;
    lex_ok("example.cm", src, strlen(src), &list);
    assert(list.count == 5u);

    assert(list.items[0].kind == CM_TOK_IDENTIFIER && strcmp(list.items[0].text, "a") == 0);
    assert(list.items[0].span.start.line == 1u && list.items[0].span.start.column == 1u);
    assert(list.items[0].span.end.line == 1u && list.items[0].span.end.column == 2u);

    assert(list.items[1].kind == CM_TOK_IDENTIFIER && strcmp(list.items[1].text, "b") == 0);
    assert(list.items[1].span.start.line == 1u && list.items[1].span.start.column == 6u);
    assert(list.items[1].span.end.line == 1u && list.items[1].span.end.column == 7u);

    assert(list.items[2].kind == CM_TOK_IDENTIFIER && strcmp(list.items[2].text, "_c1") == 0);
    assert(list.items[2].span.start.line == 3u && list.items[2].span.start.column == 3u);
    assert(list.items[2].span.end.line == 3u && list.items[2].span.end.column == 6u);
    assert(list.items[2].span.start.offset == (size_t)(strstr(src, "_c1") - src));

    assert(list.items[3].kind == CM_TOK_INTEGER && strcmp(list.items[3].text, "0") == 0);
    assert(list.items[3].span.start.line == 3u && list.items[3].span.start.column == 8u);
    assert(list.items[3].span.end.line == 3u && list.items[3].span.end.column == 9u);

    assert(list.items[4].kind == CM_TOK_EOF && strcmp(list.items[4].text, "") == 0);
    assert(list.items[4].span.start.line == 4u && list.items[4].span.start.column == 4u);
    assert(list.items[4].span.end.line == 4u && list.items[4].span.end.column == 4u);

    CmStrBuf sb;
    cm_sb_init(&sb);
    assert(cm_tokens_dump(&list, &sb) == CM_OK);
    const char *expected_dump =
        "example.cm:1:1-1:2 identifier 'a'\n"
        "example.cm:1:6-1:7 identifier 'b'\n"
        "example.cm:3:3-3:6 identifier '_c1'\n"
        "example.cm:3:8-3:9 integer '0'\n"
        "example.cm:4:4-4:4 EOF ''\n";
    assert(strcmp(cm_sb_cstr(&sb), expected_dump) == 0);
    cm_sb_destroy(&sb);
    cm_tokens_destroy(&list);

    /* Non-nested block comment */
    lex_ok("nn.cm", "/* /* */a", 9u, &list);
    assert(list.count == 2u && strcmp(list.items[0].text, "a") == 0);
    cm_tokens_destroy(&list);

    /* Empty source -> EOF at 1:1 */
    lex_ok("empty.cm", "", 0u, &list);
    assert(list.count == 1u && list.items[0].kind == CM_TOK_EOF);
    assert(list.items[0].span.start.line == 1u && list.items[0].span.start.column == 1u);
    cm_tokens_destroy(&list);
}

static void test_quoted_and_invalid_bytes(void) {
    expect_lex_error("example.cm", "\"missing", 8u, CM_DIAG_LEXICAL_ERROR, 1u, 1u, 8u);
    expect_lex_error("example.cm", "\"abc\n\"", 6u, CM_DIAG_LEXICAL_ERROR, 1u, 1u, 4u);
    expect_lex_error("example.cm", "\"abc\\\"", 6u, CM_DIAG_LEXICAL_ERROR, 1u, 1u, 6u);
    expect_lex_error("example.cm", "\"hello\"", 7u, CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, 7u);
    expect_lex_error("example.cm", "\"a\\\\\"", 5u, CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, 5u);
    expect_lex_error("example.cm", "u8'x'", 5u, CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, 5u);
    expect_lex_error("example.cm", "u\"x\"", 4u, CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, 4u);
    expect_lex_error("example.cm", "U'x'", 4u, CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, 4u);
    expect_lex_error("example.cm", "L\"x\"", 4u, CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, 4u);
    expect_lex_error("example.cm", "'a'", 3u, CM_DIAG_UNSUPPORTED_FEATURE, 1u, 1u, 3u);

    expect_lex_error("example.cm", "/* missing", 10u, CM_DIAG_LEXICAL_ERROR, 1u, 1u, 10u);
    expect_lex_error("example.cm", "/*/", 3u, CM_DIAG_LEXICAL_ERROR, 1u, 1u, 3u);
    expect_lex_error("example.cm", "@", 1u, CM_DIAG_LEXICAL_ERROR, 1u, 1u, 1u);
    expect_lex_error("example.cm", "\r", 1u, CM_DIAG_LEXICAL_ERROR, 1u, 1u, 1u);
    expect_lex_error("example.cm", "x\xc3\xa9", 3u, CM_DIAG_LEXICAL_ERROR, 1u, 2u, 2u);
    expect_lex_error("example.cm", "/*\xc3\xa9*/", 6u, CM_DIAG_LEXICAL_ERROR, 1u, 3u, 3u);
    expect_lex_error("example.cm", "// \x80\n", 5u, CM_DIAG_LEXICAL_ERROR, 1u, 4u, 4u);
    expect_lex_error("example.cm", "\"a\x80\"", 4u, CM_DIAG_LEXICAL_ERROR, 1u, 3u, 3u);

    /* Embedded NUL in every context */
    const char nul_plain[] = {'a', '\0', 'b'};
    const char nul_line[] = {'/', '/', ' ', '\0', '\n'};
    const char nul_block[] = {'/', '*', '\0', '*', '/'};
    const char nul_quote[] = {'"', 'a', '\0', '"'};
    expect_lex_error("example.cm", nul_plain, sizeof(nul_plain), CM_DIAG_LEXICAL_ERROR, 1u, 2u, 2u);
    expect_lex_error("example.cm", nul_line, sizeof(nul_line), CM_DIAG_LEXICAL_ERROR, 1u, 4u, 4u);
    expect_lex_error("example.cm", nul_block, sizeof(nul_block), CM_DIAG_LEXICAL_ERROR, 1u, 3u, 3u);
    expect_lex_error("example.cm", nul_quote, sizeof(nul_quote), CM_DIAG_LEXICAL_ERROR, 1u, 3u, 3u);
}

static void test_capacity_boundaries(void) {
    /* Replicate Python capacity_source(): 32768 bytes, 2048-char line, >= 4000 tokens. */
    CmStrBuf sb;
    cm_sb_init(&sb);

    for (int i = 0; i < 31; i++) {
        assert(cm_sb_appendf(&sb, "int f%d(int a,int b,int c,int d,int e,int f){return a;}\n", i));
    }
    assert(cm_sb_append(&sb, "int main(void){"));
    for (int i = 0; i < 64; i++) {
        assert(cm_sb_appendf(&sb, "int x%d=0;", i));
    }
    assert(cm_sb_append_char(&sb, '\n'));
    for (int i = 0; i < 15; i++) {
        assert(cm_sb_append_char(&sb, '{'));
    }
    for (int i = 0; i < 16; i++) {
        assert(cm_sb_append_char(&sb, '('));
    }
    assert(cm_sb_append_char(&sb, '0'));
    for (int i = 0; i < 16; i++) {
        assert(cm_sb_append_char(&sb, ')'));
    }
    assert(cm_sb_append_char(&sb, ';'));
    for (int i = 0; i < 15; i++) {
        assert(cm_sb_append_char(&sb, '}'));
    }
    assert(cm_sb_append_char(&sb, '\n'));
    for (int line = 0; line < 2; line++) {
        for (int k = 0; k < 1000; k++) {
            assert(cm_sb_append(&sb, "0;"));
        }
        assert(cm_sb_append_char(&sb, '\n'));
    }
    assert(cm_sb_append(&sb, "\nreturn 0;}\n"));

    while (32768u - sb.len > 2049u) {
        assert(cm_sb_append(&sb, "//"));
        for (size_t j = 0u; j < 2046u; j++) {
            assert(cm_sb_append_char(&sb, ' '));
        }
        assert(cm_sb_append_char(&sb, '\n'));
    }
    assert(cm_sb_append(&sb, "//"));
    size_t rem = 32768u - sb.len;
    for (size_t j = 0u; j < rem; j++) {
        assert(cm_sb_append_char(&sb, ' '));
    }
    assert(sb.len == 32768u);

    CmTokenList list;
    lex_ok("cap.cm", cm_sb_cstr(&sb), sb.len, &list);
    assert(list.count - 1u >= 4000u);
    assert(list.items[list.count - 1u].kind == CM_TOK_EOF);
    cm_tokens_destroy(&list);
    cm_sb_destroy(&sb);
}

static void test_invalid_arguments(void) {
    CmDiagList diags;
    CmTokenList list;
    cm_diags_init(&diags);
    assert(cm_lex(NULL, NULL, &diags) == CM_ERR_INTERNAL);
    assert(cm_lex(NULL, &list, &diags) == CM_ERR_INTERNAL);
    assert(cm_tokens_dump(NULL, NULL) == CM_ERR_INTERNAL);
    cm_tokens_destroy(NULL);
    cm_diags_destroy(&diags);
}

static int dump_file_mode(const char *path) {
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmStrBuf out;
    cm_diags_init(&diags);

    if (cm_source_load_file(path, &src, &diags) != CM_OK) {
        cm_diags_print_stderr(&diags);
        cm_diags_destroy(&diags);
        return 1;
    }
    if (cm_lex(&src, &tokens, &diags) != CM_OK) {
        cm_diags_print_stderr(&diags);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        return 1;
    }
    cm_sb_init(&out);
    if (cm_tokens_dump(&tokens, &out) != CM_OK) {
        cm_sb_destroy(&out);
        cm_tokens_destroy(&tokens);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        return 1;
    }
    fwrite(cm_sb_cstr(&out), 1u, out.len, stdout);
    cm_sb_destroy(&out);
    cm_tokens_destroy(&tokens);
    cm_source_destroy(&src);
    cm_diags_destroy(&diags);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "--dump") == 0) {
        return dump_file_mode(argv[2]);
    }
    test_token_kind_names();
    test_keywords_and_identifiers();
    test_integers();
    test_punctuators();
    test_directives_and_splices();
    test_line_endings_comments_and_spans();
    test_quoted_and_invalid_bytes();
    test_capacity_boundaries();
    test_invalid_arguments();
    puts("lexer tests: ALL PASSED");
    return 0;
}
