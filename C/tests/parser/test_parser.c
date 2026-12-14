#include "ast.h"
#include "common.h"
#include "diagnostics.h"
#include "lexer.h"
#include "parser.h"
#include "source.h"
#include "strbuf.h"
#include "tokens.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void parse_ok(const char *path, const char *text, size_t len, CmAstProgram *out) {
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;

    cm_diags_init(&diags);
    assert(cm_source_from_memory(path, text, len, &src, &diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &diags) == CM_OK);
    cm_source_destroy(&src);

    CmResult rc = cm_parse(&tokens, out, &diags);
    assert(rc == CM_OK);
    assert(cm_diags_count(&diags) == 0u);
    assert(out->root != NULL);
    assert(out->node_count > 0u);

    /* Destroy tokens immediately to verify AST owns its path and name strings. */
    cm_tokens_destroy(&tokens);
    cm_diags_destroy(&diags);
}

static void verify_node_ids(const CmAstProgram *prog) {
    assert(prog != NULL);
    assert(prog->root != NULL);
    assert(prog->node_count > 0u);

    uint8_t *seen = calloc(prog->node_count, sizeof(uint8_t));
    assert(seen != NULL);

    size_t cap = 64u;
    size_t sp = 0u;
    const CmAstNode **stack = malloc(cap * sizeof(const CmAstNode *));
    assert(stack != NULL);
    stack[sp++] = prog->root;

    size_t visited = 0u;
    while (sp > 0u) {
        const CmAstNode *n = stack[--sp];
        assert(n != NULL);
        assert(n->id < prog->node_count);
        assert(seen[n->id] == 0u);
        seen[n->id] = 1u;
        visited++;

        const CmAstNode *fixed[4];
        size_t fixed_count = 0u;
        CmAstNode *const *list = NULL;
        size_t list_count = 0u;

        switch (n->kind) {
        case CM_AST_PROGRAM:
            list = n->as.program.functions;
            list_count = n->as.program.function_count;
            break;
        case CM_AST_FUNCTION:
            fixed[fixed_count++] = n->as.function.name;
            if (n->as.function.body) {
                fixed[fixed_count++] = n->as.function.body;
            }
            list = n->as.function.params;
            list_count = n->as.function.param_count;
            break;
        case CM_AST_PARAM:
            if (n->as.param.name) {
                fixed[fixed_count++] = n->as.param.name;
            }
            break;
        case CM_AST_LOCAL:
            fixed[fixed_count++] = n->as.local.name;
            if (n->as.local.init) {
                fixed[fixed_count++] = n->as.local.init;
            }
            break;
        case CM_AST_BLOCK:
            list = n->as.block.items;
            list_count = n->as.block.item_count;
            break;
        case CM_AST_EXPR_STMT:
            if (n->as.expr_stmt.expr) {
                fixed[fixed_count++] = n->as.expr_stmt.expr;
            }
            break;
        case CM_AST_IF:
            fixed[fixed_count++] = n->as.if_stmt.cond;
            fixed[fixed_count++] = n->as.if_stmt.then_branch;
            if (n->as.if_stmt.else_branch) {
                fixed[fixed_count++] = n->as.if_stmt.else_branch;
            }
            break;
        case CM_AST_WHILE:
            fixed[fixed_count++] = n->as.while_stmt.cond;
            fixed[fixed_count++] = n->as.while_stmt.body;
            break;
        case CM_AST_FOR:
            if (n->as.for_stmt.init) {
                fixed[fixed_count++] = n->as.for_stmt.init;
            }
            if (n->as.for_stmt.cond) {
                fixed[fixed_count++] = n->as.for_stmt.cond;
            }
            if (n->as.for_stmt.update) {
                fixed[fixed_count++] = n->as.for_stmt.update;
            }
            fixed[fixed_count++] = n->as.for_stmt.body;
            break;
        case CM_AST_JUMP:
        case CM_AST_INT_LIT:
        case CM_AST_NAME:
            break;
        case CM_AST_RETURN:
            if (n->as.ret.expr) {
                fixed[fixed_count++] = n->as.ret.expr;
            }
            break;
        case CM_AST_GROUP:
            fixed[fixed_count++] = n->as.group.expr;
            break;
        case CM_AST_CALL:
            fixed[fixed_count++] = n->as.call.callee;
            list = n->as.call.args;
            list_count = n->as.call.arg_count;
            break;
        case CM_AST_UNARY:
            fixed[fixed_count++] = n->as.unary.operand;
            break;
        case CM_AST_BINARY:
            fixed[fixed_count++] = n->as.binary.left;
            fixed[fixed_count++] = n->as.binary.right;
            break;
        case CM_AST_ASSIGN:
            fixed[fixed_count++] = n->as.assign.target;
            fixed[fixed_count++] = n->as.assign.value;
            break;
        }

        size_t need = sp + fixed_count + list_count;
        if (need > cap) {
            while (cap < need) {
                cap *= 2u;
            }
            const CmAstNode **next = realloc(stack, cap * sizeof(const CmAstNode *));
            assert(next != NULL);
            stack = next;
        }
        for (size_t i = 0u; i < fixed_count; i++) {
            stack[sp++] = fixed[i];
        }
        for (size_t i = 0u; i < list_count; i++) {
            stack[sp++] = list[i];
        }
    }

    assert(visited == prog->node_count);
    for (uint32_t i = 0u; i < prog->node_count; i++) {
        assert(seen[i] == 1u);
    }
    free(stack);
    free(seen);
}

