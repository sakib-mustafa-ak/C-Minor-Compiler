#ifndef CMINOR_TOOLCHAIN_H
#define CMINOR_TOOLCHAIN_H

#include "common.h"
#include "diagnostics.h"
#include "strbuf.h"

CmResult cm_llvm_version(CmStrBuf *out, CmDiagList *diags);
CmResult cm_write_text_atomic(const char *text, size_t len, const char *dest_path, CmDiagList *diags);
CmResult cm_emit_assembly(const char *backend_ir, size_t len, const char *dest_path, CmDiagList *diags);

#endif /* CMINOR_TOOLCHAIN_H */
