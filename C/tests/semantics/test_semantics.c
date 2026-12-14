#include "ast.h"
#include "common.h"
#include "diagnostics.h"
#include "lexer.h"
#include "parser.h"
#include "semantics.h"
#include "source.h"
#include "strbuf.h"
#include "symbols.h"
#include "tokens.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

CmSymbol *cm_scope_lookup(const CmScope *scope, const char *name);

static void analyze_ok(const char *path,
                       const char *text,
                       size_t len,
                       CmAstProgram *prog_out,
                       CmSemanticModel *sem_out) {
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;

    cm_diags_init(&diags);
    assert(cm_source_from_memory(path, text, len, &src, &diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &diags) == CM_OK);
    cm_source_destroy(&src);

    assert(cm_parse(&tokens, prog_out, &diags) == CM_OK);
    cm_tokens_destroy(&tokens);

    CmResult rc = cm_analyze(prog_out, sem_out, &diags);
    if (rc != CM_OK) {
        cm_diags_print_stderr(&diags);
    }
    assert(rc == CM_OK);
    assert(cm_diags_count(&diags) == 0u);
    assert(sem_out->scope_count >= 1u);
    assert(sem_out->symbol_count >= 1u);
    assert(sem_out->node_count == prog_out->node_count);

    cm_diags_destroy(&diags);
}

static void expect_semantic_error(const char *path,
                                  const char *text,
                                  CmDiagCode expected_code,
                                  size_t expected_line,
                                  size_t expected_col,
                                  const char *msg_substr) {
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmAstProgram prog;
    CmSemanticModel sem;

    cm_diags_init(&diags);
    assert(cm_source_from_memory(path, text, strlen(text), &src, &diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &diags) == CM_OK);
    cm_source_destroy(&src);
    assert(cm_parse(&tokens, &prog, &diags) == CM_OK);
    cm_tokens_destroy(&tokens);

    CmResult rc = cm_analyze(&prog, &sem, &diags);
    assert(rc == CM_ERR_SOURCE);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == expected_code);
    assert(diags.items[0].has_span);
    if (expected_line > 0u) {
        assert(diags.items[0].span.start.line == expected_line);
    }
    if (expected_col > 0u) {
        assert(diags.items[0].span.start.column == expected_col);
    }
    if (msg_substr != NULL) {
        assert(strstr(diags.items[0].message, msg_substr) != NULL);
    }

    /* Verify clean destruction on error. */
    assert(sem.scopes == NULL);
    assert(sem.symbols == NULL);
    assert(sem.references == NULL);
    assert(sem.node_count == 0u);
    assert(sem.expr_info == NULL);
    assert(sem.decl_symbol == NULL);
    assert(sem.ref_by_node == NULL);
    assert(sem.jump_target == NULL);

    /* Idempotent destroy calls after failure must be safe. */
    cm_semantics_destroy(&sem);
    cm_semantics_destroy(&sem);

    cm_ast_destroy(&prog);
    cm_diags_destroy(&diags);
}

