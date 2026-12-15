#include "llvm_backend.h"

#include <inttypes.h>
#include <stdint.h>
#include <string.h>

static CmResult cm_llvm_fail(CmDiagList *diags, CmResult err, const char *msg) {
    if (diags) {
        (void)cm_diags_add_simple(diags, CM_DIAG_INTERNAL_ERROR, NULL, msg);
    }
    return err;
}

static CmResult cm_llvm_oom(CmDiagList *diags) {
    return cm_llvm_fail(diags, CM_ERR_OOM, "out of memory while emitting LLVM IR");
}

static const char *cm_llvm_type_str(CmCategory cat) {
    switch (cat) {
    case CM_CAT_INT:
        return "i32";
    case CM_CAT_VOID:
        return "void";
    }
    return NULL;
}

static const char *cm_llvm_arith_op(CmIrBinaryOp op) {
    switch (op) {
    case CM_IR_BINOP_ADD:
        return "add";
    case CM_IR_BINOP_SUB:
        return "sub";
    case CM_IR_BINOP_MUL:
        return "mul";
    case CM_IR_BINOP_DIV:
        return "sdiv";
    case CM_IR_BINOP_MOD:
        return "srem";
    default:
        return NULL;
    }
}

static const char *cm_llvm_cmp_pred(CmIrBinaryOp op) {
    switch (op) {
    case CM_IR_BINOP_LT:
        return "slt";
    case CM_IR_BINOP_LE:
        return "sle";
    case CM_IR_BINOP_GT:
        return "sgt";
    case CM_IR_BINOP_GE:
        return "sge";
    case CM_IR_BINOP_EQ:
        return "eq";
    case CM_IR_BINOP_NE:
        return "ne";
    default:
        return NULL;
    }
}

static const CmIrFunction *cm_llvm_find_function(const CmIrModule *mod, int32_t function_id) {
    for (size_t i = 0u; i < mod->function_count; i++) {
        if (mod->functions[i].identity == function_id) {
            return &mod->functions[i];
        }
    }
    return NULL;
}

static bool cm_llvm_append_global_name(CmStrBuf *out, const CmIrFunction *fn) {
    if (strcmp(fn->name, "main") == 0) {
        return cm_sb_append(out, "@main");
    }
    return cm_sb_appendf(out, "@cm.fn.%" PRId32, fn->identity);
}

static CmResult cm_llvm_append_slot(CmStrBuf *out, int32_t slot, CmDiagList *diags) {
    if (slot > 0) {
        return cm_sb_appendf(out, "%%slot.%" PRId32, slot) ? CM_OK : cm_llvm_oom(diags);
    }
    if (slot < 0) {
        uint32_t mag = (uint32_t)0 - (uint32_t)slot;
        return cm_sb_appendf(out, "%%merge.%" PRIu32, mag) ? CM_OK : cm_llvm_oom(diags);
    }
    return cm_llvm_fail(diags, CM_ERR_INTERNAL, "invalid IR slot identity 0");
}

static CmResult cm_llvm_append_operand(CmStrBuf *out, CmIrOperand op, CmDiagList *diags) {
    switch (op.kind) {
    case CM_IR_OP_CONSTANT:
        return cm_sb_appendf(out, "%" PRId32, op.as.constant) ? CM_OK : cm_llvm_oom(diags);
    case CM_IR_OP_TEMP:
        return cm_sb_appendf(out, "%%t%" PRIu32, op.as.temp_id) ? CM_OK : cm_llvm_oom(diags);
    }
    return cm_llvm_fail(diags, CM_ERR_INTERNAL, "unknown IR operand kind");
}

static CmResult cm_llvm_emit_cmp(CmStrBuf *out,
                                 uint32_t *pred_counter,
                                 const char *pred,
                                 CmIrOperand lhs,
                                 bool rhs_zero,
                                 CmIrOperand rhs,
                                 bool has_result,
                                 uint32_t result_temp,
                                 CmDiagList *diags) {
    if (*pred_counter == UINT32_MAX) {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "LLVM predicate counter overflow");
    }
    (*pred_counter)++;
    uint32_t pred_id = *pred_counter;

    if (!cm_sb_appendf(out, "  %%pred.%" PRIu32 " = icmp %s i32 ", pred_id, pred)) {
        return cm_llvm_oom(diags);
    }
    CmResult rc = cm_llvm_append_operand(out, lhs, diags);
    if (rc != CM_OK) {
        return rc;
    }
    if (!cm_sb_append(out, ", ")) {
        return cm_llvm_oom(diags);
    }
    if (rhs_zero) {
        if (!cm_sb_append(out, "0\n")) {
            return cm_llvm_oom(diags);
        }
    } else {
        rc = cm_llvm_append_operand(out, rhs, diags);
        if (rc != CM_OK) {
            return rc;
        }
        if (!cm_sb_append_char(out, '\n')) {
            return cm_llvm_oom(diags);
        }
    }

    if (has_result) {
        if (!cm_sb_appendf(out, "  %%t%" PRIu32 " = zext i1 %%pred.%" PRIu32 " to i32\n",
                           result_temp, pred_id)) {
            return cm_llvm_oom(diags);
        }
    }
    return CM_OK;
}

