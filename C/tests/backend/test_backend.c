#include "arena.h"
#include "common.h"
#include "diagnostics.h"
#include "ir.h"
#include "llvm_backend.h"
#include "strbuf.h"

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- Arena IR fixture builder helpers ---- */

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

static void init_module(CmIrModule *mod, size_t fn_count) {
    memset(mod, 0, sizeof(*mod));
    cm_arena_init(&mod->arena, 0u);
    mod->function_count = fn_count;
    if (fn_count > 0u) {
        mod->functions = cm_arena_calloc(&mod->arena, fn_count, sizeof(CmIrFunction));
        assert(mod->functions != NULL);
    }
}

static CmIrFunction *init_function(CmIrModule *mod,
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
    assert(idx < mod->function_count);
    CmIrFunction *fn = &mod->functions[idx];
    fn->identity = identity;
    fn->name = cm_arena_strdup(&mod->arena, name);
    assert(fn->name != NULL);
    fn->result = result;
    fn->param_count = param_count;
    if (param_count > 0u) {
        fn->parameters = cm_arena_calloc(&mod->arena, param_count, sizeof(int32_t));
        assert(fn->parameters != NULL);
        memcpy(fn->parameters, params, param_count * sizeof(int32_t));
    }
    fn->slot_count = slot_count;
    fn->slot_cap = slot_count;
    if (slot_count > 0u) {
        fn->slots = cm_arena_calloc(&mod->arena, slot_count, sizeof(CmIrSlot));
        assert(fn->slots != NULL);
        for (size_t i = 0u; i < slot_count; i++) {
            fn->slots[i].identity = slots[i].identity;
            fn->slots[i].kind = slots[i].kind;
            fn->slots[i].name = cm_arena_strdup(&mod->arena, slots[i].name);
            assert(fn->slots[i].name != NULL);
        }
    }
    fn->entry = cm_arena_strdup(&mod->arena, entry);
    assert(fn->entry != NULL);
    fn->block_count = block_count;
    fn->block_cap = block_count;
    if (block_count > 0u) {
        fn->blocks = cm_arena_calloc(&mod->arena, block_count, sizeof(CmIrBlock));
        assert(fn->blocks != NULL);
    }
    return fn;
}

static CmIrBlock *init_block(CmIrModule *mod,
                             CmIrFunction *fn,
                             size_t idx,
                             const char *label,
                             size_t inst_count) {
    assert(idx < fn->block_count);
    CmIrBlock *b = &fn->blocks[idx];
    b->label = cm_arena_strdup(&mod->arena, label);
    assert(b->label != NULL);
    b->inst_count = inst_count;
    b->inst_cap = inst_count;
    if (inst_count > 0u) {
        b->instructions = cm_arena_calloc(&mod->arena, inst_count, sizeof(CmIrInst));
        assert(b->instructions != NULL);
    }
    b->has_terminator = false;
    return b;
}

static void set_read(CmIrBlock *b, size_t idx, uint32_t dst, int32_t slot) {
    assert(idx < b->inst_count);
    CmIrInst *inst = &b->instructions[idx];
    inst->kind = CM_IR_INST_READ;
    inst->as.read.result_temp = dst;
    inst->as.read.slot = slot;
}

static void set_write(CmIrBlock *b, size_t idx, int32_t slot, CmIrOperand val) {
    assert(idx < b->inst_count);
    CmIrInst *inst = &b->instructions[idx];
    inst->kind = CM_IR_INST_WRITE;
    inst->as.write.slot = slot;
    inst->as.write.value = val;
}

static void set_unary(CmIrBlock *b, size_t idx, uint32_t dst, CmIrUnaryOp op, CmIrOperand operand) {
    assert(idx < b->inst_count);
    CmIrInst *inst = &b->instructions[idx];
    inst->kind = CM_IR_INST_UNARY;
    inst->as.unary.result_temp = dst;
    inst->as.unary.op = op;
    inst->as.unary.operand = operand;
}

static void set_binary(CmIrBlock *b,
                       size_t idx,
                       uint32_t dst,
                       CmIrBinaryOp op,
                       CmIrOperand left,
                       CmIrOperand right) {
    assert(idx < b->inst_count);
    CmIrInst *inst = &b->instructions[idx];
    inst->kind = CM_IR_INST_BINARY;
    inst->as.binary.result_temp = dst;
    inst->as.binary.op = op;
    inst->as.binary.left = left;
    inst->as.binary.right = right;
}

static void set_call(CmIrModule *mod,
                     CmIrBlock *b,
                     size_t idx,
                     bool has_result,
                     uint32_t dst,
                     int32_t function_id,
                     size_t arg_count,
                     const CmIrOperand *args) {
    assert(idx < b->inst_count);
    CmIrInst *inst = &b->instructions[idx];
    inst->kind = CM_IR_INST_CALL;
    inst->as.call.has_result = has_result;
    inst->as.call.result_temp = dst;
    inst->as.call.function_id = function_id;
    inst->as.call.arg_count = arg_count;
    if (arg_count > 0u) {
        inst->as.call.args = cm_arena_calloc(&mod->arena, arg_count, sizeof(CmIrOperand));
        assert(inst->as.call.args != NULL);
        memcpy(inst->as.call.args, args, arg_count * sizeof(CmIrOperand));
    }
}

