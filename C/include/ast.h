#ifndef CMINOR_AST_H
#define CMINOR_AST_H

#include "arena.h"
#include "common.h"
#include "diagnostics.h"

typedef enum CmAstKind {
    CM_AST_PROGRAM = 0,
    CM_AST_FUNCTION,
    CM_AST_PARAM,
    CM_AST_LOCAL,
    CM_AST_BLOCK,
    CM_AST_EXPR_STMT,
    CM_AST_IF,
    CM_AST_WHILE,
    CM_AST_FOR,
    CM_AST_JUMP,
    CM_AST_RETURN,
    CM_AST_INT_LIT,
    CM_AST_NAME,
    CM_AST_GROUP,
    CM_AST_CALL,
    CM_AST_UNARY,
    CM_AST_BINARY,
    CM_AST_ASSIGN
} CmAstKind;

typedef enum CmCategory {
    CM_CAT_INT = 0,
    CM_CAT_VOID
} CmCategory;

typedef enum CmJumpKind {
    CM_JUMP_BREAK = 0,
    CM_JUMP_CONTINUE
} CmJumpKind;

typedef enum CmAstUnaryOp {
    CM_AST_UNOP_PLUS = 0,
    CM_AST_UNOP_MINUS,
    CM_AST_UNOP_NOT
} CmAstUnaryOp;

typedef enum CmAstBinaryOp {
    CM_AST_BINOP_ADD = 0,
    CM_AST_BINOP_SUB,
    CM_AST_BINOP_MUL,
    CM_AST_BINOP_DIV,
    CM_AST_BINOP_MOD,
    CM_AST_BINOP_LT,
    CM_AST_BINOP_LE,
    CM_AST_BINOP_GT,
    CM_AST_BINOP_GE,
    CM_AST_BINOP_EQ,
    CM_AST_BINOP_NE,
    CM_AST_BINOP_AND,
    CM_AST_BINOP_OR
} CmAstBinaryOp;

typedef struct CmAstNode CmAstNode;

struct CmAstNode {
    uint32_t id;
    CmAstKind kind;
    CmSpan span;
    union {
        struct {
            CmAstNode **functions;
            size_t function_count;
        } program;
        struct {
            CmCategory return_type;
            CmAstNode *name;
            CmAstNode **params;
            size_t param_count;
            CmAstNode *body;
        } function;
        struct {
            CmAstNode *name;
        } param;
        struct {
            CmAstNode *name;
            CmAstNode *init;
        } local;
        struct {
            CmAstNode **items;
            size_t item_count;
        } block;
        struct {
            CmAstNode *expr;
        } expr_stmt;
        struct {
            CmAstNode *cond;
            CmAstNode *then_branch;
            CmAstNode *else_branch;
        } if_stmt;
        struct {
            CmAstNode *cond;
            CmAstNode *body;
        } while_stmt;
        struct {
            CmAstNode *init;
            CmAstNode *cond;
            CmAstNode *update;
            CmAstNode *body;
        } for_stmt;
        struct {
            CmJumpKind kind;
        } jump;
        struct {
            CmAstNode *expr;
        } ret;
        struct {
            int32_t value;
        } int_lit;
        struct {
            const char *spelling;
            size_t spelling_len;
        } name;
        struct {
            CmAstNode *expr;
        } group;
        struct {
            CmAstNode *callee;
            CmAstNode **args;
            size_t arg_count;
        } call;
        struct {
            CmAstUnaryOp op;
            CmAstNode *operand;
        } unary;
        struct {
            CmAstBinaryOp op;
            CmAstNode *left;
            CmAstNode *right;
        } binary;
        struct {
            CmAstNode *target;
            CmAstNode *value;
        } assign;
    } as;
};

typedef struct CmAstProgram {
    CmArena arena;
    CmAstNode *root;
    uint32_t node_count;
} CmAstProgram;

#endif /* CMINOR_AST_H */