static CmResult cm_llvm_emit_inst(const CmIrModule *mod,
                                  const CmIrInst *inst,
                                  CmStrBuf *out,
                                  uint32_t *pred_counter,
                                  CmDiagList *diags) {
    CmIrOperand dummy = {0};

    switch (inst->kind) {
    case CM_IR_INST_READ: {
        if (!cm_sb_appendf(out, "  %%t%" PRIu32 " = load i32, ptr ",
                           inst->as.read.result_temp)) {
            return cm_llvm_oom(diags);
        }
        CmResult rc = cm_llvm_append_slot(out, inst->as.read.slot, diags);
        if (rc != CM_OK) {
            return rc;
        }
        return cm_sb_append(out, ", align 4\n") ? CM_OK : cm_llvm_oom(diags);
    }
    case CM_IR_INST_WRITE: {
        if (!cm_sb_append(out, "  store i32 ")) {
            return cm_llvm_oom(diags);
        }
        CmResult rc = cm_llvm_append_operand(out, inst->as.write.value, diags);
        if (rc != CM_OK) {
            return rc;
        }
        if (!cm_sb_append(out, ", ptr ")) {
            return cm_llvm_oom(diags);
        }
        rc = cm_llvm_append_slot(out, inst->as.write.slot, diags);
        if (rc != CM_OK) {
            return rc;
        }
        return cm_sb_append(out, ", align 4\n") ? CM_OK : cm_llvm_oom(diags);
    }
    case CM_IR_INST_UNARY: {
        switch (inst->as.unary.op) {
        case CM_IR_UNOP_PLUS:
        case CM_IR_UNOP_MINUS: {
            const char *opcode = (inst->as.unary.op == CM_IR_UNOP_PLUS) ? "add" : "sub";
            if (!cm_sb_appendf(out, "  %%t%" PRIu32 " = %s i32 0, ",
                               inst->as.unary.result_temp, opcode)) {
                return cm_llvm_oom(diags);
            }
            CmResult rc = cm_llvm_append_operand(out, inst->as.unary.operand, diags);
            if (rc != CM_OK) {
                return rc;
            }
            return cm_sb_append_char(out, '\n') ? CM_OK : cm_llvm_oom(diags);
        }
        case CM_IR_UNOP_NOT:
            return cm_llvm_emit_cmp(out, pred_counter, "eq", inst->as.unary.operand,
                                    true, dummy, true, inst->as.unary.result_temp, diags);
        case CM_IR_UNOP_TRUTH:
            return cm_llvm_emit_cmp(out, pred_counter, "ne", inst->as.unary.operand,
                                    true, dummy, true, inst->as.unary.result_temp, diags);
        }
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "unknown IR unary operator");
    }
    case CM_IR_INST_BINARY: {
        const char *arith = cm_llvm_arith_op(inst->as.binary.op);
        if (arith) {
            if (!cm_sb_appendf(out, "  %%t%" PRIu32 " = %s i32 ",
                               inst->as.binary.result_temp, arith)) {
                return cm_llvm_oom(diags);
            }
            CmResult rc = cm_llvm_append_operand(out, inst->as.binary.left, diags);
            if (rc != CM_OK) {
                return rc;
            }
            if (!cm_sb_append(out, ", ")) {
                return cm_llvm_oom(diags);
            }
            rc = cm_llvm_append_operand(out, inst->as.binary.right, diags);
            if (rc != CM_OK) {
                return rc;
            }
            return cm_sb_append_char(out, '\n') ? CM_OK : cm_llvm_oom(diags);
        }
        const char *pred = cm_llvm_cmp_pred(inst->as.binary.op);
        if (pred) {
            return cm_llvm_emit_cmp(out, pred_counter, pred, inst->as.binary.left,
                                    false, inst->as.binary.right, true,
                                    inst->as.binary.result_temp, diags);
        }
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "unknown IR binary operator");
    }
    case CM_IR_INST_CALL: {
        const CmIrFunction *callee = cm_llvm_find_function(mod, inst->as.call.function_id);
        if (!callee) {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR call references unknown function");
        }
        const char *ret_ty = cm_llvm_type_str(callee->result);
        if (!ret_ty) {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "invalid callee return category");
        }
        if (callee->result == CM_CAT_VOID && inst->as.call.has_result) {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "void IR call cannot produce a temporary");
        }
        if (inst->as.call.arg_count > 0u && !inst->as.call.args) {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR call has NULL argument array");
        }
        if (!cm_sb_append(out, "  ")) {
            return cm_llvm_oom(diags);
        }
        if (inst->as.call.has_result) {
            if (!cm_sb_appendf(out, "%%t%" PRIu32 " = ", inst->as.call.result_temp)) {
                return cm_llvm_oom(diags);
            }
        }
        if (!cm_sb_appendf(out, "call %s ", ret_ty) ||
            !cm_llvm_append_global_name(out, callee) ||
            !cm_sb_append_char(out, '(')) {
            return cm_llvm_oom(diags);
        }
        for (size_t i = 0u; i < inst->as.call.arg_count; i++) {
            if (i > 0u && !cm_sb_append(out, ", ")) {
                return cm_llvm_oom(diags);
            }
            if (!cm_sb_append(out, "i32 ")) {
                return cm_llvm_oom(diags);
            }
            CmResult rc = cm_llvm_append_operand(out, inst->as.call.args[i], diags);
            if (rc != CM_OK) {
                return rc;
            }
        }
        return cm_sb_append(out, ")\n") ? CM_OK : cm_llvm_oom(diags);
    }
    }
    return cm_llvm_fail(diags, CM_ERR_INTERNAL, "unknown IR instruction kind");
}

