#define _XOPEN_SOURCE 700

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
#include "tokens.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static int run_pipeline_memory(const char *path,
                               const char *src_bytes,
                               size_t src_len,
                               bool dump_all,
                               CmDiagCode *out_first_diag) {
    CmDiagList diags;
    cm_diags_init(&diags);

    CmSource src = {0};
    CmResult r = cm_source_from_memory(path, src_bytes, src_len, &src, &diags);
    if (r != CM_OK) {
        if (out_first_diag && diags.count > 0) *out_first_diag = diags.items[0].code;
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        return 1;
    }

    CmTokenList tokens = {0};
    r = cm_lex(&src, &tokens, &diags);
    if (r != CM_OK) {
        if (out_first_diag && diags.count > 0) *out_first_diag = diags.items[0].code;
        cm_tokens_destroy(&tokens);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        return 2;
    }
    if (dump_all) {
        CmStrBuf sb;
        cm_sb_init(&sb);
        assert(cm_tokens_dump(&tokens, &sb) == CM_OK);
        assert(sb.len > 0);
        cm_sb_destroy(&sb);
    }

    CmAstProgram prog = {0};
    r = cm_parse(&tokens, &prog, &diags);
    if (r != CM_OK) {
        if (out_first_diag && diags.count > 0) *out_first_diag = diags.items[0].code;
        cm_ast_destroy(&prog);
        cm_tokens_destroy(&tokens);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        return 3;
    }
    if (dump_all) {
        CmStrBuf sb;
        cm_sb_init(&sb);
        assert(cm_ast_dump(&prog, &sb) == CM_OK);
        assert(sb.len > 0);
        cm_sb_destroy(&sb);
    }

    CmSemanticModel model = {0};
    r = cm_analyze(&prog, &model, &diags);
    if (r != CM_OK) {
        if (out_first_diag && diags.count > 0) *out_first_diag = diags.items[0].code;
        cm_semantics_destroy(&model);
        cm_ast_destroy(&prog);
        cm_tokens_destroy(&tokens);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        return 4;
    }
    if (dump_all) {
        CmStrBuf sb;
        cm_sb_init(&sb);
        assert(cm_symbols_dump(&model, &sb) == CM_OK);
        assert(sb.len > 0);
        cm_sb_destroy(&sb);
    }

    CmIrModule mod = {0};
    r = cm_ir_generate(&model, &mod, &diags);
    if (r != CM_OK) {
        if (out_first_diag && diags.count > 0) *out_first_diag = diags.items[0].code;
        cm_ir_destroy(&mod);
        cm_semantics_destroy(&model);
        cm_ast_destroy(&prog);
        cm_tokens_destroy(&tokens);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        return 5;
    }

    r = cm_ir_validate(&mod, &diags);
    if (r != CM_OK) {
        if (out_first_diag && diags.count > 0) *out_first_diag = diags.items[0].code;
        cm_ir_destroy(&mod);
        cm_semantics_destroy(&model);
        cm_ast_destroy(&prog);
        cm_tokens_destroy(&tokens);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        return 6;
    }

    if (dump_all) {
        CmStrBuf sb;
        cm_sb_init(&sb);
        assert(cm_ir_dump(&mod, &sb) == CM_OK);
        assert(sb.len > 0);
        cm_sb_destroy(&sb);
    }

    CmStrBuf llvm_out;
    cm_sb_init(&llvm_out);
    r = cm_llvm_emit(&mod, &llvm_out, &diags);
    assert(r == CM_OK);
    assert(llvm_out.len > 0);

    cm_sb_destroy(&llvm_out);
    cm_ir_destroy(&mod);
    cm_semantics_destroy(&model);
    cm_ast_destroy(&prog);
    cm_tokens_destroy(&tokens);
    cm_source_destroy(&src);
    cm_diags_destroy(&diags);
    return 0;
}

