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

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- Pipeline helpers ---- */

static void compile_to_ir(const char *path,
                          const char *text,
                          size_t len,
                          CmIrModule *ir_out) {
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmAstProgram prog;
    CmSemanticModel sem;

    cm_diags_init(&diags);
    assert(cm_source_from_memory(path, text, len, &src, &diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &diags) == CM_OK);
    cm_source_destroy(&src);

    assert(cm_parse(&tokens, &prog, &diags) == CM_OK);
    cm_tokens_destroy(&tokens);

    assert(cm_analyze(&prog, &sem, &diags) == CM_OK);

    CmResult rc = cm_ir_generate(&sem, ir_out, &diags);
    if (rc != CM_OK) {
        cm_diags_print_stderr(&diags);
    }
    assert(rc == CM_OK);
    assert(cm_diags_count(&diags) == 0u);

    /* Destroy AST & semantic model immediately to prove IR owns all memory. */
    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);

    rc = cm_ir_validate(ir_out, &diags);
    if (rc != CM_OK) {
        cm_diags_print_stderr(&diags);
    }
    assert(rc == CM_OK);
    assert(cm_diags_count(&diags) == 0u);

    cm_diags_destroy(&diags);
}

static void dump_ir_checked(const CmIrModule *mod, CmStrBuf *out) {
    cm_sb_init(out);
    assert(cm_ir_dump(mod, out) == CM_OK);
    assert(!out->failed);

    /* Determinism check: second dump must match byte-for-byte. */
    CmStrBuf second;
    cm_sb_init(&second);
    assert(cm_ir_dump(mod, &second) == CM_OK);
    assert(out->len == second.len);
    assert(memcmp(cm_sb_cstr(out), cm_sb_cstr(&second), out->len) == 0);
    cm_sb_destroy(&second);
}

static int run_exec_wait(const char *const argv[], int *exit_code_out) {
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "fork failed: %s\n", strerror(errno));
        return -1;
    }
    if (pid == 0) {
        execvp(argv[0], (char *const *)argv);
        fprintf(stderr, "execvp(%s) failed: %s\n", argv[0], strerror(errno));
        _exit(127);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            fprintf(stderr, "waitpid failed: %s\n", strerror(errno));
            return -1;
        }
    }
    if (!WIFEXITED(status)) {
        fprintf(stderr, "child %s did not exit normally (status=%d)\n", argv[0], status);
        return -1;
    }
    *exit_code_out = WEXITSTATUS(status);
    return 0;
}

static int run_exec_capture(const char *const argv[], CmStrBuf *stdout_out, int *exit_code_out) {
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }
    if (pid == 0) {
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) {
            _exit(127);
        }
        close(pipefd[1]);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }

    close(pipefd[1]);
    char buf[4096];
    for (;;) {
        ssize_t n = read(pipefd[0], buf, sizeof(buf));
        if (n > 0) {
            assert(cm_sb_append_n(stdout_out, buf, (size_t)n));
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            close(pipefd[0]);
            return -1;
        }
    }
    close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return -1;
        }
    }
    if (!WIFEXITED(status)) {
        return -1;
    }
    *exit_code_out = WEXITSTATUS(status);
    return 0;
}

static void write_file_exact(const char *path, const char *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    if (len > 0u) {
        assert(fwrite(data, 1u, len, fp) == len);
    }
    assert(fclose(fp) == 0);
}