static void set_jump(CmIrModule *mod, CmIrBlock *b, const char *target) {
    b->terminator.kind = CM_IR_TERM_JUMP;
    b->terminator.as.jump.target = cm_arena_strdup(&mod->arena, target);
    assert(b->terminator.as.jump.target != NULL);
    b->has_terminator = true;
}

static void set_branch(CmIrModule *mod,
                       CmIrBlock *b,
                       CmIrOperand cond,
                       const char *nonzero,
                       const char *zero) {
    b->terminator.kind = CM_IR_TERM_BRANCH;
    b->terminator.as.branch.cond = cond;
    b->terminator.as.branch.nonzero = cm_arena_strdup(&mod->arena, nonzero);
    b->terminator.as.branch.zero = cm_arena_strdup(&mod->arena, zero);
    assert(b->terminator.as.branch.nonzero != NULL);
    assert(b->terminator.as.branch.zero != NULL);
    b->has_terminator = true;
}

static void set_ret_val(CmIrBlock *b, CmIrOperand val) {
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = true;
    b->terminator.as.ret.value = val;
    b->has_terminator = true;
}

static void set_ret_void(CmIrBlock *b) {
    b->terminator.kind = CM_IR_TERM_RETURN;
    b->terminator.as.ret.has_value = false;
    b->has_terminator = true;
}

/* ---- Native toolchain execution helpers (fork + execvp) ---- */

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

static void write_file_exact(const char *path, const char *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    if (len > 0u) {
        assert(fwrite(data, 1u, len, fp) == len);
    }
    assert(fclose(fp) == 0);
}

static int compile_and_run_module(const CmIrModule *mod, const char *case_name, CmStrBuf *ir_out) {
    CmStrBuf local_ir;
    cm_sb_init(&local_ir);
    CmDiagList diags;
    cm_diags_init(&diags);

    CmResult rc = cm_llvm_emit(mod, &local_ir, &diags);
    assert(rc == CM_OK);
    assert(cm_diags_count(&diags) == 0u);
    assert(!local_ir.failed);

    /* Determinism check: second emission must match byte-for-byte. */
    CmStrBuf second_ir;
    cm_sb_init(&second_ir);
    assert(cm_llvm_emit(mod, &second_ir, &diags) == CM_OK);
    assert(local_ir.len == second_ir.len);
    assert(memcmp(cm_sb_cstr(&local_ir), cm_sb_cstr(&second_ir), local_ir.len) == 0);
    cm_sb_destroy(&second_ir);

    char tmp_template[] = "/tmp/cminor_backend_XXXXXX";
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

    write_file_exact(ll_path, cm_sb_cstr(&local_ir), local_ir.len);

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
    if (run_exec_wait(llc_argv, &tool_exit) != 0 || tool_exit != 0) {
        fprintf(stderr, "llc failed on %s (exit=%d)\n%s\n", case_name, tool_exit, cm_sb_cstr(&local_ir));
        assert(0 && "llc failed");
    }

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

    if (ir_out) {
        assert(cm_sb_append_n(ir_out, cm_sb_cstr(&local_ir), local_ir.len));
    }
    cm_sb_destroy(&local_ir);
    cm_diags_destroy(&diags);
    return prog_exit;
}

/* ---- Test Cases ---- */

