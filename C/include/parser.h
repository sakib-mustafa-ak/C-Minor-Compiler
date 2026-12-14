#ifndef CMINOR_PARSER_H
#define CMINOR_PARSER_H

#include "ast.h"
#include "common.h"
#include "diagnostics.h"
#include "strbuf.h"
#include "tokens.h"

CmResult cm_parse(const CmTokenList *tokens, CmAstProgram *out, CmDiagList *diags);
CmResult cm_ast_dump(const CmAstProgram *prog, CmStrBuf *out);
void cm_ast_destroy(CmAstProgram *prog);

#endif /* CMINOR_PARSER_H */