static int compile_ir_and_exec(const CmIrModule *mod, const char *case_name) {
    CmStrBuf llvm_ir;
    CmDiagList diags;
    cm_sb_init(&llvm_ir);
    cm_diags_init(&diags);

    assert(cm_ir_validate(mod, &diags) == CM_OK);
    assert(cm_llvm_emit(mod, &llvm_ir, &diags) == CM_OK);
    assert(cm_diags_count(&diags) == 0u);

    char tmp_template[] = "/tmp/cminor_ir_test_XXXXXX";
    char *dir = mkdtemp(tmp_template);
    assert(dir != NULL);

    char ll_path[512];
    char s_path[512];
    char o_path[512];
    char exe_path[512];
    int n1 = snprintf(ll_path, sizeof(ll_path), "%s/%s.ll", dir, case_name);
    int n2 = snprintf(s_path, sizeof(s_path), "%s/%s.s", dir, case_name);
    int n3 = snprintf(o_path, sizeof(o_path), "%s/%s.o", dir, case_name);
    int n4 = snprintf(exe_path, sizeof(exe_path), "%s/%s.bin", dir, case_name);
    assert(n1 > 0 && (size_t)n1 < sizeof(ll_path));
    assert(n2 > 0 && (size_t)n2 < sizeof(s_path));
    assert(n3 > 0 && (size_t)n3 < sizeof(o_path));
    assert(n4 > 0 && (size_t)n4 < sizeof(exe_path));

    write_file_exact(ll_path, cm_sb_cstr(&llvm_ir), llvm_ir.len);

    int tool_exit = -1;
    const char *const llc_argv[] = {
        "llc",
        "-O0",
        "-mtriple=" CM_TARGET_TRIPLE,
        "-filetype=asm",
        ll_path,
        "-o",
        s_path,
        NULL
    };
    assert(run_exec_wait(llc_argv, &tool_exit) == 0 && tool_exit == 0);

    const char *const as_argv[] = {"gcc", "-c", s_path, "-o", o_path, NULL};
    assert(run_exec_wait(as_argv, &tool_exit) == 0 && tool_exit == 0);

    const char *const ld_argv[] = {"gcc", "-no-pie", o_path, "-o", exe_path, NULL};
    assert(run_exec_wait(ld_argv, &tool_exit) == 0 && tool_exit == 0);

    int prog_exit = -1;
    const char *const run_argv[] = {exe_path, NULL};
    assert(run_exec_wait(run_argv, &prog_exit) == 0);

    assert(unlink(exe_path) == 0);
    assert(unlink(o_path) == 0);
    assert(unlink(s_path) == 0);
    assert(unlink(ll_path) == 0);
    assert(rmdir(dir) == 0);

    cm_sb_destroy(&llvm_ir);
    cm_diags_destroy(&diags);
    return prog_exit;
}

static int compile_source_and_exec(const char *path, const char *src_text, const char *case_name) {
    CmIrModule mod;
    compile_to_ir(path, src_text, strlen(src_text), &mod);
    int exit_code = compile_ir_and_exec(&mod, case_name);
    cm_ir_destroy(&mod);
    return exit_code;
}

/* ---- Malformed IR builder helpers ---- */

static CmIrOperand op_const(int32_t v) {
    CmIrOperand op;
    op.kind = CM_IR_OP_CONSTANT;
    op.as.constant = v;
    return op;
}

static CmIrOperand op_temp(uint32_t id) {
    CmIrOperand op;
    op.kind = CM_IR_OP_TEMP;
    op.as.temp_id = id;
    return op;
}

static void init_raw_mod(CmIrModule *mod, size_t fn_count) {
    memset(mod, 0, sizeof(*mod));
    cm_arena_init(&mod->arena, 0u);
    mod->function_count = fn_count;
    if (fn_count > 0u) {
        mod->functions = cm_arena_calloc(&mod->arena, fn_count, sizeof(CmIrFunction));
        assert(mod->functions != NULL);
    }
}

static CmIrFunction *init_raw_fn(CmIrModule *mod,
                                 size_t idx,
                                 int32_t identity,
                                 const char *name,
                                 CmCategory result,
                                 size_t param_count,
                                 const int32_t *params,
                                 size_t slot_count,
                                 const CmIrSlot *slots,
                                 const char *entry,
                                 size_t block_count) {
    CmIrFunction *fn = &mod->functions[idx];
    fn->identity = identity;
    fn->name = name ? cm_arena_strdup(&mod->arena, name) : NULL;
    fn->result = result;
    fn->param_count = param_count;
    if (param_count > 0u && params != NULL) {
        fn->parameters = cm_arena_calloc(&mod->arena, param_count, sizeof(int32_t));
        assert(fn->parameters != NULL);
        memcpy(fn->parameters, params, param_count * sizeof(int32_t));
    }
    fn->slot_count = slot_count;
    fn->slot_cap = slot_count;
    if (slot_count > 0u && slots != NULL) {
        fn->slots = cm_arena_calloc(&mod->arena, slot_count, sizeof(CmIrSlot));
        assert(fn->slots != NULL);
        for (size_t i = 0u; i < slot_count; i++) {
            fn->slots[i].identity = slots[i].identity;
            fn->slots[i].kind = slots[i].kind;
            fn->slots[i].name = slots[i].name
                                    ? cm_arena_strdup(&mod->arena, slots[i].name)
                                    : NULL;
        }
    }
    fn->entry = entry ? cm_arena_strdup(&mod->arena, entry) : NULL;
    fn->block_count = block_count;
    fn->block_cap = block_count;
    if (block_count > 0u) {
        fn->blocks = cm_arena_calloc(&mod->arena, block_count, sizeof(CmIrBlock));
        assert(fn->blocks != NULL);
    }
    return fn;
}