/* 1. Arithmetic, unary (+, -, !, truth), negative sdiv/srem, and out-of-order entry block */
static void test_arithmetic_and_entry_order(void) {
    CmIrModule mod;
    init_module(&mod, 1u);

    const CmIrSlot slots[] = {
        {1, "x", CM_IR_SLOT_LOCAL},
        {2, "y", CM_IR_SLOT_LOCAL}
    };
    CmIrFunction *main_fn = init_function(&mod, 0u, 1, "main", CM_CAT_INT,
                                          0u, NULL, 2u, slots, "entry", 2u);

    /* Deliberately place "finish" at index 0 and "entry" at index 1! */
    CmIrBlock *finish = init_block(&mod, main_fn, 0u, "finish", 21u);
    set_read(finish, 0u, 1u, 1);                                  /* t1 = -7 */
    set_read(finish, 1u, 2u, 2);                                  /* t2 = 3 */
    set_binary(finish, 2u, 3u, CM_IR_BINOP_DIV, op_temp(1u), op_temp(2u));    /* t3 = -2 */
    set_binary(finish, 3u, 4u, CM_IR_BINOP_MOD, op_temp(1u), op_temp(2u));    /* t4 = -1 */
    set_unary(finish, 4u, 5u, CM_IR_UNOP_PLUS, op_temp(3u));      /* t5 = -2 */
    set_unary(finish, 5u, 6u, CM_IR_UNOP_MINUS, op_temp(4u));     /* t6 = 1 */
    set_unary(finish, 6u, 7u, CM_IR_UNOP_NOT, op_const(0));       /* t7 = 1 */
    set_unary(finish, 7u, 8u, CM_IR_UNOP_NOT, op_const(5));       /* t8 = 0 */
    set_unary(finish, 8u, 9u, CM_IR_UNOP_TRUTH, op_const(-9));    /* t9 = 1 */
    set_unary(finish, 9u, 10u, CM_IR_UNOP_TRUTH, op_const(0));    /* t10 = 0 */
    set_binary(finish, 10u, 11u, CM_IR_BINOP_MUL, op_temp(5u), op_const(-10)); /* t11 = 20 */
    set_binary(finish, 11u, 12u, CM_IR_BINOP_MUL, op_temp(6u), op_const(30));  /* t12 = 30 */
    set_binary(finish, 12u, 13u, CM_IR_BINOP_ADD, op_temp(11u), op_temp(12u)); /* t13 = 50 */
    set_binary(finish, 13u, 14u, CM_IR_BINOP_MUL, op_temp(7u), op_const(1));   /* t14 = 1 */
    set_binary(finish, 14u, 15u, CM_IR_BINOP_MUL, op_temp(8u), op_const(2));   /* t15 = 0 */
    set_binary(finish, 15u, 16u, CM_IR_BINOP_MUL, op_temp(9u), op_const(4));   /* t16 = 4 */
    set_binary(finish, 16u, 17u, CM_IR_BINOP_MUL, op_temp(10u), op_const(8));  /* t17 = 0 */
    set_binary(finish, 17u, 18u, CM_IR_BINOP_ADD, op_temp(13u), op_temp(14u)); /* t18 = 51 */
    set_binary(finish, 18u, 19u, CM_IR_BINOP_ADD, op_temp(18u), op_temp(15u)); /* t19 = 51 */
    set_binary(finish, 19u, 20u, CM_IR_BINOP_ADD, op_temp(19u), op_temp(16u)); /* t20 = 55 */
    set_binary(finish, 20u, 21u, CM_IR_BINOP_ADD, op_temp(20u), op_temp(17u)); /* t21 = 55 */
    set_ret_val(finish, op_temp(21u));

    CmIrBlock *entry = init_block(&mod, main_fn, 1u, "entry", 2u);
    set_write(entry, 0u, 1, op_const(-7));
    set_write(entry, 1u, 2, op_const(3));
    set_jump(&mod, entry, "finish");

    CmStrBuf ir;
    cm_sb_init(&ir);
    int exit_code = compile_and_run_module(&mod, "arith_entry_order", &ir);
    assert(exit_code == 55);

    /* Verify entry block was emitted BEFORE finish block */
    const char *text = cm_sb_cstr(&ir);
    const char *entry_pos = strstr(text, "entry:\n");
    const char *finish_pos = strstr(text, "finish:\n");
    assert(entry_pos != NULL && finish_pos != NULL);
    assert(entry_pos < finish_pos);
    assert(strstr(text, "source_filename = \"cminor\"\n") != NULL);
    assert(strstr(text, "target triple = \"x86_64-pc-linux-gnu\"\n") != NULL);
    assert(strstr(text, "define i32 @main() {\n") != NULL);
    assert(strstr(text, "  %slot.1 = alloca i32, align 4\n") != NULL);
    assert(strstr(text, "  %slot.2 = alloca i32, align 4\n") != NULL);
    assert(strstr(text, "  %t3 = sdiv i32 %t1, %t2\n") != NULL);
    assert(strstr(text, "  %t4 = srem i32 %t1, %t2\n") != NULL);

    cm_sb_destroy(&ir);
    cm_arena_destroy(&mod.arena);
}