static void expect_parse_error(const char *path,
                               const char *text,
                               CmResult expected_rc,
                               CmDiagCode expected_code,
                               size_t expected_line,
                               size_t expected_col) {
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmAstProgram prog;

    /* Pre-fill with non-zero pattern to prove cm_parse initializes & cleans up. */
    memset(&prog, 0xA5, sizeof(prog));

    cm_diags_init(&diags);
    assert(cm_source_from_memory(path, text, strlen(text), &src, &diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &diags) == CM_OK);
    cm_source_destroy(&src);

    CmResult rc = cm_parse(&tokens, &prog, &diags);
    assert(rc == expected_rc);
    assert(prog.root == NULL);
    assert(prog.node_count == 0u);
    assert(prog.arena.head == NULL);
    assert(cm_diags_count(&diags) >= 1u);
    assert(diags.items[0].code == expected_code);
    assert(diags.items[0].has_span);
    assert(strcmp(diags.items[0].span.path, path) == 0);
    assert(diags.items[0].span.start.line == expected_line);
    assert(diags.items[0].span.start.column == expected_col);

    cm_ast_destroy(&prog); /* idempotent on cleaned-up AST */
    cm_tokens_destroy(&tokens);
    cm_diags_destroy(&diags);
}

static void test_empty_and_functions_blocks_calls(void) {
    CmAstProgram empty_prog;
    parse_ok("empty.cm", "", 0u, &empty_prog);
    verify_node_ids(&empty_prog);
    assert(empty_prog.root->kind == CM_AST_PROGRAM);
    assert(empty_prog.root->as.program.function_count == 0u);
    CmStrBuf sb;
    cm_sb_init(&sb);
    assert(cm_ast_dump(&empty_prog, &sb) == CM_OK);
    assert(strcmp(cm_sb_cstr(&sb), "Program @empty.cm:1:1-1:1\n  functions ()\n") == 0);
    cm_sb_destroy(&sb);
    cm_ast_destroy(&empty_prog);

    const char *src =
        "void f(int, int named);\n"
        "void f(int a, int b) { { int x; int y = 1; } return; }\n"
        "void noop(void) {}\n"
        "int main(void) { ; noop(); f(0, 1); return 0; }\n";
    CmAstProgram prog;
    parse_ok("example.cm", src, strlen(src), &prog);
    verify_node_ids(&prog);
    assert(prog.root->as.program.function_count == 4u);

    const CmAstNode *proto = prog.root->as.program.functions[0];
    assert(proto->as.function.return_type == CM_CAT_VOID);
    assert(strcmp(proto->as.function.name->as.name.spelling, "f") == 0);
    assert(proto->as.function.param_count == 2u);
    assert(proto->as.function.params[0]->as.param.name == NULL);
    assert(strcmp(proto->as.function.params[1]->as.param.name->as.name.spelling, "named") == 0);
    assert(proto->as.function.body == NULL);

    const CmAstNode *def = prog.root->as.program.functions[1];
    assert(def->as.function.param_count == 2u);
    assert(strcmp(def->as.function.params[0]->as.param.name->as.name.spelling, "a") == 0);
    assert(strcmp(def->as.function.params[1]->as.param.name->as.name.spelling, "b") == 0);
    assert(def->as.function.body->as.block.item_count == 2u);
    const CmAstNode *inner = def->as.function.body->as.block.items[0];
    assert(inner->kind == CM_AST_BLOCK);
    assert(inner->as.block.items[0]->kind == CM_AST_LOCAL);
    assert(inner->as.block.items[0]->as.local.init == NULL);
    assert(inner->as.block.items[1]->as.local.init->as.int_lit.value == 1);
    const CmAstNode *ret_void = def->as.function.body->as.block.items[1];
    assert(ret_void->kind == CM_AST_RETURN);
    assert(ret_void->as.ret.expr == NULL);

    const CmAstNode *noop = prog.root->as.program.functions[2];
    assert(noop->as.function.param_count == 0u);
    assert(noop->as.function.body->as.block.item_count == 0u);

    const CmAstNode *main_fn = prog.root->as.program.functions[3];
    assert(main_fn->as.function.return_type == CM_CAT_INT);
    assert(main_fn->as.function.body->as.block.item_count == 4u);
    assert(main_fn->as.function.body->as.block.items[0]->as.expr_stmt.expr == NULL);
    const CmAstNode *c0 = main_fn->as.function.body->as.block.items[1]->as.expr_stmt.expr;
    assert(c0->kind == CM_AST_CALL);
    assert(c0->as.call.arg_count == 0u);
    const CmAstNode *c2 = main_fn->as.function.body->as.block.items[2]->as.expr_stmt.expr;
    assert(c2->kind == CM_AST_CALL);
    assert(c2->as.call.arg_count == 2u);
    assert(c2->as.call.args[0]->as.int_lit.value == 0);
    assert(c2->as.call.args[1]->as.int_lit.value == 1);
    assert(main_fn->as.function.body->as.block.items[3]->as.ret.expr->as.int_lit.value == 0);

    cm_ast_destroy(&prog);
    cm_ast_destroy(&prog); /* idempotent */
}