static CmIrBlock *init_raw_blk(CmIrModule *mod,
                               CmIrFunction *fn,
                               size_t idx,
                               const char *label,
                               size_t inst_count) {
    CmIrBlock *b = &fn->blocks[idx];
    b->label = label ? cm_arena_strdup(&mod->arena, label) : NULL;
    b->inst_count = inst_count;
    b->inst_cap = inst_count;
    if (inst_count > 0u) {
        b->instructions = cm_arena_calloc(&mod->arena, inst_count, sizeof(CmIrInst));
        assert(b->instructions != NULL);
    }
    return b;
}

static void expect_invalid_ir(CmIrModule *mod, const char *substr) {
    CmDiagList diags;
    cm_diags_init(&diags);
    CmResult rc = cm_ir_validate(mod, &diags);
    assert(rc == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == CM_DIAG_INTERNAL_ERROR);
    if (substr != NULL) {
        assert(strstr(diags.items[0].message, substr) != NULL);
    }
    cm_diags_destroy(&diags);
    cm_ir_destroy(mod);
    cm_ir_destroy(mod); /* idempotent */
}

/* ---- Unit test sections ---- */

static void test_sequencing_and_short_circuit(void) {
    const char *src =
        "int combine(int a, int b) {\n"
        "    return a * 10 + b;\n"
        "}\n"
        "int bump_if_called(int v) {\n"
        "    return v + 1;\n"
        "}\n"
        "int main(void) {\n"
        "    int x = 1;\n"
        "    int sum = x + (x = 4);\n"
        "    x = 1;\n"
        "    int pair = combine(x, x = 3);\n"
        "    ((x)) = 42;\n"
        "    int a = 0;\n"
        "    int b = 0;\n"
        "    if (sum != 5 || pair != 13 || x != 42) return 1;\n"
        "    if (0 && ((a = 7) || bump_if_called(a))) return 2;\n"
        "    if (1 || ((b = 9) && bump_if_called(b))) { ; }\n"
        "    if (a != 0 || b != 0) return 3;\n"
        "    int c = (42 && -7) + (0 || 99);\n"
        "    int d = 0;\n"
        "    int e = 0;\n"
        "    e = d = 5;\n"
        "    if (c != 2 || d != 5 || e != 5) return 4;\n"
        "    return 0;\n"
        "}\n";

    CmIrModule mod;
    compile_to_ir("seq.cm", src, strlen(src), &mod);

    CmStrBuf dump;
    dump_ir_checked(&mod, &dump);
    const char *text = cm_sb_cstr(&dump);
    assert(strstr(text, "merge merge1 logical result:int") != NULL);
    assert(strstr(text, " = truth ") != NULL);
    assert(strstr(text, "read merge1") != NULL);
    cm_sb_destroy(&dump);

    assert(compile_ir_and_exec(&mod, "seq_sc") == 0);
    cm_ir_destroy(&mod);

    /* Non-zero return value check (42) */
    const char *ret42 =
        "int add6(int a, int b, int c, int d, int e, int f) {\n"
        "    return a + b + c + d + e + f;\n"
        "}\n"
        "int main(void) {\n"
        "    int x = 1;\n"
        "    int s = x + (x = 4);\n"
        "    x = 1;\n"
        "    int p = add6(x, x = 2, x + 1, x = 5, x, x = 7);\n"
        "    return s + p;\n"
        "}\n";
    /* s = 1 + 4 = 5; args: (1, 2, 3, 5, 5, 7) -> p = 23; total = 28 */
    assert(compile_source_and_exec("seq6.cm", ret42, "seq6") == 28);
}

static void test_control_flow_and_unreachable_pruning(void) {
    const char *src =
        "void side(void) { return; }\n"
        "void fallthrough(void) { int z = 1; z = z + 1; }\n"
        "int choose(int x) {\n"
        "    if (x > 0) {\n"
        "        return 10;\n"
        "    } else {\n"
        "        return 20;\n"
        "    }\n"
        "    return 99;\n"
        "}\n"
        "int main(void) {\n"
        "    side();\n"
        "    fallthrough();\n"
        "    if (choose(3) != 10 || choose(-1) != 20) return 1;\n"
        "    int w = 0;\n"
        "    int i = 0;\n"
        "    while (i < 6) {\n"
        "        i = i + 1;\n"
        "        if (i == 2) continue;\n"
        "        if (i == 5) break;\n"
        "        w = w + i;\n"
        "    }\n"
        "    /* w = 1 + 3 + 4 = 8 */\n"
        "    int fsum = 0;\n"
        "    for (int j = 0; j < 6; j = j + 1) {\n"
        "        if (j == 1 || j == 3) continue;\n"
        "        if (j == 5) break;\n"
        "        fsum = fsum + j;\n"
        "    }\n"
        "    /* fsum = 0 + 2 + 4 = 6 */\n"
        "    int inf = 0;\n"
        "    for (;;) {\n"
        "        inf = 7;\n"
        "        break;\n"
        "    }\n"
        "    int nested = 0;\n"
        "    for (int outer = 0; outer < 3; outer = outer + 1) {\n"
        "        int k = 0;\n"
        "        while (k < 4) {\n"
        "            k = k + 1;\n"
        "            if (k == 2) continue;\n"
        "            if (k == 4) break;\n"
        "            nested = nested + 1;\n"
        "        }\n"
        "        if (outer == 1) continue;\n"
        "        nested = nested + 10;\n"
        "        if (outer == 2) break;\n"
        "    }\n"
        "    /* 3 outer iters * 2 inner increments = 6; outer=0 (+10), outer=2 (+10) -> 26 */\n"
        "    if (w != 8 || fsum != 6 || inf != 7 || nested != 26) return 2;\n"
        "    return 0;\n"
        "}\n";

    CmIrModule mod;
    compile_to_ir("cfg.cm", src, strlen(src), &mod);

    CmStrBuf dump;
    dump_ir_checked(&mod, &dump);
    const char *text = cm_sb_cstr(&dump);
    /* Dead return 99 after exhaustive if/else return must be pruned. */
    assert(strstr(text, "return 99") == NULL);
    /* Void fallthrough must still emit a return terminator. */
    assert(strstr(text, "fallthrough()") != NULL);
    cm_sb_destroy(&dump);

    assert(compile_ir_and_exec(&mod, "cfg") == 0);
    cm_ir_destroy(&mod);
}

