#include "ir_generator.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum CmExprWorkKind {
    CM_WORK_VISIT = 0,
    CM_WORK_UNARY,
    CM_WORK_BINARY,
    CM_WORK_ASSIGN,
    CM_WORK_CALL,
    CM_WORK_LOGICAL,
    CM_WORK_MERGE
} CmExprWorkKind;

typedef struct CmExprWork {
    CmExprWorkKind kind;
    const CmAstNode *node;
    int32_t merge_slot;
    size_t join_block;
} CmExprWork;

typedef struct CmOptOperand {
    bool present;
    CmIrOperand op;
} CmOptOperand;

typedef struct CmLoopTarget {
    bool active;
    size_t exit_block;
    size_t continue_block;
} CmLoopTarget;

typedef struct CmOpenBlock {
    const char *label;
    CmIrInst *insts;
    size_t inst_count;
    size_t inst_cap;
    bool has_terminator;
    CmIrTermKind term_kind;
    size_t term_target;
    CmIrOperand term_cond;
    size_t term_nonzero;
    size_t term_zero;
    bool term_ret_has_val;
    CmIrOperand term_ret_val;
} CmOpenBlock;

typedef struct CmFnBuilder {
    CmIrSlot *slots;
    size_t slot_count;
    size_t slot_cap;
    CmOpenBlock *blocks;
    size_t block_count;
    size_t block_cap;
    bool has_current;
    size_t current;
    size_t entry;
    uint32_t next_temp;
    int32_t next_merge;
} CmFnBuilder;

typedef struct CmIrGenCtx {
    const CmSemanticModel *model;
    CmIrModule *out;
    CmDiagList *diags;
    CmResult result;
    bool failed;
    CmExprWork *work;
    size_t work_count;
    size_t work_cap;
    CmOptOperand *values;
    size_t val_count;
    size_t val_cap;
    CmLoopTarget *loop_targets;
} CmIrGenCtx;

static bool cm_gen_fail(CmIrGenCtx *ctx, CmResult err, CmDiagCode code,
                        const CmSpan *span, const char *msg) {
    if (!ctx->failed) {
        ctx->failed = true;
        ctx->result = err;
        if (ctx->diags != NULL) {
            if (span != NULL) {
                (void)cm_diags_add(ctx->diags, code, *span, msg);
            } else {
                (void)cm_diags_add_simple(ctx->diags, code, NULL, msg);
            }
        }
    }
    return false;
}

static bool cm_gen_oom(CmIrGenCtx *ctx) {
    return cm_gen_fail(ctx, CM_ERR_OOM, CM_DIAG_LIMIT_ERROR, NULL,
                       "out of memory while generating IR");
}

static bool cm_gen_internal(CmIrGenCtx *ctx, const CmSpan *span, const char *msg) {
    return cm_gen_fail(ctx, CM_ERR_INTERNAL, CM_DIAG_INTERNAL_ERROR, span, msg);
}

static bool cm_gen_grow_array(CmIrGenCtx *ctx, void **ptr, size_t *cap,
                              size_t count, size_t elem_size, size_t min_cap) {
    if (count < *cap) {
        return true;
    }
    size_t new_cap = (*cap == 0u) ? min_cap : *cap;
    if (*cap != 0u) {
        if (new_cap > SIZE_MAX / 2u) {
            return cm_gen_oom(ctx);
        }
        new_cap *= 2u;
    }
    if (new_cap <= count) {
        new_cap = count + 1u;
    }
    size_t bytes = 0u;
    if (!cm_checked_mul(new_cap, elem_size, &bytes)) {
        return cm_gen_oom(ctx);
    }
    void *next = realloc(*ptr, bytes);
    if (!next) {
        return cm_gen_oom(ctx);
    }
    *ptr = next;
    *cap = new_cap;
    return true;
}

static bool cm_gen_node_valid(CmIrGenCtx *ctx, const CmAstNode *node) {
    if (!node || node->id >= ctx->model->node_count) {
        return cm_gen_internal(ctx, NULL, "invalid AST node in semantic model");
    }
    return true;
}

static const CmSymbol *cm_gen_decl_symbol(CmIrGenCtx *ctx, const CmAstNode *node) {
    if (!cm_gen_node_valid(ctx, node)) {
        return NULL;
    }
    const CmSymbol *sym = ctx->model->decl_symbol[node->id];
    if (!sym || sym->identity <= 0 || !sym->name) {
        cm_gen_internal(ctx, &node->span, "missing resolved declaration symbol");
        return NULL;
    }
    return sym;
}

static const CmSymbol *cm_gen_ref_symbol(CmIrGenCtx *ctx, const CmAstNode *node) {
    if (!cm_gen_node_valid(ctx, node)) {
        return NULL;
    }
    const CmReference *ref = ctx->model->ref_by_node[node->id];
    if (!ref || !ref->symbol || ref->symbol->identity <= 0) {
        cm_gen_internal(ctx, &node->span, "missing resolved reference symbol");
        return NULL;
    }
    return ref->symbol;
}

static const CmExprInfo *cm_gen_expr_info(CmIrGenCtx *ctx, const CmAstNode *node) {
    if (!cm_gen_node_valid(ctx, node)) {
        return NULL;
    }
    const CmExprInfo *info = &ctx->model->expr_info[node->id];
    if (!info->present) {
        cm_gen_internal(ctx, &node->span, "missing resolved expression info");
        return NULL;
    }
    return info;
}

static void cm_fb_init(CmFnBuilder *fb) {
    memset(fb, 0, sizeof(*fb));
    fb->next_temp = 1u;
    fb->next_merge = -1;
}

