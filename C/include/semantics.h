#ifndef CMINOR_SEMANTICS_H
#define CMINOR_SEMANTICS_H

#include "ast.h"
#include "common.h"
#include "diagnostics.h"
#include "strbuf.h"
#include "symbols.h"

CmResult cm_analyze(const CmAstProgram *prog, CmSemanticModel *out, CmDiagList *diags);
CmResult cm_symbols_dump(const CmSemanticModel *model, CmStrBuf *out);
void cm_semantics_destroy(CmSemanticModel *model);

#endif /* CMINOR_SEMANTICS_H */