static void test_function_signatures_prototypes_and_recursion(void) {
    /* Mutual recursion via prototype + prototype after definition + 6 params. */
    const char *ok_src =
        "int odd(int n);\n"
        "int six(int a, int b, int c, int d, int e, int f) {\n"
        "    return a + b + c + d + e + f;\n"
        "}\n"
        "int six(int, int, int, int, int, int);\n"
        "int even(int n) {\n"
        "    if (n == 0) return 1;\n"
        "    return odd(n - 1);\n"
        "}\n"
        "int odd(int n) {\n"
        "    if (n == 0) return 0;\n"
        "    return even(n - 1);\n"
        "}\n"
        "void noop(void) { }\n"
        "int main(void);\n"
        "int main(void) {\n"
        "    noop();\n"
        "    return even(4) + six(1, 2, 3, 4, 5, 6);\n"
        "}\n";

    CmAstProgram prog;
    CmSemanticModel sem;
    analyze_ok("mutual.cm", ok_src, strlen(ok_src), &prog, &sem);

    CmStrBuf dump1;
    CmStrBuf dump2;
    cm_sb_init(&dump1);
    cm_sb_init(&dump2);
    assert(cm_symbols_dump(&sem, &dump1) == CM_OK);
    assert(cm_symbols_dump(&sem, &dump2) == CM_OK);
    assert(strcmp(cm_sb_cstr(&dump1), cm_sb_cstr(&dump2)) == 0);
    assert(strstr(cm_sb_cstr(&dump1), "signature=int (int, int, int, int, int, int)") != NULL);
    assert(strstr(cm_sb_cstr(&dump1), "signature=void (void)") != NULL);
    cm_sb_destroy(&dump1);
    cm_sb_destroy(&dump2);

    cm_semantics_destroy(&sem);
    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);

    /* Forward call without prototype rejected. */
    expect_semantic_error(
        "fwd.cm",
        "int main(void) { return helper(); }\nint helper(void) { return 1; }\n",
        CM_DIAG_NAME_ERROR, 1u, 25u, "function 'helper' is not declared before use");

    /* > 6 parameters rejected at 7th parameter span. */
    expect_semantic_error(
        "p7.cm",
        "int f(int a, int b, int c, int d, int e, int f, int g) { return a; }\n"
        "int main(void) { return 0; }\n",
        CM_DIAG_CALL_ERROR, 1u, 49u, "at most six parameters");

    /* main wrong return type or arity. */
    expect_semantic_error(
        "main_void.cm",
        "void main(void) { return; }\n",
        CM_DIAG_TYPE_ERROR, 1u, 6u, "main must have signature int main(void)");
    expect_semantic_error(
        "main_arg.cm",
        "int main(int x) { return x; }\n",
        CM_DIAG_TYPE_ERROR, 1u, 5u, "main must have signature int main(void)");

    /* Conflicting signature (return type / arity) includes related declaration. */
    expect_semantic_error(
        "conflict_ret.cm",
        "void f(void);\nint f(void) { return 0; }\nint main(void) { return 0; }\n",
        CM_DIAG_TYPE_ERROR, 2u, 5u, "related declaration at conflict_ret.cm:1:6");
    expect_semantic_error(
        "conflict_arity.cm",
        "int f(int a);\nint f(int a, int b) { return a; }\nint main(void) { return 0; }\n",
        CM_DIAG_TYPE_ERROR, 2u, 5u, "related declaration at conflict_arity.cm:1:5");

    /* Duplicate definition includes related declaration. */
    expect_semantic_error(
        "dup_def.cm",
        "int f(void) { return 1; }\nint f(void) { return 2; }\nint main(void) { return 0; }\n",
        CM_DIAG_NAME_ERROR, 2u, 5u, "related declaration at dup_def.cm:1:5");

    /* Missing main / missing prototype definition. */
    expect_semantic_error(
        "empty.cm", "", CM_DIAG_NAME_ERROR, 1u, 1u, "missing definition of int main(void)");
    expect_semantic_error(
        "no_main.cm", "int helper(void) { return 1; }\n",
        CM_DIAG_NAME_ERROR, 1u, 1u, "missing definition of int main(void)");
    expect_semantic_error(
        "proto_main.cm", "int main(void);\n",
        CM_DIAG_NAME_ERROR, 1u, 5u, "missing definition of int main(void)");
    expect_semantic_error(
        "undef_proto.cm", "int helper(void);\nint main(void) { return 0; }\n",
        CM_DIAG_NAME_ERROR, 1u, 5u, "function 'helper' has no definition");
}