static void cm_fb_destroy(CmFnBuilder *fb) {
    if (!fb) {
        return;
    }
    for (size_t i = 0u; i < fb->block_count; i++) {
        free(fb->blocks[i].insts);
    }
    free(fb->blocks);
    free(fb->slots);
    memset(fb, 0, sizeof(*fb));
}

static bool cm_fb_new_block(CmIrGenCtx *ctx, CmFnBuilder *fb, const char *role, size_t *out_idx) {
    if (!cm_gen_grow_array(ctx, (void **)&fb->blocks, &fb->block_cap,
                           fb->block_count, sizeof(CmOpenBlock), 16u)) {
        return false;
    }
    char label_buf[64];
    int n = snprintf(label_buf, sizeof(label_buf), "%s.%zu", role, fb->block_count);
    if (n < 0 || (size_t)n >= sizeof(label_buf)) {
        return cm_gen_internal(ctx, NULL, "IR block label exceeded buffer");
    }
    const char *label = cm_arena_strdup(&ctx->out->arena, label_buf);
    if (!label) {
        return cm_gen_oom(ctx);
    }
    size_t idx = fb->block_count++;
    memset(&fb->blocks[idx], 0, sizeof(CmOpenBlock));
    fb->blocks[idx].label = label;
    *out_idx = idx;
    return true;
}

static bool cm_fb_emit(CmIrGenCtx *ctx, CmFnBuilder *fb, const CmIrInst *inst) {
    if (!fb->has_current) {
        return cm_gen_internal(ctx, NULL, "instruction emitted after terminator");
    }
    CmOpenBlock *blk = &fb->blocks[fb->current];
    if (!cm_gen_grow_array(ctx, (void **)&blk->insts, &blk->inst_cap,
                           blk->inst_count, sizeof(CmIrInst), 8u)) {
        return false;
    }
    blk->insts[blk->inst_count++] = *inst;
    return true;
}

static bool cm_fb_terminate_common(CmIrGenCtx *ctx, CmFnBuilder *fb, CmOpenBlock **out_blk) {
    if (!fb->has_current) {
        return cm_gen_internal(ctx, NULL, "second terminator emitted");
    }
    CmOpenBlock *blk = &fb->blocks[fb->current];
    if (blk->has_terminator) {
        return cm_gen_internal(ctx, NULL, "second terminator emitted");
    }
    blk->has_terminator = true;
    fb->has_current = false;
    *out_blk = blk;
    return true;
}

static bool cm_fb_terminate_jump(CmIrGenCtx *ctx, CmFnBuilder *fb, size_t target_idx) {
    CmOpenBlock *blk = NULL;
    if (!cm_fb_terminate_common(ctx, fb, &blk)) {
        return false;
    }
    blk->term_kind = CM_IR_TERM_JUMP;
    blk->term_target = target_idx;
    return true;
}

static bool cm_fb_terminate_branch(CmIrGenCtx *ctx, CmFnBuilder *fb,
                                   CmIrOperand cond, size_t nonzero_idx, size_t zero_idx) {
    CmOpenBlock *blk = NULL;
    if (!cm_fb_terminate_common(ctx, fb, &blk)) {
        return false;
    }
    blk->term_kind = CM_IR_TERM_BRANCH;
    blk->term_cond = cond;
    blk->term_nonzero = nonzero_idx;
    blk->term_zero = zero_idx;
    return true;
}

static bool cm_fb_terminate_return(CmIrGenCtx *ctx, CmFnBuilder *fb,
                                   bool has_value, CmIrOperand value) {
    CmOpenBlock *blk = NULL;
    if (!cm_fb_terminate_common(ctx, fb, &blk)) {
        return false;
    }
    blk->term_kind = CM_IR_TERM_RETURN;
    blk->term_ret_has_val = has_value;
    blk->term_ret_val = value;
    return true;
}

static bool cm_fb_jump_if_open(CmIrGenCtx *ctx, CmFnBuilder *fb, size_t target_idx) {
    if (!fb->has_current) {
        return true;
    }
    return cm_fb_terminate_jump(ctx, fb, target_idx);
}

static bool cm_fb_new_temp(CmIrGenCtx *ctx, CmFnBuilder *fb, uint32_t *out_temp) {
    if (fb->next_temp == UINT32_MAX) {
        return cm_gen_fail(ctx, CM_ERR_LIMIT, CM_DIAG_LIMIT_ERROR, NULL,
                           "IR temporary identity exhausted");
    }
    *out_temp = fb->next_temp++;
    return true;
}

static CmIrOperand cm_op_temp(uint32_t temp_id) {
    CmIrOperand op;
    op.kind = CM_IR_OP_TEMP;
    op.as.temp_id = temp_id;
    return op;
}

static CmIrOperand cm_op_const(int32_t value) {
    CmIrOperand op;
    op.kind = CM_IR_OP_CONSTANT;
    op.as.constant = value;
    return op;
}

static bool cm_fb_add_slot(CmIrGenCtx *ctx, CmFnBuilder *fb,
                           int32_t identity, const char *name, CmIrSlotKind kind) {
    if (!cm_gen_grow_array(ctx, (void **)&fb->slots, &fb->slot_cap,
                           fb->slot_count, sizeof(CmIrSlot), 8u)) {
        return false;
    }
    const char *copied_name = cm_arena_strdup(&ctx->out->arena, name);
    if (!copied_name) {
        return cm_gen_oom(ctx);
    }
    CmIrSlot *slot = &fb->slots[fb->slot_count++];
    slot->identity = identity;
    slot->name = copied_name;
    slot->kind = kind;
    return true;
}