static void test_deep_iterative_chains(void) {
    /* 2,600 chained '+' operations + 2,600 chained '&&' operations. */
    CmStrBuf src;
    cm_sb_init(&src);
    assert(cm_sb_append(&src, "int main(void) {\n  int x = 0"));
    for (int i = 0; i < 2600; i++) {
        assert(cm_sb_append(&src, " + 1"));
    }
    assert(cm_sb_append(&src, ";\n  int b = 1"));
    for (int i = 0; i < 2600; i++) {
        assert(cm_sb_append(&src, " && 1"));
    }
    assert(cm_sb_append(&src, ";\n  return (x != 2600) || (b != 1);\n}\n"));

    CmIrModule mod;
    compile_to_ir("deep_chain.cm", cm_sb_cstr(&src), src.len, &mod);
    cm_sb_destroy(&src);

    CmStrBuf dump;
    dump_ir_checked(&mod, &dump);
    assert(dump.len > 0u);
    cm_sb_destroy(&dump);

    assert(compile_ir_and_exec(&mod, "deep_chain") == 0);
    cm_ir_destroy(&mod);
}

static void test_malformed_ir_rejection(void) {
    CmIrModule mod;
    CmIrFunction *fn;
    CmIrBlock *b;
    CmIrBlock *b2;
    CmIrBlock *b3;

    /* 1. NULL module */
    CmDiagList diags;
    cm_diags_init(&diags);
    assert(cm_ir_validate(NULL, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    cm_diags_destroy(&diags);

    /* 2. Empty module (missing main) */
    init_raw_mod(&mod, 0u);
    expect_invalid_ir(&mod, "main");

    /* 3. Non-positive function identity */
    init_raw_mod(&mod, 1u);
    fn = init_raw_fn(&mod, 0u, 0, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "identity");

    /* 4. Duplicate function name */
    init_raw_mod(&mod, 2u);
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    fn = init_raw_fn(&mod, 1u, 2, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "duplicate function name");

    /* 5. main returning void */
    init_raw_mod(&mod, 1u);
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_VOID, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = false;
    b->has_terminator = true;
    expect_invalid_ir(&mod, "int main(void)");

    /* 6. main with parameter */
    init_raw_mod(&mod, 1u);
    const int32_t main_p[] = {2};
    const CmIrSlot main_s[] = {{2, "a", CM_IR_SLOT_PARAM}};
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 1u, main_p, 1u, main_s, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "int main(void)");

    /* 7. Slot identity 0 */
    init_raw_mod(&mod, 1u);
    const CmIrSlot zero_s[] = {{0, "bad", CM_IR_SLOT_LOCAL}};
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 1u, zero_s, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "invalid slot");

    /* 8. Positive slot with MERGE kind */
    init_raw_mod(&mod, 1u);
    const CmIrSlot bad_merge[] = {{2, "m", CM_IR_SLOT_MERGE}};
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 1u, bad_merge, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "invalid slot");

    /* 9. Reused function identity in slot */
    init_raw_mod(&mod, 1u);
    const CmIrSlot reuse_s[] = {{1, "x", CM_IR_SLOT_LOCAL}};
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 1u, reuse_s, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "reused declaration identity");

    /* 10. > 6 parameters */
    init_raw_mod(&mod, 2u);
    const int32_t seven_p[] = {10, 11, 12, 13, 14, 15, 16};
    const CmIrSlot seven_s[] = {
        {10, "a", CM_IR_SLOT_PARAM}, {11, "b", CM_IR_SLOT_PARAM},
        {12, "c", CM_IR_SLOT_PARAM}, {13, "d", CM_IR_SLOT_PARAM},
        {14, "e", CM_IR_SLOT_PARAM}, {15, "f", CM_IR_SLOT_PARAM},
        {16, "g", CM_IR_SLOT_PARAM}
    };
    fn = init_raw_fn(&mod, 0u, 1, "too_many", CM_CAT_INT, 7u, seven_p, 7u, seven_s, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    fn = init_raw_fn(&mod, 1u, 2, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "parameter");

    /* 11. Branch targeting entry */
    init_raw_mod(&mod, 1u);
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_JUMP;
    b->terminator.as.jump.target = cm_arena_strdup(&mod.arena, "entry");
    b->has_terminator = true;
    expect_invalid_ir(&mod, "branch to function entry");

    /* 12. Unreachable block */
    init_raw_mod(&mod, 1u);
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 2u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    b2 = init_raw_blk(&mod, fn, 1u, "dead", 0u);
    b2->terminator.kind = CM_IR_TERM_RETURN;
    b2->terminator.as.ret.has_value = true;
    b2->terminator.as.ret.value = op_const(1);
    b2->has_terminator = true;
    expect_invalid_ir(&mod, "unreachable");

    /* 13. Non-dominated temp use */
    init_raw_mod(&mod, 1u);
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 3u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_BRANCH;
    b->terminator.as.branch.cond = op_const(1);
    b->terminator.as.branch.nonzero = cm_arena_strdup(&mod.arena, "left");
    b->terminator.as.branch.zero = cm_arena_strdup(&mod.arena, "join");
    b->has_terminator = true;
    b2 = init_raw_blk(&mod, fn, 1u, "left", 1u);
    b2->instructions[0].kind = CM_IR_INST_UNARY;
    b2->instructions[0].as.unary.result_temp = 1u;
    b2->instructions[0].as.unary.op = CM_IR_UNOP_MINUS;
    b2->instructions[0].as.unary.operand = op_const(5);
    b2->terminator.kind = CM_IR_TERM_JUMP;
    b2->terminator.as.jump.target = cm_arena_strdup(&mod.arena, "join");
    b2->has_terminator = true;
    b3 = init_raw_blk(&mod, fn, 2u, "join", 0u);
    b3->terminator.kind = CM_IR_TERM_RETURN;
    b3->terminator.as.ret.has_value = true;
    b3->terminator.as.ret.value = op_temp(1u);
    b3->has_terminator = true;
    expect_invalid_ir(&mod, "not available");

    /* 14. Temp used before definition in same block */
    init_raw_mod(&mod, 1u);
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 2u);
    b->instructions[0].kind = CM_IR_INST_UNARY;
    b->instructions[0].as.unary.result_temp = 2u;
    b->instructions[0].as.unary.op = CM_IR_UNOP_MINUS;
    b->instructions[0].as.unary.operand = op_temp(1u);
    b->instructions[1].kind = CM_IR_INST_UNARY;
    b->instructions[1].as.unary.result_temp = 1u;
    b->instructions[1].as.unary.op = CM_IR_UNOP_PLUS;
    b->instructions[1].as.unary.operand = op_const(3);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_temp(2u);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "not available");

    /* 15. Duplicate temp definition */
    init_raw_mod(&mod, 1u);
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 2u);
    b->instructions[0].kind = CM_IR_INST_UNARY;
    b->instructions[0].as.unary.result_temp = 1u;
    b->instructions[0].as.unary.op = CM_IR_UNOP_PLUS;
    b->instructions[0].as.unary.operand = op_const(1);
    b->instructions[1].kind = CM_IR_INST_UNARY;
    b->instructions[1].as.unary.result_temp = 1u;
    b->instructions[1].as.unary.op = CM_IR_UNOP_PLUS;
    b->instructions[1].as.unary.operand = op_const(2);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_temp(1u);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "duplicate temporary");

    /* 16. Merge slot read without write on all paths from entry */
    init_raw_mod(&mod, 1u);
    const CmIrSlot merge_s[] = {{-1, "logical result", CM_IR_SLOT_MERGE}};
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 1u, merge_s, "entry", 3u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_BRANCH;
    b->terminator.as.branch.cond = op_const(1);
    b->terminator.as.branch.nonzero = cm_arena_strdup(&mod.arena, "written");
    b->terminator.as.branch.zero = cm_arena_strdup(&mod.arena, "join");
    b->has_terminator = true;
    b2 = init_raw_blk(&mod, fn, 1u, "written", 1u);
    b2->instructions[0].kind = CM_IR_INST_WRITE;
    b2->instructions[0].as.write.slot = -1;
    b2->instructions[0].as.write.value = op_const(1);
    b2->terminator.kind = CM_IR_TERM_JUMP;
    b2->terminator.as.jump.target = cm_arena_strdup(&mod.arena, "join");
    b2->has_terminator = true;
    b3 = init_raw_blk(&mod, fn, 2u, "join", 1u);
    b3->instructions[0].kind = CM_IR_INST_READ;
    b3->instructions[0].as.read.result_temp = 1u;
    b3->instructions[0].as.read.slot = -1;
    b3->terminator.kind = CM_IR_TERM_RETURN;
    b3->terminator.as.ret.has_value = true;
    b3->terminator.as.ret.value = op_temp(1u);
    b3->has_terminator = true;
    expect_invalid_ir(&mod, "may be read before a write");

    /* 17. Call arity mismatch */
    init_raw_mod(&mod, 2u);
    const int32_t hp[] = {10};
    const CmIrSlot hs[] = {{10, "x", CM_IR_SLOT_PARAM}};
    fn = init_raw_fn(&mod, 0u, 1, "helper", CM_CAT_INT, 1u, hp, 1u, hs, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    fn = init_raw_fn(&mod, 1u, 2, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 1u);
    b->instructions[0].kind = CM_IR_INST_CALL;
    b->instructions[0].as.call.has_result = true;
    b->instructions[0].as.call.result_temp = 1u;
    b->instructions[0].as.call.function_id = 1;
    b->instructions[0].as.call.arg_count = 0u;
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_temp(1u);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "arity");

    /* 18. Return value in void function */
    init_raw_mod(&mod, 2u);
    fn = init_raw_fn(&mod, 0u, 1, "vfn", CM_CAT_VOID, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(1);
    b->has_terminator = true;
    fn = init_raw_fn(&mod, 1u, 2, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "return category");

    /* 19. Reused positive slot id across two functions */
    init_raw_mod(&mod, 2u);
    const CmIrSlot s10a[] = {{10, "a", CM_IR_SLOT_LOCAL}};
    const CmIrSlot s10b[] = {{10, "b", CM_IR_SLOT_LOCAL}};
    fn = init_raw_fn(&mod, 0u, 1, "helper", CM_CAT_VOID, 0u, NULL, 1u, s10a, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = false;
    b->has_terminator = true;
    fn = init_raw_fn(&mod, 1u, 2, "main", CM_CAT_INT, 0u, NULL, 1u, s10b, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "reused declaration identity");

    /* 20. Void call with result temp */
    init_raw_mod(&mod, 2u);
    fn = init_raw_fn(&mod, 0u, 1, "vfn", CM_CAT_VOID, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = false;
    b->has_terminator = true;
    fn = init_raw_fn(&mod, 1u, 2, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 1u);
    b->instructions[0].kind = CM_IR_INST_CALL;
    b->instructions[0].as.call.has_result = true;
    b->instructions[0].as.call.result_temp = 1u;
    b->instructions[0].as.call.function_id = 1;
    b->instructions[0].as.call.arg_count = 0u;
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_temp(1u);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "call result disagrees");

    /* 21. Missing entry block */
    init_raw_mod(&mod, 1u);
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 0u, NULL, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "not_entry", 0u);
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_const(0);
    b->has_terminator = true;
    expect_invalid_ir(&mod, "missing entry block");

    /* 22. Merge slot read after write in same block MUST pass */
    init_raw_mod(&mod, 1u);
    const CmIrSlot merge_ok[] = {{-1, "logical result", CM_IR_SLOT_MERGE}};
    fn = init_raw_fn(&mod, 0u, 1, "main", CM_CAT_INT, 0u, NULL, 1u, merge_ok, "entry", 1u);
    b = init_raw_blk(&mod, fn, 0u, "entry", 2u);
    b->instructions[0].kind = CM_IR_INST_WRITE;
    b->instructions[0].as.write.slot = -1;
    b->instructions[0].as.write.value = op_const(0);
    b->instructions[1].kind = CM_IR_INST_READ;
    b->instructions[1].as.read.result_temp = 1u;
    b->instructions[1].as.read.slot = -1;
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = op_temp(1u);
    b->has_terminator = true;
    cm_diags_init(&diags);
    assert(cm_ir_validate(&mod, &diags) == CM_OK);
    assert(cm_diags_count(&diags) == 0u);
    cm_diags_destroy(&diags);
    cm_ir_destroy(&mod);

    /* 23. cm_ir_generate error cleanup (NULL model & broken semantic model) */
    CmDiagList gen_diags;
    cm_diags_init(&gen_diags);
    assert(cm_ir_generate(NULL, &mod, &gen_diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&gen_diags) == 1u);
    assert(mod.functions == NULL && mod.function_count == 0u);
    cm_ir_destroy(&mod);
    cm_ir_destroy(&mod);

    /* Broken semantic model after parsing valid code: verify zero leaks on failure */
    CmSource src;
    CmTokenList tokens;
    CmAstProgram prog;
    CmSemanticModel sem;
    const char *bad_src = "int main(void) { int x = 1; return x; }\n";
    assert(cm_source_from_memory("broken.cm", bad_src, strlen(bad_src), &src, &gen_diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &gen_diags) == CM_OK);
    cm_source_destroy(&src);
    assert(cm_parse(&tokens, &prog, &gen_diags) == CM_OK);
    cm_tokens_destroy(&tokens);
    assert(cm_analyze(&prog, &sem, &gen_diags) == CM_OK);
    /* Corrupt decl_symbol on main function node to force mid-generation failure */
    sem.decl_symbol[prog.root->as.program.functions[0]->id] = NULL;
    assert(cm_ir_generate(&sem, &mod, &gen_diags) == CM_ERR_INTERNAL);
    assert(mod.functions == NULL && mod.function_count == 0u);
    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);
    cm_diags_destroy(&gen_diags);

    /* 24. cm_ir_dump error paths */
    CmStrBuf sb;
    cm_sb_init(&sb);
    assert(cm_ir_dump(NULL, &sb) == CM_ERR_INTERNAL);
    sb.failed = true;
    init_raw_mod(&mod, 0u);
    assert(cm_ir_dump(&mod, &sb) == CM_ERR_OOM);
    cm_ir_destroy(&mod);
    cm_sb_destroy(&sb);
}