static void test_precedence_and_associativity(void) {
    const char *src = "int main(void){return (a) = b = 1 || 2 && 3 == 4 < 5 + 6 * !-+7;}";
    CmAstProgram prog;
    parse_ok("prec.cm", src, strlen(src), &prog);
    verify_node_ids(&prog);

    const CmAstNode *outer = prog.root->as.program.functions[0]->as.function.body->as.block.items[0]->as.ret.expr;
    assert(outer->kind == CM_AST_ASSIGN);
    assert(outer->as.assign.target->kind == CM_AST_GROUP);
    const CmAstNode *inner_assign = outer->as.assign.value;
    assert(inner_assign->kind == CM_AST_ASSIGN);
    assert(strcmp(inner_assign->as.assign.target->as.name.spelling, "b") == 0);

    const CmAstBinaryOp expected_bin[] = {
        CM_AST_BINOP_OR, CM_AST_BINOP_AND, CM_AST_BINOP_EQ,
        CM_AST_BINOP_LT, CM_AST_BINOP_ADD, CM_AST_BINOP_MUL
    };
    const CmAstNode *node = inner_assign->as.assign.value;
    for (size_t i = 0u; i < sizeof(expected_bin) / sizeof(expected_bin[0]); i++) {
        assert(node->kind == CM_AST_BINARY);
        assert(node->as.binary.op == expected_bin[i]);
        node = node->as.binary.right;
    }

    const CmAstUnaryOp expected_un[] = {
        CM_AST_UNOP_NOT, CM_AST_UNOP_MINUS, CM_AST_UNOP_PLUS
    };
    for (size_t i = 0u; i < sizeof(expected_un) / sizeof(expected_un[0]); i++) {
        assert(node->kind == CM_AST_UNARY);
        assert(node->as.unary.op == expected_un[i]);
        node = node->as.unary.operand;
    }
    assert(node->kind == CM_AST_INT_LIT);
    assert(node->as.int_lit.value == 7);
    cm_ast_destroy(&prog);

    static const struct {
        const char *op_str;
        CmAstBinaryOp op_kind;
    } left_ops[] = {
        {"+", CM_AST_BINOP_ADD},
        {"-", CM_AST_BINOP_SUB},
        {"*", CM_AST_BINOP_MUL},
        {"/", CM_AST_BINOP_DIV},
        {"%", CM_AST_BINOP_MOD},
        {"<", CM_AST_BINOP_LT},
        {"<=", CM_AST_BINOP_LE},
        {">", CM_AST_BINOP_GT},
        {">=", CM_AST_BINOP_GE},
        {"==", CM_AST_BINOP_EQ},
        {"!=", CM_AST_BINOP_NE},
        {"&&", CM_AST_BINOP_AND},
        {"||", CM_AST_BINOP_OR}
    };
    for (size_t i = 0u; i < sizeof(left_ops) / sizeof(left_ops[0]); i++) {
        char buf[128];
        snprintf(buf, sizeof(buf), "int main(void){return a %s b %s c;}",
                 left_ops[i].op_str, left_ops[i].op_str);
        CmAstProgram p;
        parse_ok("assoc.cm", buf, strlen(buf), &p);
        verify_node_ids(&p);
        const CmAstNode *e = p.root->as.program.functions[0]->as.function.body->as.block.items[0]->as.ret.expr;
        assert(e->kind == CM_AST_BINARY);
        assert(e->as.binary.op == left_ops[i].op_kind);
        assert(e->as.binary.left->kind == CM_AST_BINARY);
        assert(e->as.binary.left->as.binary.op == left_ops[i].op_kind);
        assert(strcmp(e->as.binary.right->as.name.spelling, "c") == 0);
        cm_ast_destroy(&p);
    }
}