static CmResult cm_llvm_emit_term(const CmIrFunction *fn,
                                  const CmIrTerm *term,
                                  CmStrBuf *out,
                                  uint32_t *pred_counter,
                                  CmDiagList *diags) {
    CmIrOperand dummy = {0};

    switch (term->kind) {
    case CM_IR_TERM_JUMP:
        if (!term->as.jump.target || term->as.jump.target[0] == '\0') {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR jump terminator has empty target");
        }
        return cm_sb_appendf(out, "  br label %%%s\n", term->as.jump.target)
                   ? CM_OK
                   : cm_llvm_oom(diags);
    case CM_IR_TERM_BRANCH: {
        if (!term->as.branch.nonzero || term->as.branch.nonzero[0] == '\0' ||
            !term->as.branch.zero || term->as.branch.zero[0] == '\0') {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR branch terminator has empty target");
        }
        CmResult rc = cm_llvm_emit_cmp(out, pred_counter, "ne", term->as.branch.cond,
                                       true, dummy, false, 0u, diags);
        if (rc != CM_OK) {
            return rc;
        }
        return cm_sb_appendf(out, "  br i1 %%pred.%" PRIu32 ", label %%%s, label %%%s\n",
                             *pred_counter, term->as.branch.nonzero, term->as.branch.zero)
                   ? CM_OK
                   : cm_llvm_oom(diags);
    }
    case CM_IR_TERM_RETURN:
        if (fn->result == CM_CAT_VOID) {
            if (term->as.ret.has_value) {
                return cm_llvm_fail(diags, CM_ERR_INTERNAL, "void IR function cannot return a value");
            }
            return cm_sb_append(out, "  ret void\n") ? CM_OK : cm_llvm_oom(diags);
        }
        if (!term->as.ret.has_value) {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "int IR function must return a value");
        }
        if (!cm_sb_append(out, "  ret i32 ")) {
            return cm_llvm_oom(diags);
        }
        CmResult rc = cm_llvm_append_operand(out, term->as.ret.value, diags);
        if (rc != CM_OK) {
            return rc;
        }
        return cm_sb_append_char(out, '\n') ? CM_OK : cm_llvm_oom(diags);
    }
    return cm_llvm_fail(diags, CM_ERR_INTERNAL, "unknown IR terminator kind");
}

static CmResult cm_llvm_emit_block(const CmIrModule *mod,
                                   const CmIrFunction *fn,
                                   const CmIrBlock *block,
                                   bool is_entry,
                                   CmStrBuf *out,
                                   uint32_t *pred_counter,
                                   CmDiagList *diags) {
    if (!block->has_terminator) {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR basic block missing terminator");
    }
    if (block->inst_count > 0u && !block->instructions) {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR block has NULL instruction array");
    }
    if (!cm_sb_appendf(out, "%s:\n", block->label)) {
        return cm_llvm_oom(diags);
    }

    if (is_entry) {
        for (size_t i = 0u; i < fn->slot_count; i++) {
            if (!cm_sb_append(out, "  ")) {
                return cm_llvm_oom(diags);
            }
            CmResult rc = cm_llvm_append_slot(out, fn->slots[i].identity, diags);
            if (rc != CM_OK) {
                return rc;
            }
            if (!cm_sb_append(out, " = alloca i32, align 4\n")) {
                return cm_llvm_oom(diags);
            }
        }
        for (size_t i = 0u; i < fn->param_count; i++) {
            int32_t param_id = fn->parameters[i];
            if (!cm_sb_appendf(out, "  store i32 %%arg.%" PRId32 ", ptr ", param_id)) {
                return cm_llvm_oom(diags);
            }
            CmResult rc = cm_llvm_append_slot(out, param_id, diags);
            if (rc != CM_OK) {
                return rc;
            }
            if (!cm_sb_append(out, ", align 4\n")) {
                return cm_llvm_oom(diags);
            }
        }
    }

    for (size_t i = 0u; i < block->inst_count; i++) {
        CmResult rc = cm_llvm_emit_inst(mod, &block->instructions[i], out, pred_counter, diags);
        if (rc != CM_OK) {
            return rc;
        }
    }

    return cm_llvm_emit_term(fn, &block->terminator, out, pred_counter, diags);
}