static bool find_repo_root(char *out_buf, size_t out_cap) {
    const char *env_root = getenv("CMINOR_REPO_ROOT");
    if (env_root && env_root[0] != '\0') {
        char probe[512];
        int n = snprintf(probe, sizeof(probe), "%s/Python/cminorcc", env_root);
        if (n > 0 && (size_t)n < sizeof(probe) && access(probe, F_OK) == 0) {
            snprintf(out_buf, out_cap, "%s", env_root);
            return true;
        }
    }
    const char *candidates[] = {".", "..", "../.."};
    for (size_t i = 0u; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        char probe[512];
        int n = snprintf(probe, sizeof(probe), "%s/Python/cminorcc", candidates[i]);
        if (n > 0 && (size_t)n < sizeof(probe) && access(probe, F_OK) == 0) {
            snprintf(out_buf, out_cap, "%s", candidates[i]);
            return true;
        }
    }
    return false;
}

static bool find_c_root(char *out_buf, size_t out_cap) {
    const char *candidates[] = {".", ".."};
    for (size_t i = 0u; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        char probe[512];
        int n = snprintf(probe, sizeof(probe), "%s/examples/arithmetic.cm", candidates[i]);
        if (n > 0 && (size_t)n < sizeof(probe) && access(probe, F_OK) == 0) {
            snprintf(out_buf, out_cap, "%s", candidates[i]);
            return true;
        }
    }
    return false;
}