static void test_dangling_else_while_and_all_for_combinations(void) {
    const char *dangling = "int main(void){while(1) if(a) if(b) break; else continue; return 0;}";
    CmAstProgram prog;
    parse_ok("ctrl.cm", dangling, strlen(dangling), &prog);
    verify_node_ids(&prog);
    const CmAstNode *loop = prog.root->as.program.functions[0]->as.function.body->as.block.items[0];
    assert(loop->kind == CM_AST_WHILE);
    const CmAstNode *outer_if = loop->as.while_stmt.body;
    assert(outer_if->kind == CM_AST_IF);
    assert(outer_if->as.if_stmt.else_branch == NULL);
    const CmAstNode *inner_if = outer_if->as.if_stmt.then_branch;
    assert(inner_if->kind == CM_AST_IF);
    assert(inner_if->as.if_stmt.then_branch->as.jump.kind == CM_JUMP_BREAK);
    assert(inner_if->as.if_stmt.else_branch->as.jump.kind == CM_JUMP_CONTINUE);
    cm_ast_destroy(&prog);

    static const char *const inits[] = {"", "i=0", "int i=0"};
    static const char *const conds[] = {"", "i<3"};
    static const char *const updates[] = {"", "i=i+1"};
    for (size_t ii = 0u; ii < 3u; ii++) {
        for (size_t ci = 0u; ci < 2u; ci++) {
            for (size_t ui = 0u; ui < 2u; ui++) {
                char buf[128];
                snprintf(buf, sizeof(buf),
                         "int main(void){for(%s;%s;%s) ; return 0;}",
                         inits[ii], conds[ci], updates[ui]);
                CmAstProgram fp;
                parse_ok("for.cm", buf, strlen(buf), &fp);
                verify_node_ids(&fp);
                const CmAstNode *fnode = fp.root->as.program.functions[0]->as.function.body->as.block.items[0];
                assert(fnode->kind == CM_AST_FOR);
                assert((fnode->as.for_stmt.init != NULL) == (ii != 0u));
                if (ii == 2u) {
                    assert(fnode->as.for_stmt.init->kind == CM_AST_LOCAL);
                } else if (ii == 1u) {
                    assert(fnode->as.for_stmt.init->kind == CM_AST_ASSIGN);
                }
                assert((fnode->as.for_stmt.cond != NULL) == (ci != 0u));
                assert((fnode->as.for_stmt.update != NULL) == (ui != 0u));
                assert(fnode->as.for_stmt.body->kind == CM_AST_EXPR_STMT);
                assert(fnode->as.for_stmt.body->as.expr_stmt.expr == NULL);
                cm_ast_destroy(&fp);
            }
        }
    }
}