static bool cm_fb_add_storage(CmIrGenCtx *ctx, CmFnBuilder *fb,
                              const CmAstNode *decl_node, int32_t *out_id) {
    const CmSymbol *sym = cm_gen_decl_symbol(ctx, decl_node);
    if (!sym) {
        return false;
    }
    CmIrSlotKind kind = (decl_node->kind == CM_AST_LOCAL)
                            ? CM_IR_SLOT_LOCAL
                            : CM_IR_SLOT_PARAM;
    if (!cm_fb_add_slot(ctx, fb, sym->identity, sym->name, kind)) {
        return false;
    }
    *out_id = sym->identity;
    return true;
}

static bool cm_gen_push_work(CmIrGenCtx *ctx, CmExprWorkKind kind,
                             const CmAstNode *node, int32_t merge_slot, size_t join_block) {
    if (!cm_gen_grow_array(ctx, (void **)&ctx->work, &ctx->work_cap,
                           ctx->work_count, sizeof(CmExprWork), 64u)) {
        return false;
    }
    ctx->work[ctx->work_count].kind = kind;
    ctx->work[ctx->work_count].node = node;
    ctx->work[ctx->work_count].merge_slot = merge_slot;
    ctx->work[ctx->work_count].join_block = join_block;
    ctx->work_count++;
    return true;
}

static bool cm_gen_push_val(CmIrGenCtx *ctx, bool present, CmIrOperand op) {
    if (!cm_gen_grow_array(ctx, (void **)&ctx->values, &ctx->val_cap,
                           ctx->val_count, sizeof(CmOptOperand), 64u)) {
        return false;
    }
    ctx->values[ctx->val_count].present = present;
    ctx->values[ctx->val_count].op = op;
    ctx->val_count++;
    return true;
}

static bool cm_gen_pop_int(CmIrGenCtx *ctx, const CmSpan *span, CmIrOperand *out_op) {
    if (ctx->val_count == 0u) {
        return cm_gen_internal(ctx, span, "IR expression value stack underflow");
    }
    CmOptOperand val = ctx->values[--ctx->val_count];
    if (!val.present) {
        return cm_gen_internal(ctx, span, "void value used as an integer");
    }
    *out_op = val.op;
    return true;
}

static bool cm_gen_map_unary(CmAstUnaryOp op, CmIrUnaryOp *out_op) {
    switch (op) {
    case CM_AST_UNOP_PLUS:
        *out_op = CM_IR_UNOP_PLUS;
        return true;
    case CM_AST_UNOP_MINUS:
        *out_op = CM_IR_UNOP_MINUS;
        return true;
    case CM_AST_UNOP_NOT:
        *out_op = CM_IR_UNOP_NOT;
        return true;
    }
    return false;
}

static bool cm_gen_map_binary(CmAstBinaryOp op, CmIrBinaryOp *out_op) {
    switch (op) {
    case CM_AST_BINOP_ADD:
        *out_op = CM_IR_BINOP_ADD;
        return true;
    case CM_AST_BINOP_SUB:
        *out_op = CM_IR_BINOP_SUB;
        return true;
    case CM_AST_BINOP_MUL:
        *out_op = CM_IR_BINOP_MUL;
        return true;
    case CM_AST_BINOP_DIV:
        *out_op = CM_IR_BINOP_DIV;
        return true;
    case CM_AST_BINOP_MOD:
        *out_op = CM_IR_BINOP_MOD;
        return true;
    case CM_AST_BINOP_LT:
        *out_op = CM_IR_BINOP_LT;
        return true;
    case CM_AST_BINOP_LE:
        *out_op = CM_IR_BINOP_LE;
        return true;
    case CM_AST_BINOP_GT:
        *out_op = CM_IR_BINOP_GT;
        return true;
    case CM_AST_BINOP_GE:
        *out_op = CM_IR_BINOP_GE;
        return true;
    case CM_AST_BINOP_EQ:
        *out_op = CM_IR_BINOP_EQ;
        return true;
    case CM_AST_BINOP_NE:
        *out_op = CM_IR_BINOP_NE;
        return true;
    case CM_AST_BINOP_AND:
    case CM_AST_BINOP_OR:
        return false;
    }
    return false;
}

static bool cm_gen_logical_start(CmIrGenCtx *ctx, CmFnBuilder *fb,
                                 CmAstBinaryOp op, CmIrOperand left,
                                 int32_t *out_slot, size_t *out_join) {
    if (fb->next_merge == INT32_MIN) {
        return cm_gen_fail(ctx, CM_ERR_LIMIT, CM_DIAG_LIMIT_ERROR, NULL,
                           "IR merge slot identity exhausted");
    }
    int32_t slot = fb->next_merge--;
    if (!cm_fb_add_slot(ctx, fb, slot, "logical result", CM_IR_SLOT_MERGE)) {
        return false;
    }

    size_t right_blk = 0u;
    size_t skip_blk = 0u;
    size_t join_blk = 0u;
    if (!cm_fb_new_block(ctx, fb, "logic.rhs", &right_blk) ||
        !cm_fb_new_block(ctx, fb, "logic.skip", &skip_blk) ||
        !cm_fb_new_block(ctx, fb, "logic.join", &join_blk)) {
        return false;
    }

    bool is_and = (op == CM_AST_BINOP_AND);
    if (!cm_fb_terminate_branch(ctx, fb, left,
                                is_and ? right_blk : skip_blk,
                                is_and ? skip_blk : right_blk)) {
        return false;
    }

    fb->current = skip_blk;
    fb->has_current = true;
    CmIrInst write_skip;
    memset(&write_skip, 0, sizeof(write_skip));
    write_skip.kind = CM_IR_INST_WRITE;
    write_skip.as.write.slot = slot;
    write_skip.as.write.value = cm_op_const(is_and ? 0 : 1);
    if (!cm_fb_emit(ctx, fb, &write_skip) ||
        !cm_fb_terminate_jump(ctx, fb, join_blk)) {
        return false;
    }

    fb->current = right_blk;
    fb->has_current = true;
    *out_slot = slot;
    *out_join = join_blk;
    return true;
}