/* 2. Signed comparisons (<, <=, >, >=, ==, !=) */
static void test_signed_comparisons(void) {
    CmIrModule mod;
    init_module(&mod, 1u);

    CmIrFunction *main_fn = init_function(&mod, 0u, 1, "main", CM_CAT_INT,
                                          0u, NULL, 0u, NULL, "entry", 1u);

    /* Signed checks using negative and positive constants:
       t1 = (-5 < 2)   -> 1 (bit 0 = 1)
       t2 = (2 < -5)   -> 0
       t3 = (-3 <= -3) -> 1 (bit 1 = 2)
       t4 = (-2 <= -3) -> 0
       t5 = (4 > -10)  -> 1 (bit 2 = 4)
       t6 = (-10 > 4)  -> 0
       t7 = (-3 >= -3) -> 1 (bit 3 = 8)
       t8 = (-4 >= -3) -> 0
       t9 = (-7 == -7) -> 1 (bit 4 = 16)
       t10 = (-7 != 7) -> 1 (bit 5 = 32)
       Expected bitmask = 1 + 2 + 4 + 8 + 16 + 32 = 63 */
    CmIrBlock *b = init_block(&mod, main_fn, 0u, "entry", 25u);
    set_binary(b, 0u, 1u, CM_IR_BINOP_LT, op_const(-5), op_const(2));
    set_binary(b, 1u, 2u, CM_IR_BINOP_LT, op_const(2), op_const(-5));
    set_binary(b, 2u, 3u, CM_IR_BINOP_LE, op_const(-3), op_const(-3));
    set_binary(b, 3u, 4u, CM_IR_BINOP_LE, op_const(-2), op_const(-3));
    set_binary(b, 4u, 5u, CM_IR_BINOP_GT, op_const(4), op_const(-10));
    set_binary(b, 5u, 6u, CM_IR_BINOP_GT, op_const(-10), op_const(4));
    set_binary(b, 6u, 7u, CM_IR_BINOP_GE, op_const(-3), op_const(-3));
    set_binary(b, 7u, 8u, CM_IR_BINOP_GE, op_const(-4), op_const(-3));
    set_binary(b, 8u, 9u, CM_IR_BINOP_EQ, op_const(-7), op_const(-7));
    set_binary(b, 9u, 10u, CM_IR_BINOP_NE, op_const(-7), op_const(7));

    set_binary(b, 10u, 11u, CM_IR_BINOP_MUL, op_temp(3u), op_const(2));
    set_binary(b, 11u, 12u, CM_IR_BINOP_ADD, op_temp(1u), op_temp(11u));
    set_binary(b, 12u, 13u, CM_IR_BINOP_MUL, op_temp(5u), op_const(4));
    set_binary(b, 13u, 14u, CM_IR_BINOP_MUL, op_temp(7u), op_const(8));
    set_binary(b, 14u, 15u, CM_IR_BINOP_ADD, op_temp(13u), op_temp(14u));
    set_binary(b, 15u, 16u, CM_IR_BINOP_ADD, op_temp(12u), op_temp(15u));
    set_binary(b, 16u, 17u, CM_IR_BINOP_MUL, op_temp(9u), op_const(16));
    set_binary(b, 17u, 18u, CM_IR_BINOP_MUL, op_temp(10u), op_const(32));
    set_binary(b, 18u, 19u, CM_IR_BINOP_ADD, op_temp(17u), op_temp(18u));
    set_binary(b, 19u, 20u, CM_IR_BINOP_ADD, op_temp(16u), op_temp(19u));
    set_binary(b, 20u, 21u, CM_IR_BINOP_ADD, op_temp(2u), op_temp(4u));
    set_binary(b, 21u, 22u, CM_IR_BINOP_ADD, op_temp(6u), op_temp(8u));
    set_binary(b, 22u, 23u, CM_IR_BINOP_ADD, op_temp(21u), op_temp(22u));
    set_binary(b, 23u, 24u, CM_IR_BINOP_MUL, op_temp(23u), op_const(64));
    set_binary(b, 24u, 25u, CM_IR_BINOP_ADD, op_temp(20u), op_temp(24u));
    set_ret_val(b, op_temp(25u));

    int exit_code = compile_and_run_module(&mod, "signed_cmp", NULL);
    assert(exit_code == 63);
    cm_arena_destroy(&mod.arena);
}

