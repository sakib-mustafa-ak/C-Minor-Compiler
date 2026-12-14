#ifndef CMINOR_IR_GENERATOR_H
#define CMINOR_IR_GENERATOR_H

#include "common.h"
#include "diagnostics.h"
#include "ir.h"
#include "symbols.h"

CmResult cm_ir_generate(const CmSemanticModel *model, CmIrModule *out, CmDiagList *diags);

#endif /* CMINOR_IR_GENERATOR_H */