static bool cm_gen_expr(CmIrGenCtx *ctx, CmFnBuilder *fb,
                        const CmAstNode *root, CmOptOperand *out_val) {
    ctx->work_count = 0u;
    ctx->val_count = 0u;

    if (!cm_gen_push_work(ctx, CM_WORK_VISIT, root, 0, 0u)) {
        return false;
    }

    while (ctx->work_count > 0u) {
        CmExprWork item = ctx->work[--ctx->work_count];
        const CmAstNode *node = item.node;

        switch (item.kind) {
        case CM_WORK_VISIT:
            if (!cm_gen_node_valid(ctx, node)) {
                return false;
            }
            switch (node->kind) {
            case CM_AST_INT_LIT:
                if (!cm_gen_push_val(ctx, true, cm_op_const(node->as.int_lit.value))) {
                    return false;
                }
                break;

            case CM_AST_NAME: {
                const CmSymbol *sym = cm_gen_ref_symbol(ctx, node);
                if (!sym) {
                    return false;
                }
                uint32_t res_t = 0u;
                if (!cm_fb_new_temp(ctx, fb, &res_t)) {
                    return false;
                }
                CmIrInst inst;
                memset(&inst, 0, sizeof(inst));
                inst.kind = CM_IR_INST_READ;
                inst.as.read.result_temp = res_t;
                inst.as.read.slot = sym->identity;
                if (!cm_fb_emit(ctx, fb, &inst) ||
                    !cm_gen_push_val(ctx, true, cm_op_temp(res_t))) {
                    return false;
                }
                break;
            }

            case CM_AST_GROUP:
                if (!cm_gen_push_work(ctx, CM_WORK_VISIT, node->as.group.expr, 0, 0u)) {
                    return false;
                }
                break;

            case CM_AST_UNARY:
                if (!cm_gen_push_work(ctx, CM_WORK_UNARY, node, 0, 0u) ||
                    !cm_gen_push_work(ctx, CM_WORK_VISIT, node->as.unary.operand, 0, 0u)) {
                    return false;
                }
                break;

            case CM_AST_BINARY:
                if (node->as.binary.op == CM_AST_BINOP_AND ||
                    node->as.binary.op == CM_AST_BINOP_OR) {
                    if (!cm_gen_push_work(ctx, CM_WORK_LOGICAL, node, 0, 0u) ||
                        !cm_gen_push_work(ctx, CM_WORK_VISIT, node->as.binary.left, 0, 0u)) {
                        return false;
                    }
                } else {
                    if (!cm_gen_push_work(ctx, CM_WORK_BINARY, node, 0, 0u) ||
                        !cm_gen_push_work(ctx, CM_WORK_VISIT, node->as.binary.right, 0, 0u) ||
                        !cm_gen_push_work(ctx, CM_WORK_VISIT, node->as.binary.left, 0, 0u)) {
                        return false;
                    }
                }
                break;

            case CM_AST_ASSIGN:
                if (!cm_gen_push_work(ctx, CM_WORK_ASSIGN, node, 0, 0u) ||
                    !cm_gen_push_work(ctx, CM_WORK_VISIT, node->as.assign.value, 0, 0u)) {
                    return false;
                }
                break;

            case CM_AST_CALL:
                if (!cm_gen_push_work(ctx, CM_WORK_CALL, node, 0, 0u)) {
                    return false;
                }
                for (size_t i = node->as.call.arg_count; i > 0u; i--) {
                    if (!cm_gen_push_work(ctx, CM_WORK_VISIT, node->as.call.args[i - 1u], 0, 0u)) {
                        return false;
                    }
                }
                break;

            default:
                return cm_gen_internal(ctx, &node->span, "unexpected AST expression kind");
            }
            break;

        case CM_WORK_UNARY: {
            CmIrOperand operand = {0};
            CmIrUnaryOp op;
            if (!cm_gen_pop_int(ctx, &node->span, &operand)) {
                return false;
            }
            if (!cm_gen_map_unary(node->as.unary.op, &op)) {
                return cm_gen_internal(ctx, &node->span, "unexpected unary operator");
            }
            uint32_t res_t = 0u;
            if (!cm_fb_new_temp(ctx, fb, &res_t)) {
                return false;
            }
            CmIrInst inst;
            memset(&inst, 0, sizeof(inst));
            inst.kind = CM_IR_INST_UNARY;
            inst.as.unary.result_temp = res_t;
            inst.as.unary.op = op;
            inst.as.unary.operand = operand;
            if (!cm_fb_emit(ctx, fb, &inst) ||
                !cm_gen_push_val(ctx, true, cm_op_temp(res_t))) {
                return false;
            }
            break;
        }

        case CM_WORK_BINARY: {
            CmIrOperand right = {0};
            CmIrOperand left = {0};
            CmIrBinaryOp op;
            if (!cm_gen_pop_int(ctx, &node->span, &right) ||
                !cm_gen_pop_int(ctx, &node->span, &left)) {
                return false;
            }
            if (!cm_gen_map_binary(node->as.binary.op, &op)) {
                return cm_gen_internal(ctx, &node->span, "unexpected binary operator");
            }
            uint32_t res_t = 0u;
            if (!cm_fb_new_temp(ctx, fb, &res_t)) {
                return false;
            }
            CmIrInst inst;
            memset(&inst, 0, sizeof(inst));
            inst.kind = CM_IR_INST_BINARY;
            inst.as.binary.result_temp = res_t;
            inst.as.binary.op = op;
            inst.as.binary.left = left;
            inst.as.binary.right = right;
            if (!cm_fb_emit(ctx, fb, &inst) ||
                !cm_gen_push_val(ctx, true, cm_op_temp(res_t))) {
                return false;
            }
            break;
        }

        case CM_WORK_ASSIGN: {
            if (ctx->val_count == 0u || !ctx->values[ctx->val_count - 1u].present) {
                return cm_gen_internal(ctx, &node->span, "void value used as assignment value");
            }
            CmIrOperand rhs = ctx->values[ctx->val_count - 1u].op;
            const CmExprInfo *target_info = cm_gen_expr_info(ctx, node->as.assign.target);
            if (!target_info) {
                return false;
            }
            if (!target_info->modifiable_lvalue || !target_info->symbol ||
                target_info->symbol->identity <= 0) {
                return cm_gen_internal(ctx, &node->span, "invalid assignment target symbol");
            }
            CmIrInst inst;
            memset(&inst, 0, sizeof(inst));
            inst.kind = CM_IR_INST_WRITE;
            inst.as.write.slot = target_info->symbol->identity;
            inst.as.write.value = rhs;
            if (!cm_fb_emit(ctx, fb, &inst)) {
                return false;
            }
            break;
        }

        case CM_WORK_CALL: {
            size_t arg_count = node->as.call.arg_count;
            if (ctx->val_count < arg_count) {
                return cm_gen_internal(ctx, &node->span, "IR call argument stack underflow");
            }
            CmIrOperand *args = NULL;
            if (arg_count > 0u) {
                args = cm_arena_calloc(&ctx->out->arena, arg_count, sizeof(CmIrOperand));
                if (!args) {
                    return cm_gen_oom(ctx);
                }
                size_t base = ctx->val_count - arg_count;
                for (size_t i = 0u; i < arg_count; i++) {
                    if (!ctx->values[base + i].present) {
                        return cm_gen_internal(ctx, &node->span, "void value passed as call argument");
                    }
                    args[i] = ctx->values[base + i].op;
                }
            }
            ctx->val_count -= arg_count;

            const CmSymbol *callee_sym = cm_gen_ref_symbol(ctx, node->as.call.callee);
            const CmExprInfo *call_info = cm_gen_expr_info(ctx, node);
            if (!callee_sym || !call_info) {
                return false;
            }

            bool has_result = (call_info->category == CM_CAT_INT);
            uint32_t res_t = 0u;
            if (has_result && !cm_fb_new_temp(ctx, fb, &res_t)) {
                return false;
            }

            CmIrInst inst;
            memset(&inst, 0, sizeof(inst));
            inst.kind = CM_IR_INST_CALL;
            inst.as.call.has_result = has_result;
            inst.as.call.result_temp = res_t;
            inst.as.call.function_id = callee_sym->identity;
            inst.as.call.args = args;
            inst.as.call.arg_count = arg_count;
            if (!cm_fb_emit(ctx, fb, &inst)) {
                return false;
            }
            if (!cm_gen_push_val(ctx, has_result, has_result ? cm_op_temp(res_t) : cm_op_const(0))) {
                return false;
            }
            break;
        }

        case CM_WORK_LOGICAL: {
            CmIrOperand left = {0};
            if (!cm_gen_pop_int(ctx, &node->span, &left)) {
                return false;
            }
            int32_t slot = 0;
            size_t join_blk = 0u;
            if (!cm_gen_logical_start(ctx, fb, node->as.binary.op, left, &slot, &join_blk)) {
                return false;
            }
            if (!cm_gen_push_work(ctx, CM_WORK_MERGE, node, slot, join_blk) ||
                !cm_gen_push_work(ctx, CM_WORK_VISIT, node->as.binary.right, 0, 0u)) {
                return false;
            }
            break;
        }

        case CM_WORK_MERGE: {
            CmIrOperand rhs = {0};
            if (!cm_gen_pop_int(ctx, &node->span, &rhs)) {
                return false;
            }
            uint32_t norm_t = 0u;
            if (!cm_fb_new_temp(ctx, fb, &norm_t)) {
                return false;
            }
            CmIrInst truth_inst;
            memset(&truth_inst, 0, sizeof(truth_inst));
            truth_inst.kind = CM_IR_INST_UNARY;
            truth_inst.as.unary.result_temp = norm_t;
            truth_inst.as.unary.op = CM_IR_UNOP_TRUTH;
            truth_inst.as.unary.operand = rhs;
            if (!cm_fb_emit(ctx, fb, &truth_inst)) {
                return false;
            }

            CmIrInst write_inst;
            memset(&write_inst, 0, sizeof(write_inst));
            write_inst.kind = CM_IR_INST_WRITE;
            write_inst.as.write.slot = item.merge_slot;
            write_inst.as.write.value = cm_op_temp(norm_t);
            if (!cm_fb_emit(ctx, fb, &write_inst) ||
                !cm_fb_terminate_jump(ctx, fb, item.join_block)) {
                return false;
            }

            fb->current = item.join_block;
            fb->has_current = true;

            uint32_t res_t = 0u;
            if (!cm_fb_new_temp(ctx, fb, &res_t)) {
                return false;
            }
            CmIrInst read_inst;
            memset(&read_inst, 0, sizeof(read_inst));
            read_inst.kind = CM_IR_INST_READ;
            read_inst.as.read.result_temp = res_t;
            read_inst.as.read.slot = item.merge_slot;
            if (!cm_fb_emit(ctx, fb, &read_inst) ||
                !cm_gen_push_val(ctx, true, cm_op_temp(res_t))) {
                return false;
            }
            break;
        }
        }
    }

    if (ctx->val_count != 1u) {
        return cm_gen_internal(ctx, &root->span, "IR expression left unbalanced value stack");
    }
    *out_val = ctx->values[--ctx->val_count];
    return true;
}