/* 3. Direct calls, recursion (factorial), and mutual recursion (is_even / is_odd) */
static void test_recursion_and_mutual_recursion(void) {
    CmIrModule mod;
    init_module(&mod, 4u);

    /* fn 1: fact(n @ slot 10) -> factorial(5) == 120 */
    const int32_t fact_params[] = {10};
    const CmIrSlot fact_slots[] = {{10, "n", CM_IR_SLOT_PARAM}};
    CmIrFunction *fact = init_function(&mod, 0u, 100, "fact", CM_CAT_INT,
                                       1u, fact_params, 1u, fact_slots, "entry", 3u);
    CmIrBlock *f_entry = init_block(&mod, fact, 0u, "entry", 2u);
    set_read(f_entry, 0u, 1u, 10);
    set_binary(f_entry, 1u, 2u, CM_IR_BINOP_LE, op_temp(1u), op_const(1));
    set_branch(&mod, f_entry, op_temp(2u), "base", "rec");

    CmIrBlock *f_base = init_block(&mod, fact, 1u, "base", 0u);
    set_ret_val(f_base, op_const(1));

    CmIrBlock *f_rec = init_block(&mod, fact, 2u, "rec", 5u);
    set_read(f_rec, 0u, 3u, 10);
    set_binary(f_rec, 1u, 4u, CM_IR_BINOP_SUB, op_temp(3u), op_const(1));
    const CmIrOperand f_args[] = {op_temp(4u)};
    set_call(&mod, f_rec, 2u, true, 5u, 100, 1u, f_args);
    set_read(f_rec, 3u, 6u, 10);
    set_binary(f_rec, 4u, 7u, CM_IR_BINOP_MUL, op_temp(6u), op_temp(5u));
    set_ret_val(f_rec, op_temp(7u));

    /* fn 2 (id 200): is_even(n @ slot 20) -> calls is_odd(id 300) */
    const int32_t even_params[] = {20};
    const CmIrSlot even_slots[] = {{20, "n", CM_IR_SLOT_PARAM}};
    CmIrFunction *is_even = init_function(&mod, 1u, 200, "is_even", CM_CAT_INT,
                                          1u, even_params, 1u, even_slots, "entry", 3u);
    CmIrBlock *e_entry = init_block(&mod, is_even, 0u, "entry", 2u);
    set_read(e_entry, 0u, 1u, 20);
    set_binary(e_entry, 1u, 2u, CM_IR_BINOP_EQ, op_temp(1u), op_const(0));
    set_branch(&mod, e_entry, op_temp(2u), "zero", "step");

    CmIrBlock *e_zero = init_block(&mod, is_even, 1u, "zero", 0u);
    set_ret_val(e_zero, op_const(1));

    CmIrBlock *e_step = init_block(&mod, is_even, 2u, "step", 3u);
    set_read(e_step, 0u, 3u, 20);
    set_binary(e_step, 1u, 4u, CM_IR_BINOP_SUB, op_temp(3u), op_const(1));
    const CmIrOperand e_args[] = {op_temp(4u)};
    set_call(&mod, e_step, 2u, true, 5u, 300, 1u, e_args);
    set_ret_val(e_step, op_temp(5u));

    /* fn 3 (id 300): is_odd(n @ slot 30) -> calls is_even(id 200) */
    const int32_t odd_params[] = {30};
    const CmIrSlot odd_slots[] = {{30, "n", CM_IR_SLOT_PARAM}};
    CmIrFunction *is_odd = init_function(&mod, 2u, 300, "is_odd", CM_CAT_INT,
                                         1u, odd_params, 1u, odd_slots, "entry", 3u);
    CmIrBlock *o_entry = init_block(&mod, is_odd, 0u, "entry", 2u);
    set_read(o_entry, 0u, 1u, 30);
    set_binary(o_entry, 1u, 2u, CM_IR_BINOP_EQ, op_temp(1u), op_const(0));
    set_branch(&mod, o_entry, op_temp(2u), "zero", "step");

    CmIrBlock *o_zero = init_block(&mod, is_odd, 1u, "zero", 0u);
    set_ret_val(o_zero, op_const(0));

    CmIrBlock *o_step = init_block(&mod, is_odd, 2u, "step", 3u);
    set_read(o_step, 0u, 3u, 30);
    set_binary(o_step, 1u, 4u, CM_IR_BINOP_SUB, op_temp(3u), op_const(1));
    const CmIrOperand o_args[] = {op_temp(4u)};
    set_call(&mod, o_step, 2u, true, 5u, 200, 1u, o_args);
    set_ret_val(o_step, op_temp(5u));

    /* main: fact(5) + is_even(8) * 3 + is_odd(7) * 5 + is_even(7) * 10 = 120 + 3 + 5 + 0 = 128 */
    CmIrFunction *main_fn = init_function(&mod, 3u, 400, "main", CM_CAT_INT,
                                          0u, NULL, 0u, NULL, "entry", 1u);
    CmIrBlock *m = init_block(&mod, main_fn, 0u, "entry", 11u);
    const CmIrOperand a5[] = {op_const(5)};
    const CmIrOperand a8[] = {op_const(8)};
    const CmIrOperand a7[] = {op_const(7)};
    set_call(&mod, m, 0u, true, 1u, 100, 1u, a5);           /* 120 */
    set_call(&mod, m, 1u, true, 2u, 200, 1u, a8);           /* 1 */
    set_call(&mod, m, 2u, true, 3u, 300, 1u, a7);           /* 1 */
    set_call(&mod, m, 3u, true, 4u, 200, 1u, a7);           /* 0 */
    set_call(&mod, m, 4u, false, 0u, 100, 1u, a5);          /* discarded int return */
    set_binary(m, 5u, 5u, CM_IR_BINOP_MUL, op_temp(2u), op_const(3));
    set_binary(m, 6u, 6u, CM_IR_BINOP_MUL, op_temp(3u), op_const(5));
    set_binary(m, 7u, 7u, CM_IR_BINOP_MUL, op_temp(4u), op_const(10));
    set_binary(m, 8u, 8u, CM_IR_BINOP_ADD, op_temp(1u), op_temp(5u));
    set_binary(m, 9u, 9u, CM_IR_BINOP_ADD, op_temp(8u), op_temp(6u));
    set_binary(m, 10u, 10u, CM_IR_BINOP_ADD, op_temp(9u), op_temp(7u));
    set_ret_val(m, op_temp(10u));

    CmStrBuf ir;
    cm_sb_init(&ir);
    int exit_code = compile_and_run_module(&mod, "recursion", &ir);
    assert(exit_code == 128);
    assert(strstr(cm_sb_cstr(&ir), "define internal i32 @cm.fn.100(i32 %arg.10) {\n") != NULL);
    assert(strstr(cm_sb_cstr(&ir), "  call i32 @cm.fn.100(i32 5)\n") != NULL);

    cm_sb_destroy(&ir);
    cm_arena_destroy(&mod.arena);
}

