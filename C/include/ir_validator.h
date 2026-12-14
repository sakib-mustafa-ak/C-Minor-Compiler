#ifndef CMINOR_IR_VALIDATOR_H
#define CMINOR_IR_VALIDATOR_H

#include "common.h"
#include "diagnostics.h"
#include "ir.h"

CmResult cm_ir_validate(const CmIrModule *mod, CmDiagList *diags);

#endif /* CMINOR_IR_VALIDATOR_H */