static bool cm_gen_value(CmIrGenCtx *ctx, CmFnBuilder *fb,
                         const CmAstNode *node, CmIrOperand *out_op) {
    CmOptOperand opt = {0};
    if (!cm_gen_expr(ctx, fb, node, &opt)) {
        return false;
    }
    if (!opt.present) {
        return cm_gen_internal(ctx, &node->span, "void value used as an integer");
    }
    *out_op = opt.op;
    return true;
}

static bool cm_gen_local(CmIrGenCtx *ctx, CmFnBuilder *fb, const CmAstNode *node) {
    int32_t slot = 0;
    if (!cm_fb_add_storage(ctx, fb, node, &slot)) {
        return false;
    }
    if (node->as.local.init != NULL) {
        CmIrOperand val = {0};
        if (!cm_gen_value(ctx, fb, node->as.local.init, &val)) {
            return false;
        }
        CmIrInst inst;
        memset(&inst, 0, sizeof(inst));
        inst.kind = CM_IR_INST_WRITE;
        inst.as.write.slot = slot;
        inst.as.write.value = val;
        if (!cm_fb_emit(ctx, fb, &inst)) {
            return false;
        }
    }
    return true;
}

static bool cm_gen_stmt(CmIrGenCtx *ctx, CmFnBuilder *fb, const CmAstNode *node);