static CmResult cm_llvm_emit_function(const CmIrModule *mod,
                                      const CmIrFunction *fn,
                                      CmStrBuf *out,
                                      CmDiagList *diags) {
    if (!fn->name || fn->name[0] == '\0') {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR function missing name");
    }
    if (!fn->entry || fn->entry[0] == '\0') {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR function missing entry block label");
    }
    const char *ret_ty = cm_llvm_type_str(fn->result);
    if (!ret_ty) {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "invalid IR function return category");
    }
    if ((fn->param_count > 0u && !fn->parameters) ||
        (fn->slot_count > 0u && !fn->slots) ||
        (fn->block_count > 0u && !fn->blocks)) {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR function has NULL internal array");
    }

    for (size_t i = 0u; i < fn->block_count; i++) {
        if (!fn->blocks[i].label || fn->blocks[i].label[0] == '\0') {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR basic block missing label");
        }
    }

    const char *linkage = (strcmp(fn->name, "main") == 0) ? "" : "internal ";
    if (!cm_sb_appendf(out, "define %s%s ", linkage, ret_ty) ||
        !cm_llvm_append_global_name(out, fn) ||
        !cm_sb_append_char(out, '(')) {
        return cm_llvm_oom(diags);
    }
    for (size_t i = 0u; i < fn->param_count; i++) {
        if (fn->parameters[i] <= 0) {
            return cm_llvm_fail(diags, CM_ERR_INTERNAL, "invalid IR parameter slot identity");
        }
        if (i > 0u && !cm_sb_append(out, ", ")) {
            return cm_llvm_oom(diags);
        }
        if (!cm_sb_appendf(out, "i32 %%arg.%" PRId32, fn->parameters[i])) {
            return cm_llvm_oom(diags);
        }
    }
    if (!cm_sb_append(out, ") {\n")) {
        return cm_llvm_oom(diags);
    }

    uint32_t pred_counter = 0u;
    size_t entry_count = 0u;

    /* Emit entry block(s) first even if listed out of order in fn->blocks. */
    for (size_t i = 0u; i < fn->block_count; i++) {
        if (strcmp(fn->blocks[i].label, fn->entry) == 0) {
            entry_count++;
            CmResult rc = cm_llvm_emit_block(mod, fn, &fn->blocks[i], true,
                                             out, &pred_counter, diags);
            if (rc != CM_OK) {
                return rc;
            }
        }
    }
    if (entry_count == 0u) {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR function missing entry block");
    }

    for (size_t i = 0u; i < fn->block_count; i++) {
        if (strcmp(fn->blocks[i].label, fn->entry) != 0) {
            CmResult rc = cm_llvm_emit_block(mod, fn, &fn->blocks[i], false,
                                             out, &pred_counter, diags);
            if (rc != CM_OK) {
                return rc;
            }
        }
    }

    return cm_sb_append(out, "}\n") ? CM_OK : cm_llvm_oom(diags);
}

CmResult cm_llvm_emit(const CmIrModule *mod, CmStrBuf *out, CmDiagList *diags) {
    if (!mod || !out) {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "NULL input passed to cm_llvm_emit");
    }
    if (out->failed) {
        return cm_llvm_oom(diags);
    }
    if (mod->function_count > 0u && !mod->functions) {
        return cm_llvm_fail(diags, CM_ERR_INTERNAL, "IR module has NULL function array");
    }

    if (!cm_sb_append(out, "source_filename = \"cminor\"\n") ||
        !cm_sb_appendf(out, "target triple = \"%s\"\n", CM_TARGET_TRIPLE)) {
        return cm_llvm_oom(diags);
    }

    for (size_t i = 0u; i < mod->function_count; i++) {
        if (!cm_sb_append_char(out, '\n')) {
            return cm_llvm_oom(diags);
        }
        CmResult rc = cm_llvm_emit_function(mod, &mod->functions[i], out, diags);
        if (rc != CM_OK) {
            return rc;
        }
    }

    return CM_OK;
}