static void test_scopes_shadowing_for_and_o1_tables(void) {
    const char *src =
        "int bump(int n);\n"
        "int bump(int n) {\n"
        "    return n + 1;\n"
        "}\n"
        "int main(void) {\n"
        "    int x = 10;\n"
        "    int self = self + 1;\n"
        "    {\n"
        "        int x = 20;\n"
        "        x = bump(x);\n"
        "    }\n"
        "    for (int i = 0; i < 3; i = i + 1) {\n"
        "        int x = i;\n"
        "        (x) = x + 1;\n"
        "    }\n"
        "    return x + self;\n"
        "}\n";

    CmAstProgram prog;
    CmSemanticModel sem;
    analyze_ok("scopes.cm", src, strlen(src), &prog, &sem);

    /* Verify sequential scope IDs (0..N-1) and symbol IDs (1..M). */
    for (size_t i = 0u; i < sem.scope_count; i++) {
        assert(sem.scopes[i]->identity == (uint32_t)i);
    }
    for (size_t i = 0u; i < sem.symbol_count; i++) {
        assert(sem.symbols[i]->identity == (int32_t)(i + 1u));
    }

    /* Check O(1) decl_symbol, ref_by_node, expr_info, and cm_scope_lookup. */
    const CmAstNode *fn_main = prog.root->as.program.functions[2];
    const CmSymbol *main_sym = sem.decl_symbol[fn_main->id];
    assert(main_sym != NULL);
    assert(strcmp(main_sym->name, "main") == 0);
    assert(main_sym->kind == CM_SYM_FUNCTION);

    const CmAstNode *body = fn_main->as.function.body;
    const CmAstNode *decl_x = body->as.block.items[0];
    const CmAstNode *decl_self = body->as.block.items[1];
    const CmAstNode *inner_block = body->as.block.items[2];
    const CmAstNode *for_stmt = body->as.block.items[3];
    const CmAstNode *ret_stmt = body->as.block.items[4];

    CmSymbol *sym_outer_x = sem.decl_symbol[decl_x->id];
    CmSymbol *sym_self = sem.decl_symbol[decl_self->id];
    assert(sym_outer_x != NULL && sym_self != NULL);
    assert(sym_outer_x->identity != sym_self->identity);

    /* self initializer refers to sym_self (declared before init checked). */
    const CmAstNode *self_init_name = decl_self->as.local.init->as.binary.left;
    assert(sem.ref_by_node[self_init_name->id] != NULL);
    assert(sem.ref_by_node[self_init_name->id]->symbol == sym_self);
    assert(sem.expr_info[self_init_name->id].present);
    assert(sem.expr_info[self_init_name->id].modifiable_lvalue);
    assert(sem.expr_info[self_init_name->id].symbol == sym_self);

    /* Inner block x shadows outer x with a distinct symbol id. */
    const CmAstNode *decl_inner_x = inner_block->as.block.items[0];
    CmSymbol *sym_inner_x = sem.decl_symbol[decl_inner_x->id];
    assert(sym_inner_x != NULL && sym_inner_x != sym_outer_x);
    assert(cm_scope_lookup(sym_inner_x->scope, "x") == sym_inner_x);
    assert(cm_scope_lookup(sym_inner_x->scope, "bump") != NULL);
    assert(cm_scope_lookup(sym_inner_x->scope, "nonexistent") == NULL);
    assert(cm_scope_lookup(sym_inner_x->scope, NULL) == NULL);

    /* Group expression (x) propagates modifiable_lvalue and symbol inside for-body. */
    const CmAstNode *for_body = for_stmt->as.for_stmt.body;
    const CmAstNode *assign_stmt = for_body->as.block.items[1];
    const CmAstNode *group_target = assign_stmt->as.expr_stmt.expr->as.assign.target;
    assert(group_target->kind == CM_AST_GROUP);
    assert(sem.expr_info[group_target->id].present);
    assert(sem.expr_info[group_target->id].modifiable_lvalue);
    assert(sem.expr_info[group_target->id].symbol == sem.decl_symbol[for_body->as.block.items[0]->id]);

    /* Return x + self resolves x back to outer x. */
    const CmAstNode *ret_x = ret_stmt->as.ret.expr->as.binary.left;
    assert(sem.ref_by_node[ret_x->id]->symbol == sym_outer_x);

    /* Dump prints 'for' for the for-loop scope. */
    CmStrBuf dump;
    cm_sb_init(&dump);
    assert(cm_symbols_dump(&sem, &dump) == CM_OK);
    assert(strstr(cm_sb_cstr(&dump), " for parent=S") != NULL);
    cm_sb_destroy(&dump);

    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);

    /* for-declared variable invisible after loop. */
    expect_semantic_error(
        "for_leak.cm",
        "int main(void) {\n    for (int i = 0; i < 2; i = i + 1) {}\n    return i;\n}\n",
        CM_DIAG_NAME_ERROR, 3u, 12u, "identifier 'i' is not declared before use");

    /* Duplicate declarations in same scope. */
    expect_semantic_error(
        "dup_param.cm",
        "int f(int a, int a) { return a; }\nint main(void) { return 0; }\n",
        CM_DIAG_NAME_ERROR, 1u, 18u, "related declaration at dup_param.cm:1:11");
    expect_semantic_error(
        "dup_param_proto.cm",
        "int f(int a, int a);\nint main(void) { return 0; }\n",
        CM_DIAG_NAME_ERROR, 1u, 18u, "related declaration at dup_param_proto.cm:1:11");
    expect_semantic_error(
        "param_local_collide.cm",
        "int f(int a) { int a = 1; return a; }\nint main(void) { return 0; }\n",
        CM_DIAG_NAME_ERROR, 1u, 20u, "related declaration at param_local_collide.cm:1:11");
    expect_semantic_error(
        "dup_local.cm",
        "int main(void) { int x = 1; int x = 2; return x; }\n",
        CM_DIAG_NAME_ERROR, 1u, 33u, "related declaration at dup_local.cm:1:22");
}