static bool cm_gen_if(CmIrGenCtx *ctx, CmFnBuilder *fb, const CmAstNode *node) {
    CmIrOperand cond = {0};
    if (!cm_gen_value(ctx, fb, node->as.if_stmt.cond, &cond)) {
        return false;
    }
    size_t then_blk = 0u;
    size_t end_blk = 0u;
    size_t else_blk = 0u;
    if (!cm_fb_new_block(ctx, fb, "if.then", &then_blk) ||
        !cm_fb_new_block(ctx, fb, "if.end", &end_blk)) {
        return false;
    }
    if (node->as.if_stmt.else_branch == NULL) {
        else_blk = end_blk;
    } else if (!cm_fb_new_block(ctx, fb, "if.else", &else_blk)) {
        return false;
    }

    if (!cm_fb_terminate_branch(ctx, fb, cond, then_blk, else_blk)) {
        return false;
    }

    fb->current = then_blk;
    fb->has_current = true;
    if (!cm_gen_stmt(ctx, fb, node->as.if_stmt.then_branch)) {
        return false;
    }
    bool then_open = fb->has_current;
    if (!cm_fb_jump_if_open(ctx, fb, end_blk)) {
        return false;
    }

    if (node->as.if_stmt.else_branch != NULL) {
        fb->current = else_blk;
        fb->has_current = true;
        if (!cm_gen_stmt(ctx, fb, node->as.if_stmt.else_branch)) {
            return false;
        }
        bool else_open = fb->has_current;
        if (!cm_fb_jump_if_open(ctx, fb, end_blk)) {
            return false;
        }
        if (!then_open && !else_open) {
            return true;
        }
    }

    fb->current = end_blk;
    fb->has_current = true;
    return true;
}

static bool cm_gen_loop(CmIrGenCtx *ctx, CmFnBuilder *fb, const CmAstNode *node) {
    bool is_for = (node->kind == CM_AST_FOR);
    const char *role = is_for ? "for" : "while";

    if (is_for && node->as.for_stmt.init != NULL) {
        if (node->as.for_stmt.init->kind == CM_AST_LOCAL) {
            if (!cm_gen_local(ctx, fb, node->as.for_stmt.init)) {
                return false;
            }
        } else {
            CmOptOperand unused = {0};
            if (!cm_gen_expr(ctx, fb, node->as.for_stmt.init, &unused)) {
                return false;
            }
        }
    }

    size_t cond_blk = 0u;
    size_t body_blk = 0u;
    size_t update_blk = 0u;
    size_t end_blk = 0u;
    if (!cm_fb_new_block(ctx, fb, is_for ? "for.cond" : "while.cond", &cond_blk) ||
        !cm_fb_new_block(ctx, fb, is_for ? "for.body" : "while.body", &body_blk)) {
        return false;
    }
    if (is_for) {
        if (!cm_fb_new_block(ctx, fb, "for.update", &update_blk)) {
            return false;
        }
    } else {
        update_blk = cond_blk;
    }
    if (!cm_fb_new_block(ctx, fb, is_for ? "for.end" : "while.end", &end_blk)) {
        return false;
    }
    (void)role;

    if (!cm_fb_terminate_jump(ctx, fb, cond_blk)) {
        return false;
    }

    fb->current = cond_blk;
    fb->has_current = true;
    const CmAstNode *cond_expr = is_for ? node->as.for_stmt.cond : node->as.while_stmt.cond;
    if (cond_expr == NULL) {
        if (!cm_fb_terminate_jump(ctx, fb, body_blk)) {
            return false;
        }
    } else {
        CmIrOperand cond_val = {0};
        if (!cm_gen_value(ctx, fb, cond_expr, &cond_val) ||
            !cm_fb_terminate_branch(ctx, fb, cond_val, body_blk, end_blk)) {
            return false;
        }
    }

    if (!cm_gen_node_valid(ctx, node)) {
        return false;
    }
    ctx->loop_targets[node->id].active = true;
    ctx->loop_targets[node->id].exit_block = end_blk;
    ctx->loop_targets[node->id].continue_block = update_blk;

    fb->current = body_blk;
    fb->has_current = true;
    const CmAstNode *body_stmt = is_for ? node->as.for_stmt.body : node->as.while_stmt.body;
    bool ok = cm_gen_stmt(ctx, fb, body_stmt);
    ctx->loop_targets[node->id].active = false;
    if (!ok || !cm_fb_jump_if_open(ctx, fb, update_blk)) {
        return false;
    }

    if (is_for) {
        fb->current = update_blk;
        fb->has_current = true;
        if (node->as.for_stmt.update != NULL) {
            CmOptOperand unused = {0};
            if (!cm_gen_expr(ctx, fb, node->as.for_stmt.update, &unused)) {
                return false;
            }
        }
        if (!cm_fb_terminate_jump(ctx, fb, cond_blk)) {
            return false;
        }
    }

    fb->current = end_blk;
    fb->has_current = true;
    return true;
}