static void test_repeated_compilation(void) {
    static const char *const k_programs[] = {
        "int main(void) { return 0; }",
        "int fact(int n); int main(void) { return fact(5) - 120; } "
        "int fact(int n) { if (n <= 1) return 1; return n * fact(n - 1); }",
        "int main(void) { int s = 0; for (int i = 0; i < 10; i = i + 1) { "
        "if (i == 3) continue; if (i == 8) break; s = s + i; } return s - 25; }",
        "int combine(int a, int b) { return a * 10 + b; } "
        "int main(void) { int x = 1; int y = (x = 2) && (x = 3) || (x = 4); "
        "return combine(x, x = 5) + y - 36; }",
        "void v(void) { return; } int main(void) { v(); (v()); return 0; }",
    };
    const size_t count = sizeof(k_programs) / sizeof(k_programs[0]);
    for (int iter = 0; iter < 40; iter++) {
        for (size_t i = 0; i < count; i++) {
            int stage = run_pipeline_memory("repeat.cm", k_programs[i], strlen(k_programs[i]),
                                            (iter % 10 == 0), NULL);
            assert(stage == 0);
        }
    }
}

static void test_stage_failures(void) {
    struct FailureCase {
        const char *source;
        int expected_stage;
        CmDiagCode expected_code;
    };
    static const struct FailureCase k_cases[] = {
        {"#include <stdio.h>\nint main(void){return 0;}", 2, CM_DIAG_UNSUPPORTED_PREPROCESSING_DIRECTIVE},
        {"int \\\nmain(void){return 0;}", 2, CM_DIAG_UNSUPPORTED_LINE_SPLICING},
        {"int main(void){int x=0x10;return x;}", 2, CM_DIAG_UNSUPPORTED_FEATURE},
        {"int main(void){/* unterminated", 2, CM_DIAG_LEXICAL_ERROR},
        {"int main(void){return @;}", 2, CM_DIAG_LEXICAL_ERROR},
        {"int main(void){return \"abc\";}", 2, CM_DIAG_UNSUPPORTED_FEATURE},
        {"int main(void){return +;}", 3, CM_DIAG_SYNTAX_ERROR},
        {"int f(int a int b); int main(void){return 0;}", 3, CM_DIAG_SYNTAX_ERROR},
        {"int f(void){return +;} int ok(void){return 0;} int g(void){return (;}\n", 3, CM_DIAG_SYNTAX_ERROR},
        {"int main(void){return missing();}", 4, CM_DIAG_NAME_ERROR},
        {"int main(void){int x=0; int x=1; return x;}", 4, CM_DIAG_NAME_ERROR},
        {"void v(void){} int main(void){return 1 + v();}", 4, CM_DIAG_TYPE_ERROR},
        {"int f(int a){return a;} int main(void){return f();}", 4, CM_DIAG_CALL_ERROR},
        {"int main(void){break; return 0;}", 4, CM_DIAG_CONTROL_FLOW_ERROR},
        {"int main(void){if (1) return 0;}", 4, CM_DIAG_RETURN_ERROR},
    };
    const size_t count = sizeof(k_cases) / sizeof(k_cases[0]);
    for (int iter = 0; iter < 15; iter++) {
        for (size_t i = 0; i < count; i++) {
            CmDiagCode code = CM_DIAG_INTERNAL_ERROR;
            int stage = run_pipeline_memory("fail.cm", k_cases[i].source,
                                            strlen(k_cases[i].source), false, &code);
            assert(stage == k_cases[i].expected_stage);
            assert(code == k_cases[i].expected_code);
        }
    }

    /* Invalid IR validator stress: generate valid IR, mutate terminator to undefined temp, validate */
    for (int iter = 0; iter < 15; iter++) {
        CmDiagList diags;
        cm_diags_init(&diags);
        CmSource src = {0};
        const char *valid_src = "int main(void){return 0;}";
        assert(cm_source_from_memory("ir_bad.cm", valid_src, strlen(valid_src), &src, &diags) == CM_OK);
        CmTokenList toks = {0};
        assert(cm_lex(&src, &toks, &diags) == CM_OK);
        CmAstProgram prog = {0};
        assert(cm_parse(&toks, &prog, &diags) == CM_OK);
        CmSemanticModel model = {0};
        assert(cm_analyze(&prog, &model, &diags) == CM_OK);
        CmIrModule mod = {0};
        assert(cm_ir_generate(&model, &mod, &diags) == CM_OK);
        assert(mod.function_count == 1 && mod.functions[0].block_count >= 1);
        mod.functions[0].blocks[0].terminator.kind = CM_IR_TERM_RETURN;
        mod.functions[0].blocks[0].terminator.as.ret.has_value = true;
        mod.functions[0].blocks[0].terminator.as.ret.value.kind = CM_IR_OP_TEMP;
        mod.functions[0].blocks[0].terminator.as.ret.value.as.temp_id = 9999u;
        assert(cm_ir_validate(&mod, &diags) != CM_OK);
        assert(diags.count > 0);
        cm_ir_destroy(&mod);
        cm_semantics_destroy(&model);
        cm_ast_destroy(&prog);
        cm_tokens_destroy(&toks);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
    }
}