/* 4. Six-parameter function call (System V AMD64 ABI 6 register arguments) */
static void test_six_params_and_void_function(void) {
    CmIrModule mod;
    init_module(&mod, 3u);

    /* weighted6(p1..p6 @ slots 1..6) = 1*p1 + 2*p2 + 3*p3 + 4*p4 + 5*p5 + 6*p6 */
    const int32_t w_params[] = {1, 2, 3, 4, 5, 6};
    const CmIrSlot w_slots[] = {
        {1, "a", CM_IR_SLOT_PARAM},
        {2, "b", CM_IR_SLOT_PARAM},
        {3, "c", CM_IR_SLOT_PARAM},
        {4, "d", CM_IR_SLOT_PARAM},
        {5, "e", CM_IR_SLOT_PARAM},
        {6, "f", CM_IR_SLOT_PARAM}
    };
    CmIrFunction *wfn = init_function(&mod, 0u, 10, "weighted6", CM_CAT_INT,
                                      6u, w_params, 6u, w_slots, "entry", 1u);
    CmIrBlock *wb = init_block(&mod, wfn, 0u, "entry", 16u);
    set_read(wb, 0u, 1u, 1);
    set_read(wb, 1u, 2u, 2);
    set_read(wb, 2u, 3u, 3);
    set_read(wb, 3u, 4u, 4);
    set_read(wb, 4u, 5u, 5);
    set_read(wb, 5u, 6u, 6);
    set_binary(wb, 6u, 7u, CM_IR_BINOP_MUL, op_temp(2u), op_const(2));
    set_binary(wb, 7u, 8u, CM_IR_BINOP_MUL, op_temp(3u), op_const(3));
    set_binary(wb, 8u, 9u, CM_IR_BINOP_MUL, op_temp(4u), op_const(4));
    set_binary(wb, 9u, 10u, CM_IR_BINOP_MUL, op_temp(5u), op_const(5));
    set_binary(wb, 10u, 11u, CM_IR_BINOP_MUL, op_temp(6u), op_const(6));
    set_binary(wb, 11u, 12u, CM_IR_BINOP_ADD, op_temp(1u), op_temp(7u));
    set_binary(wb, 12u, 13u, CM_IR_BINOP_ADD, op_temp(12u), op_temp(8u));
    set_binary(wb, 13u, 14u, CM_IR_BINOP_ADD, op_temp(13u), op_temp(9u));
    set_binary(wb, 14u, 15u, CM_IR_BINOP_ADD, op_temp(14u), op_temp(10u));
    set_binary(wb, 15u, 16u, CM_IR_BINOP_ADD, op_temp(15u), op_temp(11u));
    set_ret_val(wb, op_temp(16u));

    /* void noop_check(int x @ slot 11) with conditional early void return */
    const int32_t v_params[] = {11};
    const CmIrSlot v_slots[] = {{11, "x", CM_IR_SLOT_PARAM}};
    CmIrFunction *vfn = init_function(&mod, 1u, 20, "noop_check", CM_CAT_VOID,
                                      1u, v_params, 1u, v_slots, "entry", 3u);
    CmIrBlock *vb0 = init_block(&mod, vfn, 0u, "entry", 2u);
    set_read(vb0, 0u, 1u, 11);
    set_binary(vb0, 1u, 2u, CM_IR_BINOP_LT, op_temp(1u), op_const(0));
    set_branch(&mod, vb0, op_temp(2u), "early", "normal");

    CmIrBlock *vb1 = init_block(&mod, vfn, 1u, "early", 0u);
    set_ret_void(vb1);

    CmIrBlock *vb2 = init_block(&mod, vfn, 2u, "normal", 0u);
    set_ret_void(vb2);

    /* main: call noop_check(-1), noop_check(5), then weighted6(1, 2, 3, 4, 5, 6)
       = 1 + 4 + 9 + 16 + 25 + 36 = 91 */
    CmIrFunction *main_fn = init_function(&mod, 2u, 30, "main", CM_CAT_INT,
                                          0u, NULL, 0u, NULL, "entry", 1u);
    CmIrBlock *mb = init_block(&mod, main_fn, 0u, "entry", 3u);
    const CmIrOperand v_arg1[] = {op_const(-1)};
    const CmIrOperand v_arg2[] = {op_const(5)};
    const CmIrOperand w_args[] = {
        op_const(1), op_const(2), op_const(3), op_const(4), op_const(5), op_const(6)
    };
    set_call(&mod, mb, 0u, false, 0u, 20, 1u, v_arg1);
    set_call(&mod, mb, 1u, false, 0u, 20, 1u, v_arg2);
    set_call(&mod, mb, 2u, true, 1u, 10, 6u, w_args);
    set_ret_val(mb, op_temp(1u));

    CmStrBuf ir;
    cm_sb_init(&ir);
    int exit_code = compile_and_run_module(&mod, "six_params_void", &ir);
    assert(exit_code == 91);
    assert(strstr(cm_sb_cstr(&ir),
                  "define internal i32 @cm.fn.10(i32 %arg.1, i32 %arg.2, i32 %arg.3, "
                  "i32 %arg.4, i32 %arg.5, i32 %arg.6) {\n") != NULL);
    assert(strstr(cm_sb_cstr(&ir), "define internal void @cm.fn.20(i32 %arg.11) {\n") != NULL);
    assert(strstr(cm_sb_cstr(&ir), "  call void @cm.fn.20(i32 -1)\n") != NULL);
    assert(strstr(cm_sb_cstr(&ir), "  ret void\n") != NULL);

    cm_sb_destroy(&ir);
    cm_arena_destroy(&mod.arena);
}

