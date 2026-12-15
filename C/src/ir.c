#include "ir.h"

#include <inttypes.h>
#include <string.h>

const char *cm_ir_unary_op_str(CmIrUnaryOp op) {
    switch (op) {
    case CM_IR_UNOP_PLUS:
        return "+";
    case CM_IR_UNOP_MINUS:
        return "-";
    case CM_IR_UNOP_NOT:
        return "!";
    case CM_IR_UNOP_TRUTH:
        return "truth";
    }
    return NULL;
}

const char *cm_ir_binary_op_str(CmIrBinaryOp op) {
    switch (op) {
    case CM_IR_BINOP_ADD:
        return "+";
    case CM_IR_BINOP_SUB:
        return "-";
    case CM_IR_BINOP_MUL:
        return "*";
    case CM_IR_BINOP_DIV:
        return "/";
    case CM_IR_BINOP_MOD:
        return "%";
    case CM_IR_BINOP_LT:
        return "<";
    case CM_IR_BINOP_LE:
        return "<=";
    case CM_IR_BINOP_GT:
        return ">";
    case CM_IR_BINOP_GE:
        return ">=";
    case CM_IR_BINOP_EQ:
        return "==";
    case CM_IR_BINOP_NE:
        return "!=";
    }
    return NULL;
}

static const char *cm_ir_slot_kind_str(CmIrSlotKind kind) {
    switch (kind) {
    case CM_IR_SLOT_PARAM:
        return "parameter";
    case CM_IR_SLOT_LOCAL:
        return "local";
    case CM_IR_SLOT_MERGE:
        return "merge";
    }
    return NULL;
}

static const char *cm_ir_category_str(CmCategory cat) {
    switch (cat) {
    case CM_CAT_INT:
        return "int";
    case CM_CAT_VOID:
        return "void";
    }
    return NULL;
}

static CmResult cm_ir_append_slot(CmStrBuf *out, int32_t identity) {
    if (identity > 0) {
        return cm_sb_appendf(out, "v%" PRId32, identity) ? CM_OK : CM_ERR_OOM;
    }
    uint32_t mag = (uint32_t)0 - (uint32_t)identity;
    return cm_sb_appendf(out, "merge%" PRIu32, mag) ? CM_OK : CM_ERR_OOM;
}

static CmResult cm_ir_append_operand(CmStrBuf *out, CmIrOperand op) {
    switch (op.kind) {
    case CM_IR_OP_CONSTANT:
        return cm_sb_appendf(out, "%" PRId32, op.as.constant) ? CM_OK : CM_ERR_OOM;
    case CM_IR_OP_TEMP:
        return cm_sb_appendf(out, "t%" PRIu32, op.as.temp_id) ? CM_OK : CM_ERR_OOM;
    }
    return CM_ERR_INTERNAL;
}