static void test_deep_expressions_and_nesting(void) {
    /* Valid 126 nested parentheses */
    {
        CmStrBuf sb;
        cm_sb_init(&sb);
        cm_sb_append(&sb, "int main(void){return ");
        for (int i = 0; i < 126; i++) cm_sb_append_char(&sb, '(');
        cm_sb_append_char(&sb, '0');
        for (int i = 0; i < 126; i++) cm_sb_append_char(&sb, ')');
        cm_sb_append(&sb, ";}");
        assert(run_pipeline_memory("deep126.cm", sb.data, sb.len, true, NULL) == 0);
        cm_sb_destroy(&sb);
    }
    /* Invalid 512 nested parentheses -> LIMIT_ERROR */
    {
        CmStrBuf sb;
        cm_sb_init(&sb);
        cm_sb_append(&sb, "int main(void){return ");
        for (int i = 0; i < 512; i++) cm_sb_append_char(&sb, '(');
        cm_sb_append_char(&sb, '0');
        for (int i = 0; i < 512; i++) cm_sb_append_char(&sb, ')');
        cm_sb_append(&sb, ";}");
        CmDiagCode code = CM_DIAG_INTERNAL_ERROR;
        assert(run_pipeline_memory("deep512.cm", sb.data, sb.len, false, &code) == 3);
        assert(code == CM_DIAG_LIMIT_ERROR);
        cm_sb_destroy(&sb);
    }
    /* Valid 2200-term left-associated addition chain */
    {
        CmStrBuf sb;
        cm_sb_init(&sb);
        cm_sb_append(&sb, "int main(void){return 0");
        for (int i = 0; i < 2200; i++) cm_sb_append(&sb, "+0");
        cm_sb_append(&sb, ";}");
        assert(run_pipeline_memory("chain2200.cm", sb.data, sb.len, false, NULL) == 0);
        cm_sb_destroy(&sb);
    }
    /* Over-limit unary and assignment chains */
    {
        CmStrBuf sb;
        cm_sb_init(&sb);
        cm_sb_append(&sb, "int main(void){int x=0;return ");
        for (int i = 0; i < 256; i++) cm_sb_append(&sb, "x=");
        cm_sb_append(&sb, "0;}");
        CmDiagCode code = CM_DIAG_INTERNAL_ERROR;
        assert(run_pipeline_memory("assign256.cm", sb.data, sb.len, false, &code) == 3);
        assert(code == CM_DIAG_LIMIT_ERROR);
        cm_sb_destroy(&sb);
    }
}