static bool cm_gen_stmt(CmIrGenCtx *ctx, CmFnBuilder *fb, const CmAstNode *node) {
    if (!cm_gen_node_valid(ctx, node)) {
        return false;
    }

    switch (node->kind) {
    case CM_AST_BLOCK:
        for (size_t i = 0u; i < node->as.block.item_count; i++) {
            if (!fb->has_current) {
                break;
            }
            const CmAstNode *item = node->as.block.items[i];
            if (!cm_gen_node_valid(ctx, item)) {
                return false;
            }
            if (item->kind == CM_AST_LOCAL) {
                if (!cm_gen_local(ctx, fb, item)) {
                    return false;
                }
            } else {
                if (!cm_gen_stmt(ctx, fb, item)) {
                    return false;
                }
            }
        }
        return true;

    case CM_AST_EXPR_STMT:
        if (node->as.expr_stmt.expr != NULL) {
            CmOptOperand unused = {0};
            return cm_gen_expr(ctx, fb, node->as.expr_stmt.expr, &unused);
        }
        return true;

    case CM_AST_IF:
        return cm_gen_if(ctx, fb, node);

    case CM_AST_WHILE:
    case CM_AST_FOR:
        return cm_gen_loop(ctx, fb, node);

    case CM_AST_JUMP: {
        const CmAstNode *loop_node = ctx->model->jump_target[node->id];
        if (!loop_node || loop_node->id >= ctx->model->node_count ||
            !ctx->loop_targets[loop_node->id].active) {
            return cm_gen_internal(ctx, &node->span, "jump statement missing active loop target");
        }
        CmLoopTarget target = ctx->loop_targets[loop_node->id];
        size_t dest = (node->as.jump.kind == CM_JUMP_BREAK)
                          ? target.exit_block
                          : target.continue_block;
        return cm_fb_terminate_jump(ctx, fb, dest);
    }

    case CM_AST_RETURN:
        if (node->as.ret.expr == NULL) {
            return cm_fb_terminate_return(ctx, fb, false, cm_op_const(0));
        } else {
            CmIrOperand val = {0};
            if (!cm_gen_value(ctx, fb, node->as.ret.expr, &val)) {
                return false;
            }
            return cm_fb_terminate_return(ctx, fb, true, val);
        }

    default:
        return cm_gen_internal(ctx, &node->span, "unexpected AST statement kind");
    }
}