static CmResult cm_ir_dump_inst(CmStrBuf *out, const CmIrInst *inst) {
    if (!cm_sb_append(out, "    ")) {
        return CM_ERR_OOM;
    }

    switch (inst->kind) {
    case CM_IR_INST_READ:
        if (!cm_sb_appendf(out, "t%" PRIu32 " = read ", inst->as.read.result_temp)) {
            return CM_ERR_OOM;
        }
        if (cm_ir_append_slot(out, inst->as.read.slot) != CM_OK) {
            return CM_ERR_OOM;
        }
        return cm_sb_append_char(out, '\n') ? CM_OK : CM_ERR_OOM;

    case CM_IR_INST_WRITE:
        if (!cm_sb_append(out, "write ")) {
            return CM_ERR_OOM;
        }
        if (cm_ir_append_slot(out, inst->as.write.slot) != CM_OK) {
            return CM_ERR_OOM;
        }
        if (!cm_sb_append(out, ", ")) {
            return CM_ERR_OOM;
        }
        {
            CmResult rc = cm_ir_append_operand(out, inst->as.write.value);
            if (rc != CM_OK) {
                return rc;
            }
        }
        return cm_sb_append_char(out, '\n') ? CM_OK : CM_ERR_OOM;

    case CM_IR_INST_UNARY: {
        const char *op = cm_ir_unary_op_str(inst->as.unary.op);
        if (!op) {
            return CM_ERR_INTERNAL;
        }
        if (!cm_sb_appendf(out, "t%" PRIu32 " = %s ", inst->as.unary.result_temp, op)) {
            return CM_ERR_OOM;
        }
        CmResult rc = cm_ir_append_operand(out, inst->as.unary.operand);
        if (rc != CM_OK) {
            return rc;
        }
        return cm_sb_append_char(out, '\n') ? CM_OK : CM_ERR_OOM;
    }

    case CM_IR_INST_BINARY: {
        const char *op = cm_ir_binary_op_str(inst->as.binary.op);
        if (!op) {
            return CM_ERR_INTERNAL;
        }
        if (!cm_sb_appendf(out, "t%" PRIu32 " = ", inst->as.binary.result_temp)) {
            return CM_ERR_OOM;
        }
        CmResult rc = cm_ir_append_operand(out, inst->as.binary.left);
        if (rc != CM_OK) {
            return rc;
        }
        if (!cm_sb_appendf(out, " %s ", op)) {
            return CM_ERR_OOM;
        }
        rc = cm_ir_append_operand(out, inst->as.binary.right);
        if (rc != CM_OK) {
            return rc;
        }
        return cm_sb_append_char(out, '\n') ? CM_OK : CM_ERR_OOM;
    }

    case CM_IR_INST_CALL:
        if (inst->as.call.arg_count > 0u && !inst->as.call.args) {
            return CM_ERR_INTERNAL;
        }
        if (inst->as.call.has_result) {
            if (!cm_sb_appendf(out, "t%" PRIu32 " = ", inst->as.call.result_temp)) {
                return CM_ERR_OOM;
            }
        }
        if (!cm_sb_appendf(out, "call #%" PRId32 "(", inst->as.call.function_id)) {
            return CM_ERR_OOM;
        }
        for (size_t i = 0u; i < inst->as.call.arg_count; i++) {
            if (i > 0u && !cm_sb_append(out, ", ")) {
                return CM_ERR_OOM;
            }
            CmResult rc = cm_ir_append_operand(out, inst->as.call.args[i]);
            if (rc != CM_OK) {
                return rc;
            }
        }
        return cm_sb_append(out, ")\n") ? CM_OK : CM_ERR_OOM;
    }

    return CM_ERR_INTERNAL;
}

static CmResult cm_ir_dump_term(CmStrBuf *out, const CmIrTerm *term) {
    if (!cm_sb_append(out, "    ")) {
        return CM_ERR_OOM;
    }

    switch (term->kind) {
    case CM_IR_TERM_JUMP:
        if (!term->as.jump.target) {
            return CM_ERR_INTERNAL;
        }
        return cm_sb_appendf(out, "jump %s\n", term->as.jump.target) ? CM_OK : CM_ERR_OOM;

    case CM_IR_TERM_BRANCH:
        if (!term->as.branch.nonzero || !term->as.branch.zero) {
            return CM_ERR_INTERNAL;
        }
        if (!cm_sb_append(out, "branch ")) {
            return CM_ERR_OOM;
        }
        {
            CmResult rc = cm_ir_append_operand(out, term->as.branch.cond);
            if (rc != CM_OK) {
                return rc;
            }
        }
        return cm_sb_appendf(out, " ? %s : %s\n",
                             term->as.branch.nonzero, term->as.branch.zero)
                   ? CM_OK
                   : CM_ERR_OOM;

    case CM_IR_TERM_RETURN:
        if (!term->as.ret.has_value) {
            return cm_sb_append(out, "return\n") ? CM_OK : CM_ERR_OOM;
        }
        if (!cm_sb_append(out, "return ")) {
            return CM_ERR_OOM;
        }
        {
            CmResult rc = cm_ir_append_operand(out, term->as.ret.value);
            if (rc != CM_OK) {
                return rc;
            }
        }
        return cm_sb_append_char(out, '\n') ? CM_OK : CM_ERR_OOM;
    }

    return CM_ERR_INTERNAL;
}

