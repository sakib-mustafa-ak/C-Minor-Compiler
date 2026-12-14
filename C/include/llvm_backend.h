#ifndef CMINOR_LLVM_BACKEND_H
#define CMINOR_LLVM_BACKEND_H

#include "common.h"
#include "diagnostics.h"
#include "ir.h"
#include "strbuf.h"

CmResult cm_llvm_emit(const CmIrModule *mod, CmStrBuf *out, CmDiagList *diags);

#endif /* CMINOR_LLVM_BACKEND_H */