static void lower_ir_from_source(const CmSource *src, CmIrModule *out_mod) {
    CmDiagList diags;
    CmTokenList tokens;
    CmAstProgram prog;
    CmSemanticModel sem;

    cm_diags_init(&diags);
    assert(cm_lex(src, &tokens, &diags) == CM_OK);
    assert(cm_parse(&tokens, &prog, &diags) == CM_OK);
    cm_tokens_destroy(&tokens);
    assert(cm_analyze(&prog, &sem, &diags) == CM_OK);
    assert(cm_ir_generate(&sem, out_mod, &diags) == CM_OK);
    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);
    assert(cm_ir_validate(out_mod, &diags) == CM_OK);
    cm_diags_destroy(&diags);
}

static void test_differential_examples_and_native_exec(void) {
    char root[512];
    if (find_repo_root(root, sizeof(root))) {
        const char *examples[] = {
            "Python/examples/arithmetic.cm",
            "Python/examples/frontend.cm",
            "Python/examples/shadowing.cm",
            "Python/examples/showcase.cm",
            "Python/studio/examples/evaluation-order.cm",
            "Python/studio/examples/factorial.cm",
            "Python/studio/examples/loops.cm",
            "Python/studio/examples/mutual-recursion.cm",
            "Python/studio/examples/short-circuit.cm"
        };

        char py_driver[600];
        snprintf(py_driver, sizeof(py_driver), "%s/Python/cminorcc", root);

        for (size_t i = 0u; i < sizeof(examples) / sizeof(examples[0]); i++) {
            char path[600];
            snprintf(path, sizeof(path), "%s/%s", root, examples[i]);

            CmDiagList diags;
            CmSource src;
            CmIrModule mod;
            cm_diags_init(&diags);
            assert(cm_source_load_file(path, &src, &diags) == CM_OK);
            cm_diags_destroy(&diags);
            lower_ir_from_source(&src, &mod);
            cm_source_destroy(&src);

            CmStrBuf c_dump;
            dump_ir_checked(&mod, &c_dump);

            CmStrBuf py_dump;
            cm_sb_init(&py_dump);
            int py_exit = -1;
            const char *const py_argv[] = {"python3", py_driver, "--dump-ir", path, NULL};
            assert(run_exec_capture(py_argv, &py_dump, &py_exit) == 0);
            assert(py_exit == 0);

            if (c_dump.len != py_dump.len ||
                memcmp(cm_sb_cstr(&c_dump), cm_sb_cstr(&py_dump), c_dump.len) != 0) {
                fprintf(stderr, "IR dump mismatch on %s\n--- C ---\n%s\n--- Python ---\n%s\n",
                        examples[i], cm_sb_cstr(&c_dump), cm_sb_cstr(&py_dump));
                assert(0 && "differential IR dump mismatch");
            }

            cm_sb_destroy(&c_dump);
            cm_sb_destroy(&py_dump);

            char case_name[64];
            snprintf(case_name, sizeof(case_name), "ex_%zu", i);
            assert(compile_ir_and_exec(&mod, case_name) == 0);
            cm_ir_destroy(&mod);
        }
        return;
    }

    /* Standalone C-only fallback (e.g., clean_verify.py without Python/) */
    char c_root[512];
    assert(find_c_root(c_root, sizeof(c_root)));
    const char *c_examples[] = {
        "examples/arithmetic.cm",
        "examples/frontend.cm",
        "examples/shadowing.cm",
        "examples/showcase.cm"
    };
    for (size_t i = 0u; i < sizeof(c_examples) / sizeof(c_examples[0]); i++) {
        char path[600];
        snprintf(path, sizeof(path), "%s/%s", c_root, c_examples[i]);

        CmDiagList diags;
        CmSource src;
        CmIrModule mod;
        cm_diags_init(&diags);
        assert(cm_source_load_file(path, &src, &diags) == CM_OK);
        cm_diags_destroy(&diags);
        lower_ir_from_source(&src, &mod);
        cm_source_destroy(&src);

        char case_name[64];
        snprintf(case_name, sizeof(case_name), "c_ex_%zu", i);
        assert(compile_ir_and_exec(&mod, case_name) == 0);
        cm_ir_destroy(&mod);
    }

    const char *inline_fixtures[] = {
        "int combine(int a, int b) { return a * 10 + b; }\n"
        "int main(void) { int x = 1; int s = x + (x = 4); x = 1; int p = combine(x, x = 3); return s != 5 || p != 13; }",
        "int factorial(int n) { if (n <= 1) return 1; return n * factorial(n - 1); }\n"
        "int main(void) { return factorial(5) != 120; }",
        "int main(void) { int sum = 0; int i = 0; while (i < 3) { sum = sum + i; i = i + 1; } "
        "for (int j = 1; j <= 6; j = j + 1) { if (j == 2) continue; if (j == 5) break; sum = sum + j; } return sum != 11; }",
        "int odd(int n); int even(int n) { if (n == 0) return 1; return odd(n - 1); } "
        "int odd(int n) { if (n == 0) return 0; return even(n - 1); } int main(void) { return !even(10) || !odd(9); }",
        "int main(void) { int touched = 0; if (0 && (touched = 4)) return 1; if (1 || (touched = 5)) { ; } return touched != 0; }"
    };
    for (size_t i = 0u; i < sizeof(inline_fixtures) / sizeof(inline_fixtures[0]); i++) {
        CmDiagList diags;
        CmSource src;
        CmIrModule mod;
        cm_diags_init(&diags);
        assert(cm_source_from_memory("inline.cm", inline_fixtures[i], strlen(inline_fixtures[i]), &src, &diags) == CM_OK);
        cm_diags_destroy(&diags);
        lower_ir_from_source(&src, &mod);
        cm_source_destroy(&src);

        char case_name[64];
        snprintf(case_name, sizeof(case_name), "c_inline_%zu", i);
        assert(compile_ir_and_exec(&mod, case_name) == 0);
        cm_ir_destroy(&mod);
    }
}

int main(void) {
    test_sequencing_and_short_circuit();
    test_control_flow_and_unreachable_pruning();
    test_deep_iterative_chains();
    test_malformed_ir_rejection();
    test_differential_examples_and_native_exec();
    puts("ir tests: ALL PASSED");
    return 0;
}
