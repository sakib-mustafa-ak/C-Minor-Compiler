#ifndef CMINOR_STRBUF_H
#define CMINOR_STRBUF_H

#include "common.h"
#include <stdarg.h>

typedef struct CmStrBuf {
    char *data;
    size_t len;
    size_t cap;
    bool failed;
} CmStrBuf;

void cm_sb_init(CmStrBuf *sb);
bool cm_sb_append(CmStrBuf *sb, const char *s);
bool cm_sb_append_n(CmStrBuf *sb, const char *s, size_t n);
bool cm_sb_append_char(CmStrBuf *sb, char c);
bool cm_sb_vappendf(CmStrBuf *sb, const char *fmt, va_list ap);
bool cm_sb_appendf(CmStrBuf *sb, const char *fmt, ...);
const char *cm_sb_cstr(const CmStrBuf *sb);
char *cm_sb_take(CmStrBuf *sb);
void cm_sb_destroy(CmStrBuf *sb);

#endif /* CMINOR_STRBUF_H */
