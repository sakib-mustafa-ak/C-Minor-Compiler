#ifndef CMINOR_LEXER_H
#define CMINOR_LEXER_H

#include "common.h"
#include "diagnostics.h"
#include "source.h"
#include "strbuf.h"
#include "tokens.h"

CmResult cm_lex(const CmSource *src, CmTokenList *out, CmDiagList *diags);
CmResult cm_tokens_dump(const CmTokenList *tokens, CmStrBuf *out);
void cm_tokens_destroy(CmTokenList *tokens);

#endif /* CMINOR_LEXER_H */