static bool cm_gen_function(CmIrGenCtx *ctx, const CmAstNode *fn_node, CmIrFunction *dst) {
    const CmSymbol *fn_sym = cm_gen_decl_symbol(ctx, fn_node);
    if (!fn_sym) {
        return false;
    }

    CmFnBuilder fb;
    cm_fb_init(&fb);
    bool *reachable = NULL;
    size_t *pending = NULL;
    bool ok = false;

    if (!cm_fb_new_block(ctx, &fb, "entry", &fb.entry)) {
        goto cleanup;
    }
    fb.current = fb.entry;
    fb.has_current = true;

    int32_t *params = NULL;
    size_t param_count = fn_node->as.function.param_count;
    if (param_count > 0u) {
        params = cm_arena_calloc(&ctx->out->arena, param_count, sizeof(int32_t));
        if (!params) {
            cm_gen_oom(ctx);
            goto cleanup;
        }
        for (size_t i = 0u; i < param_count; i++) {
            if (!cm_fb_add_storage(ctx, &fb, fn_node->as.function.params[i], &params[i])) {
                goto cleanup;
            }
        }
    }

    if (!cm_gen_stmt(ctx, &fb, fn_node->as.function.body)) {
        goto cleanup;
    }

    if (fb.has_current) {
        if (fn_node->as.function.return_type != CM_CAT_VOID) {
            cm_gen_internal(ctx, &fn_node->span, "int function has an open end");
            goto cleanup;
        }
        if (!cm_fb_terminate_return(ctx, &fb, false, cm_op_const(0))) {
            goto cleanup;
        }
    }

    reachable = calloc(fb.block_count, sizeof(bool));
    pending = malloc(fb.block_count * sizeof(size_t));
    if (!reachable || !pending) {
        cm_gen_oom(ctx);
        goto cleanup;
    }

    size_t pending_count = 0u;
    size_t reachable_count = 0u;
    reachable[fb.entry] = true;
    pending[pending_count++] = fb.entry;

    while (pending_count > 0u) {
        size_t idx = pending[--pending_count];
        reachable_count++;
        const CmOpenBlock *b = &fb.blocks[idx];
        if (!b->has_terminator) {
            cm_gen_internal(ctx, &fn_node->span, "unterminated reachable IR block");
            goto cleanup;
        }
        if (b->term_kind == CM_IR_TERM_JUMP) {
            if (!reachable[b->term_target]) {
                reachable[b->term_target] = true;
                pending[pending_count++] = b->term_target;
            }
        } else if (b->term_kind == CM_IR_TERM_BRANCH) {
            if (!reachable[b->term_nonzero]) {
                reachable[b->term_nonzero] = true;
                pending[pending_count++] = b->term_nonzero;
            }
            if (!reachable[b->term_zero]) {
                reachable[b->term_zero] = true;
                pending[pending_count++] = b->term_zero;
            }
        }
    }

    dst->identity = fn_sym->identity;
    dst->name = cm_arena_strdup(&ctx->out->arena, fn_sym->name);
    if (!dst->name) {
        cm_gen_oom(ctx);
        goto cleanup;
    }
    dst->result = fn_node->as.function.return_type;
    dst->parameters = params;
    dst->param_count = param_count;
    dst->entry = fb.blocks[fb.entry].label;
    dst->next_temp = fb.next_temp;

    if (fb.slot_count > 0u) {
        dst->slots = cm_arena_calloc(&ctx->out->arena, fb.slot_count, sizeof(CmIrSlot));
        if (!dst->slots) {
            cm_gen_oom(ctx);
            goto cleanup;
        }
        memcpy(dst->slots, fb.slots, fb.slot_count * sizeof(CmIrSlot));
        dst->slot_count = fb.slot_count;
        dst->slot_cap = fb.slot_count;
    }

    if (reachable_count > 0u) {
        dst->blocks = cm_arena_calloc(&ctx->out->arena, reachable_count, sizeof(CmIrBlock));
        if (!dst->blocks) {
            cm_gen_oom(ctx);
            goto cleanup;
        }
        dst->block_count = reachable_count;
        dst->block_cap = reachable_count;

        size_t out_idx = 0u;
        for (size_t i = 0u; i < fb.block_count; i++) {
            if (!reachable[i]) {
                continue;
            }
            const CmOpenBlock *src_b = &fb.blocks[i];
            CmIrBlock *dst_b = &dst->blocks[out_idx++];
            dst_b->label = src_b->label;
            dst_b->inst_count = src_b->inst_count;
            dst_b->inst_cap = src_b->inst_count;
            if (src_b->inst_count > 0u) {
                dst_b->instructions = cm_arena_calloc(&ctx->out->arena,
                                                      src_b->inst_count, sizeof(CmIrInst));
                if (!dst_b->instructions) {
                    cm_gen_oom(ctx);
                    goto cleanup;
                }
                memcpy(dst_b->instructions, src_b->insts,
                       src_b->inst_count * sizeof(CmIrInst));
            }
            dst_b->has_terminator = true;
            dst_b->terminator.kind = src_b->term_kind;
            if (src_b->term_kind == CM_IR_TERM_JUMP) {
                dst_b->terminator.as.jump.target = fb.blocks[src_b->term_target].label;
            } else if (src_b->term_kind == CM_IR_TERM_BRANCH) {
                dst_b->terminator.as.branch.cond = src_b->term_cond;
                dst_b->terminator.as.branch.nonzero = fb.blocks[src_b->term_nonzero].label;
                dst_b->terminator.as.branch.zero = fb.blocks[src_b->term_zero].label;
            } else {
                dst_b->terminator.as.ret.has_value = src_b->term_ret_has_val;
                dst_b->terminator.as.ret.value = src_b->term_ret_val;
            }
        }
    }

    ok = true;

cleanup:
    free(pending);
    free(reachable);
    cm_fb_destroy(&fb);
    return ok;
}

CmResult cm_ir_generate(const CmSemanticModel *model, CmIrModule *out, CmDiagList *diags) {
    if (!out) {
        return CM_ERR_INTERNAL;
    }

    memset(out, 0, sizeof(*out));
    cm_arena_init(&out->arena, 0u);

    if (!model || !model->program || !model->program->root ||
        model->program->root->kind != CM_AST_PROGRAM || model->node_count == 0u ||
        !model->expr_info || !model->decl_symbol ||
        !model->ref_by_node || !model->jump_target) {
        if (diags != NULL) {
            (void)cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, "<input>",
                                      "invalid semantic model passed to cm_ir_generate");
        }
        cm_ir_destroy(out);
        return CM_ERR_INTERNAL;
    }

    CmIrGenCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.model = model;
    ctx.out = out;
    ctx.diags = diags;
    ctx.result = CM_OK;
    ctx.loop_targets = calloc(model->node_count, sizeof(CmLoopTarget));
    if (!ctx.loop_targets) {
        cm_gen_oom(&ctx);
        goto fail;
    }

    const CmAstNode *root = model->program->root;
    size_t def_count = 0u;
    for (size_t i = 0u; i < root->as.program.function_count; i++) {
        const CmAstNode *fn_node = root->as.program.functions[i];
        if (!fn_node || fn_node->kind != CM_AST_FUNCTION) {
            cm_gen_internal(&ctx, NULL, "invalid function node in AST program");
            goto fail;
        }
        if (fn_node->as.function.body != NULL) {
            def_count++;
        }
    }

    if (def_count > 0u) {
        out->functions = cm_arena_calloc(&out->arena, def_count, sizeof(CmIrFunction));
        if (!out->functions) {
            cm_gen_oom(&ctx);
            goto fail;
        }
        out->function_count = def_count;

        size_t fn_idx = 0u;
        for (size_t i = 0u; i < root->as.program.function_count; i++) {
            const CmAstNode *fn_node = root->as.program.functions[i];
            if (fn_node->as.function.body == NULL) {
                continue;
            }
            if (!cm_gen_function(&ctx, fn_node, &out->functions[fn_idx++])) {
                goto fail;
            }
        }
    }

    free(ctx.loop_targets);
    free(ctx.values);
    free(ctx.work);
    return CM_OK;

fail:
    free(ctx.loop_targets);
    free(ctx.values);
    free(ctx.work);
    cm_ir_destroy(out);
    return ctx.result != CM_OK ? ctx.result : CM_ERR_INTERNAL;
}