static void test_expressions_void_calls_lvalues_and_long_chains(void) {
    /* Valid void calls in expression stmt, for-init, for-update, and ((x)) = 1. */
    const char *ok_src =
        "void v(void) {}\n"
        "int id(int x) { return x; }\n"
        "int main(void) {\n"
        "    int x = 1;\n"
        "    ((x)) = 2;\n"
        "    v();\n"
        "    for (v(); x < 3; v()) x = x + 1;\n"
        "    return id(x);\n"
        "}\n";
    CmAstProgram prog;
    CmSemanticModel sem;
    analyze_ok("valid_exprs.cm", ok_src, strlen(ok_src), &prog, &sem);
    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);

    /* Iterative postorder work stack handles 3,000+ chained operations without stack overflow. */
    CmStrBuf chain_sb;
    cm_sb_init(&chain_sb);
    assert(cm_sb_append(&chain_sb, "int main(void) { int a = 1; return a"));
    for (int i = 0; i < 3000; i++) {
        assert(cm_sb_append(&chain_sb, " + 1"));
    }
    assert(cm_sb_append(&chain_sb, "; }\n"));
    analyze_ok("chain3000.cm", cm_sb_cstr(&chain_sb), chain_sb.len, &prog, &sem);
    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);
    cm_sb_destroy(&chain_sb);

    /* Expression & call negative rules. */
    expect_semantic_error(
        "undef_var.cm",
        "int main(void) { return z; }\n",
        CM_DIAG_NAME_ERROR, 1u, 25u, "identifier 'z' is not declared before use");
    expect_semantic_error(
        "fn_as_var.cm",
        "int f(void) { return 1; }\nint main(void) { int x = f; return x; }\n",
        CM_DIAG_TYPE_ERROR, 2u, 26u, "function names are only valid in direct calls");
    expect_semantic_error(
        "var_as_call.cm",
        "int main(void) { int x = 1; return x(); }\n",
        CM_DIAG_CALL_ERROR, 1u, 36u, "'x' resolves to a local, not a function");
    expect_semantic_error(
        "param_as_call.cm",
        "int f(int p) { return p(); }\nint main(void) { return 0; }\n",
        CM_DIAG_CALL_ERROR, 1u, 23u, "'p' resolves to a parameter, not a function");
    expect_semantic_error(
        "arity_mismatch.cm",
        "int f(int a) { return a; }\nint main(void) { return f(1, 2); }\n",
        CM_DIAG_CALL_ERROR, 2u, 25u, "'f' expects 1 argument(s), got 2");
    expect_semantic_error(
        "void_arg.cm",
        "void v(void) {}\nint f(int a) { return a; }\nint main(void) { return f(v()); }\n",
        CM_DIAG_CALL_ERROR, 3u, 27u, "function argument requires int, found void");
    expect_semantic_error(
        "void_unary.cm",
        "void v(void) {}\nint main(void) { return -v(); }\n",
        CM_DIAG_TYPE_ERROR, 2u, 26u, "unary operand requires int, found void");
    expect_semantic_error(
        "void_bin_l.cm",
        "void v(void) {}\nint main(void) { return v() + 1; }\n",
        CM_DIAG_TYPE_ERROR, 2u, 25u, "left operand requires int, found void");
    expect_semantic_error(
        "void_bin_r.cm",
        "void v(void) {}\nint main(void) { return 1 + v(); }\n",
        CM_DIAG_TYPE_ERROR, 2u, 29u, "right operand requires int, found void");
    expect_semantic_error(
        "void_init.cm",
        "void v(void) {}\nint main(void) { int x = v(); return 0; }\n",
        CM_DIAG_TYPE_ERROR, 2u, 26u, "initializer requires int, found void");
    expect_semantic_error(
        "void_assign.cm",
        "void v(void) {}\nint main(void) { int x = 1; x = v(); return 0; }\n",
        CM_DIAG_TYPE_ERROR, 2u, 33u, "assignment value requires int, found void");
    expect_semantic_error(
        "void_cond.cm",
        "void v(void) {}\nint main(void) { if (v()) {} return 0; }\n",
        CM_DIAG_TYPE_ERROR, 2u, 22u, "condition requires int, found void");
    expect_semantic_error(
        "bad_lval_lit.cm",
        "int main(void) { (1) = 2; return 0; }\n",
        CM_DIAG_TYPE_ERROR, 1u, 18u, "assignment target must be a modifiable int identifier");
    expect_semantic_error(
        "bad_lval_call.cm",
        "int f(void) { return 1; }\nint main(void) { (f()) = 2; return 0; }\n",
        CM_DIAG_TYPE_ERROR, 2u, 18u, "assignment target must be a modifiable int identifier");
    expect_semantic_error(
        "bad_lval_assign.cm",
        "int main(void) { int a = 0; int b = 1; (a = b) = 2; return a; }\n",
        CM_DIAG_TYPE_ERROR, 1u, 40u, "assignment target must be a modifiable int identifier");
}