/* 5. Branches, while loop, and short-circuit merge slots (negative slot IDs) */
static void test_loops_and_short_circuit_merge_slots(void) {
    CmIrModule mod;
    init_module(&mod, 1u);

    /* main:
       sum = 0 (slot 1), i = 1 (slot 2)
       while (i <= 10) { sum = sum + i; i = i + 1; } -> sum = 55
       Short-circuit (0 && (1 / 0)):
         merge slot -1 initialized to 0 if LHS == 0, skipping RHS (would trap with SIGFPE if run!)
       Short-circuit (1 || (1 / 0)):
         merge slot -2 initialized to 1 if LHS != 0, skipping RHS (would trap with SIGFPE if run!)
       Return sum + merge(-1)*10 + merge(-2)*20 = 55 + 0 + 20 = 75.
    */
    const CmIrSlot slots[] = {
        {1, "sum", CM_IR_SLOT_LOCAL},
        {2, "i", CM_IR_SLOT_LOCAL},
        {-1, "sc_and", CM_IR_SLOT_MERGE},
        {-2, "sc_or", CM_IR_SLOT_MERGE}
    };
    CmIrFunction *main_fn = init_function(&mod, 0u, 1, "main", CM_CAT_INT,
                                          0u, NULL, 4u, slots, "entry", 10u);

    CmIrBlock *entry = init_block(&mod, main_fn, 0u, "entry", 2u);
    set_write(entry, 0u, 1, op_const(0));
    set_write(entry, 1u, 2, op_const(1));
    set_jump(&mod, entry, "loop_cond");

    CmIrBlock *loop_cond = init_block(&mod, main_fn, 1u, "loop_cond", 2u);
    set_read(loop_cond, 0u, 1u, 2);
    set_binary(loop_cond, 1u, 2u, CM_IR_BINOP_LE, op_temp(1u), op_const(10));
    set_branch(&mod, loop_cond, op_temp(2u), "loop_body", "and_lhs");

    CmIrBlock *loop_body = init_block(&mod, main_fn, 2u, "loop_body", 6u);
    set_read(loop_body, 0u, 3u, 1);
    set_read(loop_body, 1u, 4u, 2);
    set_binary(loop_body, 2u, 5u, CM_IR_BINOP_ADD, op_temp(3u), op_temp(4u));
    set_write(loop_body, 3u, 1, op_temp(5u));
    set_binary(loop_body, 4u, 6u, CM_IR_BINOP_ADD, op_temp(4u), op_const(1));
    set_write(loop_body, 5u, 2, op_temp(6u));
    set_jump(&mod, loop_body, "loop_cond");

    /* 0 && (1 / 0) */
    CmIrBlock *and_lhs = init_block(&mod, main_fn, 3u, "and_lhs", 0u);
    set_branch(&mod, and_lhs, op_const(0), "and_rhs", "and_false");

    CmIrBlock *and_rhs = init_block(&mod, main_fn, 4u, "and_rhs", 3u);
    set_binary(and_rhs, 0u, 7u, CM_IR_BINOP_DIV, op_const(1), op_const(0)); /* trap if executed */
    set_unary(and_rhs, 1u, 8u, CM_IR_UNOP_TRUTH, op_temp(7u));
    set_write(and_rhs, 2u, -1, op_temp(8u));
    set_jump(&mod, and_rhs, "or_lhs");

    CmIrBlock *and_false = init_block(&mod, main_fn, 5u, "and_false", 1u);
    set_write(and_false, 0u, -1, op_const(0));
    set_jump(&mod, and_false, "or_lhs");

    /* 1 || (1 / 0) */
    CmIrBlock *or_lhs = init_block(&mod, main_fn, 6u, "or_lhs", 0u);
    set_branch(&mod, or_lhs, op_const(1), "or_true", "or_rhs");

    CmIrBlock *or_true = init_block(&mod, main_fn, 7u, "or_true", 1u);
    set_write(or_true, 0u, -2, op_const(1));
    set_jump(&mod, or_true, "done");

    CmIrBlock *or_rhs = init_block(&mod, main_fn, 8u, "or_rhs", 3u);
    set_binary(or_rhs, 0u, 9u, CM_IR_BINOP_DIV, op_const(1), op_const(0)); /* trap if executed */
    set_unary(or_rhs, 1u, 10u, CM_IR_UNOP_TRUTH, op_temp(9u));
    set_write(or_rhs, 2u, -2, op_temp(10u));
    set_jump(&mod, or_rhs, "done");

    CmIrBlock *done = init_block(&mod, main_fn, 9u, "done", 7u);
    set_read(done, 0u, 11u, 1);   /* sum = 55 */
    set_read(done, 1u, 12u, -1);  /* 0 */
    set_read(done, 2u, 13u, -2);  /* 1 */
    set_binary(done, 3u, 14u, CM_IR_BINOP_MUL, op_temp(12u), op_const(10));
    set_binary(done, 4u, 15u, CM_IR_BINOP_MUL, op_temp(13u), op_const(20));
    set_binary(done, 5u, 16u, CM_IR_BINOP_ADD, op_temp(11u), op_temp(14u));
    set_binary(done, 6u, 17u, CM_IR_BINOP_ADD, op_temp(16u), op_temp(15u));
    set_ret_val(done, op_temp(17u));

    CmStrBuf ir;
    cm_sb_init(&ir);
    int exit_code = compile_and_run_module(&mod, "loops_sc", &ir);
    assert(exit_code == 75);
    assert(strstr(cm_sb_cstr(&ir), "  %merge.1 = alloca i32, align 4\n") != NULL);
    assert(strstr(cm_sb_cstr(&ir), "  %merge.2 = alloca i32, align 4\n") != NULL);
    assert(strstr(cm_sb_cstr(&ir), "  store i32 0, ptr %merge.1, align 4\n") != NULL);
    assert(strstr(cm_sb_cstr(&ir), "  store i32 1, ptr %merge.2, align 4\n") != NULL);

    cm_sb_destroy(&ir);
    cm_arena_destroy(&mod.arena);
}