static void test_syntax_and_unsupported_errors(void) {
    static const struct {
        const char *src;
        CmDiagCode code;
        size_t col;
    } cases[] = {
        {"int f(){}", CM_DIAG_SYNTAX_ERROR, 7u},
        {"int f(int){}", CM_DIAG_SYNTAX_ERROR, 7u},
        {"int f(int a, int){}", CM_DIAG_SYNTAX_ERROR, 14u},
        {"int f(void){ if(1) int x; }", CM_DIAG_SYNTAX_ERROR, 20u},
        {"int f(void){return f(1,);}", CM_DIAG_SYNTAX_ERROR, 24u},
        {"int f(void){return", CM_DIAG_SYNTAX_ERROR, 19u},
        {"123;", CM_DIAG_SYNTAX_ERROR, 1u},
        {"int x;", CM_DIAG_UNSUPPORTED_FEATURE, 5u},
        {"int x = 1;", CM_DIAG_UNSUPPORTED_FEATURE, 5u},
        {"int x, y;", CM_DIAG_UNSUPPORTED_FEATURE, 5u},
        {"int *f(void);", CM_DIAG_UNSUPPORTED_FEATURE, 5u},
        {"void f(int *p);", CM_DIAG_UNSUPPORTED_FEATURE, 12u},
        {"int f(void){int *p;}", CM_DIAG_UNSUPPORTED_FEATURE, 17u},
        {"int f(void){int a, b;}", CM_DIAG_UNSUPPORTED_FEATURE, 18u},
        {"int f(void){for(int i=0, j=1;;);}", CM_DIAG_UNSUPPORTED_FEATURE, 24u},
        {"int f(void){return *p;}", CM_DIAG_UNSUPPORTED_FEATURE, 20u},
        {"int f(void){return (int)1;}", CM_DIAG_UNSUPPORTED_FEATURE, 21u},
        {"int f(void){return (void)1;}", CM_DIAG_UNSUPPORTED_FEATURE, 21u},
        {"int f(void){(f)();}", CM_DIAG_SYNTAX_ERROR, 16u},
        {"int f(void){(1,2);}", CM_DIAG_SYNTAX_ERROR, 15u}
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); i++) {
        expect_parse_error("err.cm", cases[i].src, CM_ERR_SOURCE, cases[i].code, 1u, cases[i].col);
    }
}

static void test_recovery_bounded_and_brace_aware(void) {
    CmStrBuf sb;
    cm_sb_init(&sb);
    for (size_t i = 0u; i < 20u; i++) {
        assert(cm_sb_appendf(&sb, "int f%zu(void) { return +; }\n", i));
    }
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmAstProgram prog;
    cm_diags_init(&diags);
    assert(cm_source_from_memory("rec.cm", cm_sb_cstr(&sb), sb.len, &src, &diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &diags) == CM_OK);
    cm_source_destroy(&src);

    assert(cm_parse(&tokens, &prog, &diags) == CM_ERR_SOURCE);
    assert(prog.root == NULL);
    assert(prog.node_count == 0u);
    assert(cm_diags_count(&diags) == 8u);
    for (size_t i = 0u; i < 8u; i++) {
        assert(diags.items[i].code == CM_DIAG_SYNTAX_ERROR);
        assert(diags.items[i].span.start.line == i + 1u);
    }
    cm_ast_destroy(&prog);
    cm_tokens_destroy(&tokens);
    cm_diags_destroy(&diags);
    cm_sb_destroy(&sb);

    /* Brace-aware recovery skips inner braces before resuming at next file-level header. */
    const char *nested_err =
        "int f0(void) { { return +; } { int x = 1; } }\n"
        "int f1(void) { return *; }\n";
    cm_diags_init(&diags);
    assert(cm_source_from_memory("rec2.cm", nested_err, strlen(nested_err), &src, &diags) == CM_OK);
    assert(cm_lex(&src, &tokens, &diags) == CM_OK);
    cm_source_destroy(&src);
    assert(cm_parse(&tokens, &prog, &diags) == CM_ERR_SOURCE);
    assert(prog.root == NULL);
    assert(cm_diags_count(&diags) == 2u);
    assert(diags.items[0].code == CM_DIAG_SYNTAX_ERROR);
    assert(diags.items[0].span.start.line == 1u);
    assert(diags.items[1].code == CM_DIAG_UNSUPPORTED_FEATURE);
    assert(diags.items[1].span.start.line == 2u);
    cm_ast_destroy(&prog);
    cm_tokens_destroy(&tokens);
    cm_diags_destroy(&diags);
}