static void test_control_flow_and_returns(void) {
    const char *loop_src =
        "int main(void) {\n"
        "    int x = 0;\n"
        "    while (x < 5) {\n"
        "        for (int i = 0; i < 3; i = i + 1) {\n"
        "            if (i == 1) continue;\n"
        "            break;\n"
        "        }\n"
        "        if (x == 3) break;\n"
        "        x = x + 1;\n"
        "    }\n"
        "    return x;\n"
        "}\n";
    CmAstProgram prog;
    CmSemanticModel sem;
    analyze_ok("loops_ok.cm", loop_src, strlen(loop_src), &prog, &sem);

    const CmAstNode *fn_main = prog.root->as.program.functions[0];
    const CmAstNode *while_node = fn_main->as.function.body->as.block.items[1];
    const CmAstNode *for_node = while_node->as.while_stmt.body->as.block.items[0];
    const CmAstNode *if_cont = for_node->as.for_stmt.body->as.block.items[0];
    const CmAstNode *cont_node = if_cont->as.if_stmt.then_branch;
    const CmAstNode *inner_break = for_node->as.for_stmt.body->as.block.items[1];
    const CmAstNode *if_break = while_node->as.while_stmt.body->as.block.items[1];
    const CmAstNode *outer_break = if_break->as.if_stmt.then_branch;

    assert(sem.jump_target[cont_node->id] == for_node);
    assert(sem.jump_target[inner_break->id] == for_node);
    assert(sem.jump_target[outer_break->id] == while_node);

    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);

    /* Control flow & return negative tests. */
    expect_semantic_error(
        "break_out.cm",
        "int main(void) { break; return 0; }\n",
        CM_DIAG_CONTROL_FLOW_ERROR, 1u, 18u, "break is only valid inside a loop");
    expect_semantic_error(
        "cont_out.cm",
        "int main(void) { continue; return 0; }\n",
        CM_DIAG_CONTROL_FLOW_ERROR, 1u, 18u, "continue is only valid inside a loop");
    expect_semantic_error(
        "void_ret_val.cm",
        "void v(void) { return 1; }\nint main(void) { return 0; }\n",
        CM_DIAG_RETURN_ERROR, 1u, 16u, "void function requires return without an expression");
    expect_semantic_error(
        "int_ret_empty.cm",
        "int main(void) { return; }\n",
        CM_DIAG_RETURN_ERROR, 1u, 18u, "int function requires a return expression");
    expect_semantic_error(
        "int_ret_void.cm",
        "void v(void) {}\nint main(void) { return v(); }\n",
        CM_DIAG_RETURN_ERROR, 2u, 25u, "return value requires int, found void");
    expect_semantic_error(
        "missing_final_ret.cm",
        "int main(void) { if (1) return 0; }\n",
        CM_DIAG_RETURN_ERROR, 1u, 18u, "explicit final top-level return expression");
    expect_semantic_error(
        "empty_int_fn.cm",
        "int main(void) {}\n",
        CM_DIAG_RETURN_ERROR, 1u, 16u, "explicit final top-level return expression");
}