/* 6. Error handling & negative contract tests */
static void test_error_handling(void) {
    CmStrBuf out;
    CmDiagList diags;
    CmIrModule mod;

    /* NULL inputs */
    cm_sb_init(&out);
    cm_diags_init(&diags);
    assert(cm_llvm_emit(NULL, &out, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == CM_DIAG_INTERNAL_ERROR);
    assert(cm_llvm_emit(NULL, NULL, NULL) == CM_ERR_INTERNAL);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&out);

    init_module(&mod, 0u);
    cm_diags_init(&diags);
    assert(cm_llvm_emit(&mod, NULL, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    cm_diags_destroy(&diags);
    cm_arena_destroy(&mod.arena);

    /* Sticky OOM in CmStrBuf */
    init_module(&mod, 0u);
    cm_sb_init(&out);
    cm_diags_init(&diags);
    out.failed = true;
    assert(cm_llvm_emit(&mod, &out, &diags) == CM_ERR_OOM);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == CM_DIAG_INTERNAL_ERROR);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&out);
    cm_arena_destroy(&mod.arena);

    /* Missing entry block */
    init_module(&mod, 1u);
    CmIrFunction *fn = init_function(&mod, 0u, 1, "main", CM_CAT_INT,
                                     0u, NULL, 0u, NULL, "missing_entry", 1u);
    CmIrBlock *b = init_block(&mod, fn, 0u, "other", 0u);
    set_ret_val(b, op_const(0));

    cm_sb_init(&out);
    cm_diags_init(&diags);
    assert(cm_llvm_emit(&mod, &out, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&out);
    cm_arena_destroy(&mod.arena);

    /* Unknown call target */
    init_module(&mod, 1u);
    fn = init_function(&mod, 0u, 1, "main", CM_CAT_INT,
                       0u, NULL, 0u, NULL, "entry", 1u);
    b = init_block(&mod, fn, 0u, "entry", 1u);
    set_call(&mod, b, 0u, true, 1u, 999, 0u, NULL);
    set_ret_val(b, op_temp(1u));

    cm_sb_init(&out);
    cm_diags_init(&diags);
    assert(cm_llvm_emit(&mod, &out, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&out);
    cm_arena_destroy(&mod.arena);

    /* Void call with result temp */
    init_module(&mod, 2u);
    CmIrFunction *vfn = init_function(&mod, 0u, 1, "helper", CM_CAT_VOID,
                                      0u, NULL, 0u, NULL, "entry", 1u);
    CmIrBlock *vb = init_block(&mod, vfn, 0u, "entry", 0u);
    set_ret_void(vb);
    fn = init_function(&mod, 1u, 2, "main", CM_CAT_INT,
                       0u, NULL, 0u, NULL, "entry", 1u);
    b = init_block(&mod, fn, 0u, "entry", 1u);
    set_call(&mod, b, 0u, true, 1u, 1, 0u, NULL);
    set_ret_val(b, op_const(0));

    cm_sb_init(&out);
    cm_diags_init(&diags);
    assert(cm_llvm_emit(&mod, &out, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&out);
    cm_arena_destroy(&mod.arena);

    /* Void return with value */
    init_module(&mod, 1u);
    vfn = init_function(&mod, 0u, 1, "helper", CM_CAT_VOID,
                        0u, NULL, 0u, NULL, "entry", 1u);
    vb = init_block(&mod, vfn, 0u, "entry", 0u);
    set_ret_val(vb, op_const(1));

    cm_sb_init(&out);
    cm_diags_init(&diags);
    assert(cm_llvm_emit(&mod, &out, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&out);
    cm_arena_destroy(&mod.arena);

    /* Invalid slot id 0 */
    init_module(&mod, 1u);
    const CmIrSlot zero_slot[] = {{0, "bad", CM_IR_SLOT_LOCAL}};
    fn = init_function(&mod, 0u, 1, "main", CM_CAT_INT,
                       0u, NULL, 1u, zero_slot, "entry", 1u);
    b = init_block(&mod, fn, 0u, "entry", 0u);
    set_ret_val(b, op_const(0));

    cm_sb_init(&out);
    cm_diags_init(&diags);
    assert(cm_llvm_emit(&mod, &out, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&out);
    cm_arena_destroy(&mod.arena);
}

int main(void) {
    test_arithmetic_and_entry_order();
    test_signed_comparisons();
    test_recursion_and_mutual_recursion();
    test_six_params_and_void_function();
    test_loops_and_short_circuit_merge_slots();
    test_error_handling();
    puts("backend tests: ALL PASSED");
    return 0;
}