static void test_large_32kib_and_1mib_inputs(void) {
    /* Combined >= 32 KiB boundary fixture */
    CmStrBuf sb;
    cm_sb_init(&sb);
    for (int i = 0; i < 31; i++) {
        cm_sb_appendf(&sb, "int f%d(int a,int b,int c,int d,int e,int f){return a;}\n", i);
    }
    cm_sb_append(&sb, "int main(void){");
    for (int i = 0; i < 64; i++) {
        cm_sb_appendf(&sb, "int x%d=0;", i);
    }
    cm_sb_append(&sb, "\n");
    for (int i = 0; i < 15; i++) cm_sb_append_char(&sb, '{');
    for (int i = 0; i < 16; i++) cm_sb_append_char(&sb, '(');
    cm_sb_append_char(&sb, '0');
    for (int i = 0; i < 16; i++) cm_sb_append_char(&sb, ')');
    cm_sb_append_char(&sb, ';');
    for (int i = 0; i < 15; i++) cm_sb_append_char(&sb, '}');
    cm_sb_append(&sb, "\n");
    for (int i = 0; i < 2000; i++) cm_sb_append(&sb, "0;");
    cm_sb_append(&sb, "\nreturn 0;}\n//");
    for (int i = 0; i < 2046; i++) cm_sb_append_char(&sb, ' ');
    cm_sb_append_char(&sb, '\n');
    while (sb.len < 32768) cm_sb_append_char(&sb, ' ');
    assert(sb.len >= 32768);
    assert(run_pipeline_memory("boundary32k.cm", sb.data, sb.len, true, NULL) == 0);
    cm_sb_destroy(&sb);

    /* Exact 1 MiB valid input and 1 MiB + 1 rejection */
    cm_sb_init(&sb);
    cm_sb_append(&sb, "int main(void){return 0;}\n//");
    while (sb.len < CM_MAX_SOURCE_BYTES - 1) cm_sb_append_char(&sb, ' ');
    cm_sb_append_char(&sb, '\n');
    assert(sb.len == CM_MAX_SOURCE_BYTES);
    assert(run_pipeline_memory("exact1m.cm", sb.data, sb.len, false, NULL) == 0);

    cm_sb_append_char(&sb, ' ');
    assert(sb.len == CM_MAX_SOURCE_BYTES + 1);
    CmDiagCode code = CM_DIAG_INTERNAL_ERROR;
    assert(run_pipeline_memory("over1m.cm", sb.data, sb.len, false, &code) == 1);
    assert(code == CM_DIAG_LIMIT_ERROR);
    cm_sb_destroy(&sb);
}

static void test_malformed_tokens_and_embedded_nul(void) {
    /* Embedded NUL bytes */
    static const char k_nul1[] = "int main(void){\0return 0;}";
    CmDiagCode code = CM_DIAG_INTERNAL_ERROR;
    assert(run_pipeline_memory("nul1.cm", k_nul1, sizeof(k_nul1) - 1, false, &code) == 2);
    assert(code == CM_DIAG_LEXICAL_ERROR);

    static const char k_nul2[] = "int main(void){/* \0 */ return 0;}";
    assert(run_pipeline_memory("nul2.cm", k_nul2, sizeof(k_nul2) - 1, false, &code) == 2);
    assert(code == CM_DIAG_LEXICAL_ERROR);

    /* 4096-digit numeric literal + 4096-char identifier */
    CmStrBuf sb;
    cm_sb_init(&sb);
    cm_sb_append(&sb, "int main(void){return ");
    for (int i = 0; i < 4096; i++) cm_sb_append_char(&sb, '9');
    cm_sb_append(&sb, ";}");
    assert(run_pipeline_memory("bignum.cm", sb.data, sb.len, false, &code) == 2);
    assert(code == CM_DIAG_UNSUPPORTED_FEATURE);
    cm_sb_destroy(&sb);

    cm_sb_init(&sb);
    cm_sb_append(&sb, "int main(void){return ");
    for (int i = 0; i < 4096; i++) cm_sb_append_char(&sb, 'z');
    cm_sb_append(&sb, ";}");
    assert(run_pipeline_memory("bigid.cm", sb.data, sb.len, false, &code) == 4);
    assert(code == CM_DIAG_NAME_ERROR);
    cm_sb_destroy(&sb);

    /* Invalid UTF-8 bytes */
    static const unsigned char k_bad_bytes[] = {
        'i', 'n', 't', ' ', 'm', 'a', 'i', 'n', '(', 'v', 'o', 'i', 'd', ')',
        '{', 'r', 'e', 't', 'u', 'r', 'n', ' ', '0', ';', '}', 0xff, 0xc3, 0x80
    };
    assert(run_pipeline_memory("badutf8.cm", (const char *)k_bad_bytes, sizeof(k_bad_bytes),
                               false, &code) == 2);
    assert(code == CM_DIAG_LEXICAL_ERROR);
}