static void test_frontend_integration_gate_32k_boundary(void) {
    /*
     * Combined Frontend Integration Gate through cm_lex -> cm_parse -> cm_analyze:
     *   - >= 32 KiB source
     *   - >= 4000 tokens
     *   - 16 nested blocks
     *   - 16 nested expressions
     *   - 32 functions
     *   - 6 parameters
     *   - 64 locals
     *   - >= 2048-column line
     */
    CmStrBuf sb;
    cm_sb_init(&sb);

    /* 30 helper function definitions (plus six_fn + main = 32 functions). */
    for (int f = 0; f < 30; f++) {
        assert(cm_sb_appendf(&sb, "int helper_%d(int x) { return x + %d; }\n", f, f));
    }

    /* Function 31: 6 parameters + 16 nested expressions. */
    assert(cm_sb_append(&sb,
                        "int six_fn(int p0, int p1, int p2, int p3, int p4, int p5) {\n"
                        "    return (((((((((((((((p0 + p1))))))))))))))) + p2 + p3 + p4 + p5;\n"
                        "}\n"));

    /* Function 32: main with 64 locals, 16 nested blocks, and a >= 2048-column line. */
    assert(cm_sb_append(&sb, "int main(void) {\n"));
    for (int l = 0; l < 64; l++) {
        assert(cm_sb_appendf(&sb, "    int local_%d = %d;\n", l, l));
    }

    /* 16 nested blocks. */
    for (int b = 0; b < 16; b++) {
        assert(cm_sb_append(&sb, "    { int blk = 1; "));
    }
    assert(cm_sb_append(&sb, "blk = blk + 1;"));
    for (int b = 0; b < 16; b++) {
        assert(cm_sb_append(&sb, " }\n"));
    }

    /* Single line >= 2048 columns with valid expressions. */
    assert(cm_sb_append(&sb, "    int wide = local_0"));
    size_t col_start = sb.len;
    while (sb.len - col_start < 2100u) {
        assert(cm_sb_append(&sb, " + 1"));
    }
    assert(cm_sb_append(&sb, ";\n"));

    assert(cm_sb_append(&sb, "    int acc = six_fn(1, 2, 3, 4, 5, 6) + wide + local_63;\n"));

    /* Pad with valid statements/calls until >= 32 KiB and >= 4000 tokens. */
    int iter = 0;
    while (sb.len < 33000u) {
        assert(cm_sb_appendf(&sb, "    acc = helper_%d(acc) + 0;\n", iter % 30));
        iter++;
    }
    assert(cm_sb_append(&sb, "    return acc;\n}\n"));

    assert(sb.len >= 32768u);

    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmAstProgram prog;
    CmSemanticModel sem;

    cm_diags_init(&diags);
    assert(cm_source_from_memory("gate_32k.cm", cm_sb_cstr(&sb), sb.len, &src, &diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &diags) == CM_OK);
    assert(tokens.count >= 4000u);
    cm_source_destroy(&src);

    assert(cm_parse(&tokens, &prog, &diags) == CM_OK);
    cm_tokens_destroy(&tokens);

    assert(cm_analyze(&prog, &sem, &diags) == CM_OK);
    assert(cm_diags_count(&diags) == 0u);
    assert(prog.root->as.program.function_count == 32u);
    size_t fn_sym_count = 0u;
    for (size_t i = 0u; i < sem.symbol_count; i++) {
        if (sem.symbols[i]->kind == CM_SYM_FUNCTION) {
            fn_sym_count++;
        }
    }
    assert(fn_sym_count == 32u);

    CmStrBuf dump;
    cm_sb_init(&dump);
    assert(cm_symbols_dump(&sem, &dump) == CM_OK);
    assert(dump.len > 0u);

    cm_sb_destroy(&dump);
    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&sb);
}

