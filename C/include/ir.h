#ifndef CMINOR_IR_H
#define CMINOR_IR_H

#include "arena.h"
#include "ast.h"
#include "common.h"
#include "strbuf.h"

typedef enum CmIrOperandKind {
    CM_IR_OP_CONSTANT = 0,
    CM_IR_OP_TEMP
} CmIrOperandKind;

typedef struct CmIrOperand {
    CmIrOperandKind kind;
    union {
        int32_t constant;
        uint32_t temp_id;
    } as;
} CmIrOperand;

typedef enum CmIrSlotKind {
    CM_IR_SLOT_PARAM = 0,
    CM_IR_SLOT_LOCAL,
    CM_IR_SLOT_MERGE
} CmIrSlotKind;

typedef struct CmIrSlot {
    int32_t identity; /* > 0 for param/local symbol id; < 0 for merge slot id */
    const char *name;
    CmIrSlotKind kind;
} CmIrSlot;

typedef enum CmIrInstKind {
    CM_IR_INST_READ = 0,
    CM_IR_INST_WRITE,
    CM_IR_INST_UNARY,
    CM_IR_INST_BINARY,
    CM_IR_INST_CALL
} CmIrInstKind;

typedef enum CmIrUnaryOp {
    CM_IR_UNOP_PLUS = 0,
    CM_IR_UNOP_MINUS,
    CM_IR_UNOP_NOT,
    CM_IR_UNOP_TRUTH
} CmIrUnaryOp;

typedef enum CmIrBinaryOp {
    CM_IR_BINOP_ADD = 0,
    CM_IR_BINOP_SUB,
    CM_IR_BINOP_MUL,
    CM_IR_BINOP_DIV,
    CM_IR_BINOP_MOD,
    CM_IR_BINOP_LT,
    CM_IR_BINOP_LE,
    CM_IR_BINOP_GT,
    CM_IR_BINOP_GE,
    CM_IR_BINOP_EQ,
    CM_IR_BINOP_NE
} CmIrBinaryOp;

typedef struct CmIrInst {
    CmIrInstKind kind;
    union {
        struct {
            uint32_t result_temp;
            int32_t slot;
        } read;
        struct {
            int32_t slot;
            CmIrOperand value;
        } write;
        struct {
            uint32_t result_temp;
            CmIrUnaryOp op;
            CmIrOperand operand;
        } unary;
        struct {
            uint32_t result_temp;
            CmIrBinaryOp op;
            CmIrOperand left;
            CmIrOperand right;
        } binary;
        struct {
            bool has_result;
            uint32_t result_temp;
            int32_t function_id;
            CmIrOperand *args;
            size_t arg_count;
        } call;
    } as;
} CmIrInst;

typedef enum CmIrTermKind {
    CM_IR_TERM_JUMP = 0,
    CM_IR_TERM_BRANCH,
    CM_IR_TERM_RETURN
} CmIrTermKind;

typedef struct CmIrTerm {
    CmIrTermKind kind;
    union {
        struct {
            const char *target;
        } jump;
        struct {
            CmIrOperand cond;
            const char *nonzero;
            const char *zero;
        } branch;
        struct {
            bool has_value;
            CmIrOperand value;
        } ret;
    } as;
} CmIrTerm;

typedef struct CmIrBlock {
    const char *label;
    CmIrInst *instructions;
    size_t inst_count;
    size_t inst_cap;
    CmIrTerm terminator;
    bool has_terminator;
} CmIrBlock;

typedef struct CmIrFunction {
    int32_t identity;
    const char *name;
    CmCategory result;
    int32_t *parameters;
    size_t param_count;
    CmIrSlot *slots;
    size_t slot_count;
    size_t slot_cap;
    const char *entry;
    CmIrBlock *blocks;
    size_t block_count;
    size_t block_cap;
    uint32_t next_temp;
} CmIrFunction;

typedef struct CmIrModule {
    CmArena arena;
    CmIrFunction *functions;
    size_t function_count;
} CmIrModule;

const char *cm_ir_unary_op_str(CmIrUnaryOp op);
const char *cm_ir_binary_op_str(CmIrBinaryOp op);
CmResult cm_ir_dump(const CmIrModule *mod, CmStrBuf *out);
void cm_ir_destroy(CmIrModule *mod);

#endif /* CMINOR_IR_H */