static void test_nesting_limits_and_iterative_dump(void) {
    /* 16-level block + 16-level group nesting passes cleanly. */
    CmStrBuf sb;
    cm_sb_init(&sb);
    assert(cm_sb_append(&sb, "int main(void){"));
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
    assert(cm_sb_append(&sb, "return 0;}"));
    CmAstProgram prog16;
    parse_ok("nest16.cm", cm_sb_cstr(&sb), sb.len, &prog16);
    verify_node_ids(&prog16);
    cm_ast_destroy(&prog16);
    cm_sb_destroy(&sb);

    /* >128 nesting triggers controlled LIMIT_ERROR at exact column 150. */
    cm_sb_init(&sb);
    assert(cm_sb_append(&sb, "int main(void){return "));
    for (int i = 0; i < 300; i++) {
        assert(cm_sb_append_char(&sb, '('));
    }
    assert(cm_sb_append_char(&sb, '1'));
    for (int i = 0; i < 300; i++) {
        assert(cm_sb_append_char(&sb, ')'));
    }
    assert(cm_sb_append(&sb, ";}"));
    expect_parse_error("deep.cm", cm_sb_cstr(&sb), CM_ERR_LIMIT, CM_DIAG_LIMIT_ERROR, 1u, 150u);
    cm_sb_destroy(&sb);

    /* Left-associative chain of 2200 additions parses at depth 2 and dumps iteratively. */
    cm_sb_init(&sb);
    assert(cm_sb_append(&sb, "int main(void){return 0"));
    for (int i = 0; i < 2199; i++) {
        assert(cm_sb_append(&sb, "+0"));
    }
    assert(cm_sb_append(&sb, ";}"));
    CmAstProgram chain;
    parse_ok("chain.cm", cm_sb_cstr(&sb), sb.len, &chain);
    verify_node_ids(&chain);
    CmStrBuf dump;
    cm_sb_init(&dump);
    assert(cm_ast_dump(&chain, &dump) == CM_OK);
    assert(strstr(cm_sb_cstr(&dump), "[depth 25] ") != NULL);
    assert(strstr(cm_sb_cstr(&dump), "[depth 2200] ") != NULL);
    cm_sb_destroy(&dump);
    cm_ast_destroy(&chain);
    cm_sb_destroy(&sb);
}

static void test_spans_crlf_and_null_guards(void) {
    const char *src = "int main(void){\r\nreturn (1+2)*3;\r\n}";
    CmAstProgram prog;
    parse_ok("crlf.cm", src, strlen(src), &prog);
    verify_node_ids(&prog);

    const CmAstNode *ret = prog.root->as.program.functions[0]->as.function.body->as.block.items[0];
    const CmAstNode *product = ret->as.ret.expr;
    const CmAstNode *group = product->as.binary.left;
    assert(group->kind == CM_AST_GROUP);
    assert(group->span.start.line == 2u);
    assert(group->span.start.column == 8u);
    assert(group->span.end.line == 2u);
    assert(group->span.end.column == 13u);
    assert(prog.root->span.end.offset == strlen(src));

    CmStrBuf d1;
    CmStrBuf d2;
    cm_sb_init(&d1);
    cm_sb_init(&d2);
    assert(cm_ast_dump(&prog, &d1) == CM_OK);
    assert(cm_ast_dump(&prog, &d2) == CM_OK);
    assert(strcmp(cm_sb_cstr(&d1), cm_sb_cstr(&d2)) == 0);
    assert(strstr(cm_sb_cstr(&d1), "left Group @crlf.cm:2:8-2:13") != NULL);
    cm_sb_destroy(&d1);
    cm_sb_destroy(&d2);
    cm_ast_destroy(&prog);

    /* Null/invalid API argument guards. */
    CmDiagList diags;
    CmAstProgram bad;
    cm_diags_init(&diags);
    assert(cm_parse(NULL, &bad, &diags) == CM_ERR_INTERNAL);
    assert(bad.root == NULL);
    assert(cm_diags_count(&diags) == 1u);
    assert(cm_parse(NULL, NULL, &diags) == CM_ERR_INTERNAL);
    assert(cm_ast_dump(NULL, &d1) == CM_ERR_INTERNAL);
    cm_ast_destroy(NULL);
    cm_diags_destroy(&diags);
}

int main(void) {
    test_empty_and_functions_blocks_calls();
    test_precedence_and_associativity();
    test_dangling_else_while_and_all_for_combinations();
    test_syntax_and_unsupported_errors();
    test_recovery_bounded_and_brace_aware();
    test_nesting_limits_and_iterative_dump();
    test_spans_crlf_and_null_guards();
    printf("parser tests: ALL PASSED\n");
    return 0;
}