static void test_null_and_invalid_guards(void) {
    CmDiagList diags;
    CmSemanticModel sem;
    CmStrBuf sb;
    CmAstProgram bad_prog;

    cm_diags_init(&diags);
    cm_sb_init(&sb);
    memset(&bad_prog, 0, sizeof(bad_prog));

    assert(cm_analyze(NULL, NULL, &diags) == CM_ERR_INTERNAL);
    assert(cm_analyze(NULL, &sem, &diags) == CM_ERR_INTERNAL);
    assert(cm_diags_count(&diags) == 1u);
    assert(sem.scopes == NULL);

    assert(cm_analyze(&bad_prog, &sem, &diags) == CM_ERR_INTERNAL);
    assert(cm_symbols_dump(NULL, &sb) == CM_ERR_INTERNAL);
    assert(cm_symbols_dump(&sem, NULL) == CM_ERR_INTERNAL);
    cm_semantics_destroy(NULL);
    cm_semantics_destroy(&sem);

    cm_sb_destroy(&sb);
    cm_diags_destroy(&diags);
}

static int run_dump_cli(const char *path) {
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmAstProgram prog;
    CmSemanticModel sem;
    CmStrBuf out;

    cm_diags_init(&diags);
    cm_sb_init(&out);

    if (cm_source_load_file(path, &src, &diags) != CM_OK) {
        cm_diags_print_stderr(&diags);
        cm_diags_destroy(&diags);
        cm_sb_destroy(&out);
        return 1;
    }
    if (cm_lex(&src, &tokens, &diags) != CM_OK) {
        cm_diags_print_stderr(&diags);
        cm_source_destroy(&src);
        cm_diags_destroy(&diags);
        cm_sb_destroy(&out);
        return 1;
    }
    cm_source_destroy(&src);

    if (cm_parse(&tokens, &prog, &diags) != CM_OK) {
        cm_diags_print_stderr(&diags);
        cm_tokens_destroy(&tokens);
        cm_diags_destroy(&diags);
        cm_sb_destroy(&out);
        return 1;
    }
    cm_tokens_destroy(&tokens);

    if (cm_analyze(&prog, &sem, &diags) != CM_OK) {
        cm_diags_print_stderr(&diags);
        cm_ast_destroy(&prog);
        cm_diags_destroy(&diags);
        cm_sb_destroy(&out);
        return 1;
    }

    if (cm_symbols_dump(&sem, &out) != CM_OK) {
        cm_semantics_destroy(&sem);
        cm_ast_destroy(&prog);
        cm_diags_destroy(&diags);
        cm_sb_destroy(&out);
        return 1;
    }

    fwrite(cm_sb_cstr(&out), 1u, out.len, stdout);
    cm_semantics_destroy(&sem);
    cm_ast_destroy(&prog);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&out);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "--dump") == 0) {
        return run_dump_cli(argv[2]);
    }
    (void)argv;

    test_function_signatures_prototypes_and_recursion();
    test_scopes_shadowing_for_and_o1_tables();
    test_expressions_void_calls_lvalues_and_long_chains();
    test_control_flow_and_returns();
    test_frontend_integration_gate_32k_boundary();
    test_null_and_invalid_guards();
    printf("semantics tests: ALL PASSED\n");
    return 0;
}