CmResult cm_ir_dump(const CmIrModule *mod, CmStrBuf *out) {
    if (!mod || !out) {
        return CM_ERR_INTERNAL;
    }
    if (out->failed) {
        return CM_ERR_OOM;
    }
    if (mod->function_count > 0u && !mod->functions) {
        return CM_ERR_INTERNAL;
    }
    if (mod->function_count == 0u) {
        return cm_sb_append_char(out, '\n') ? CM_OK : CM_ERR_OOM;
    }

    for (size_t i = 0u; i < mod->function_count; i++) {
        const CmIrFunction *fn = &mod->functions[i];
        const char *ret_str = cm_ir_category_str(fn->result);
        if (!fn->name || !ret_str) {
            return CM_ERR_INTERNAL;
        }
        if ((fn->param_count > 0u && !fn->parameters) ||
            (fn->slot_count > 0u && !fn->slots) ||
            (fn->block_count > 0u && !fn->blocks)) {
            return CM_ERR_INTERNAL;
        }

        if (!cm_sb_appendf(out, "function #%" PRId32 " %s(", fn->identity, fn->name)) {
            return CM_ERR_OOM;
        }
        for (size_t p = 0u; p < fn->param_count; p++) {
            if (p > 0u && !cm_sb_append(out, ", ")) {
                return CM_ERR_OOM;
            }
            if (cm_ir_append_slot(out, fn->parameters[p]) != CM_OK ||
                !cm_sb_append(out, ":int")) {
                return CM_ERR_OOM;
            }
        }
        if (!cm_sb_appendf(out, ") -> %s\n", ret_str)) {
            return CM_ERR_OOM;
        }

        for (size_t s = 0u; s < fn->slot_count; s++) {
            const CmIrSlot *slot = &fn->slots[s];
            const char *kind_str = cm_ir_slot_kind_str(slot->kind);
            if (!kind_str || !slot->name) {
                return CM_ERR_INTERNAL;
            }
            if (!cm_sb_appendf(out, "  %s ", kind_str)) {
                return CM_ERR_OOM;
            }
            if (cm_ir_append_slot(out, slot->identity) != CM_OK ||
                !cm_sb_appendf(out, " %s:int\n", slot->name)) {
                return CM_ERR_OOM;
            }
        }

        for (size_t b = 0u; b < fn->block_count; b++) {
            const CmIrBlock *blk = &fn->blocks[b];
            if (!blk->label || !blk->has_terminator) {
                return CM_ERR_INTERNAL;
            }
            if (blk->inst_count > 0u && !blk->instructions) {
                return CM_ERR_INTERNAL;
            }
            if (!cm_sb_appendf(out, "  %s:\n", blk->label)) {
                return CM_ERR_OOM;
            }
            for (size_t k = 0u; k < blk->inst_count; k++) {
                CmResult rc = cm_ir_dump_inst(out, &blk->instructions[k]);
                if (rc != CM_OK) {
                    return rc;
                }
            }
            CmResult rc = cm_ir_dump_term(out, &blk->terminator);
            if (rc != CM_OK) {
                return rc;
            }
        }

        if (!cm_sb_append(out, "end\n")) {
            return CM_ERR_OOM;
        }
    }

    return CM_OK;
}

void cm_ir_destroy(CmIrModule *mod) {
    if (!mod) {
        return;
    }
    cm_arena_destroy(&mod->arena);
    memset(mod, 0, sizeof(*mod));
}