static int spawn_cminorcc(const char *bin, char *const argv[]) {
    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        execvp(bin, argv);
        _exit(127);
    }
    int status = 0;
    assert(waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status));
    return WEXITSTATUS(status);
}

static void test_asan_cli_binary(void) {
    const char *bin = getenv("CMINORCC_BIN");
    if (!bin || !bin[0]) return;

    char tmpdir[] = "/tmp/cminor-stress-XXXXXX";
    assert(mkdtemp(tmpdir) != NULL);

    char good_cm[4096], bad_cm[4096], out_s[4096], out_ll[4096], missing_cm[4096];
    snprintf(good_cm, sizeof(good_cm), "%s/good.cm", tmpdir);
    snprintf(bad_cm, sizeof(bad_cm), "%s/bad.cm", tmpdir);
    snprintf(out_s, sizeof(out_s), "%s/good.s", tmpdir);
    snprintf(out_ll, sizeof(out_ll), "%s/good.ll", tmpdir);
    snprintf(missing_cm, sizeof(missing_cm), "%s/missing.cm", tmpdir);

    FILE *f = fopen(good_cm, "wb");
    assert(f != NULL);
    fputs("int fact(int n){if(n<=1)return 1;return n*fact(n-1);} "
          "int main(void){int s=0;for(int i=1;i<=4;i=i+1)s=s+i;return s+fact(4)-34;}\n", f);
    fclose(f);

    f = fopen(bad_cm, "wb");
    assert(f != NULL);
    fputs("#define X 1\nint main(void){return 0;}\n", f);
    fclose(f);

    char *argv_ll[] = {(char *)bin, "--emit-backend-ir", good_cm, "-o", out_ll, NULL};
    assert(spawn_cminorcc(bin, argv_ll) == 0);

    char *argv_s[] = {(char *)bin, good_cm, "-o", out_s, NULL};
    assert(spawn_cminorcc(bin, argv_s) == 0);

    char *argv_bad[] = {(char *)bin, bad_cm, "-o", out_s, NULL};
    assert(spawn_cminorcc(bin, argv_bad) == 1);

    char *argv_miss[] = {(char *)bin, missing_cm, NULL};
    assert(spawn_cminorcc(bin, argv_miss) == 1);

    char *argv_cmd_err[] = {(char *)bin, "--check", "--dump-ir", good_cm, NULL};
    assert(spawn_cminorcc(bin, argv_cmd_err) == 2);

    unlink(out_s);
    unlink(out_ll);
    unlink(good_cm);
    unlink(bad_cm);
    rmdir(tmpdir);
}

int main(void) {
    test_repeated_compilation();
    test_stage_failures();
    test_deep_expressions_and_nesting();
    test_large_32kib_and_1mib_inputs();
    test_malformed_tokens_and_embedded_nul();
    test_asan_cli_binary();
    puts("stress tests: ALL PASSED");
    return 0;
}
