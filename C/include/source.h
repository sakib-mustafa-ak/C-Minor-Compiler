#ifndef CMINOR_SOURCE_H
#define CMINOR_SOURCE_H

#include "common.h"
#include "diagnostics.h"

typedef struct CmSource {
    char *path;
    char *data;
    size_t len;
} CmSource;

CmResult cm_source_load_file(const char *path, CmSource *out, CmDiagList *diags);
CmResult cm_source_from_memory(const char *path, const char *data, size_t len, CmSource *out, CmDiagList *diags);
void cm_source_destroy(CmSource *src);

#endif /* CMINOR_SOURCE_H */
