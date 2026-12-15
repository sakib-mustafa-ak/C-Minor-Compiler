#include "common.h"
#include "arena.h"
#include "strbuf.h"
#include "diagnostics.h"
#include "source.h"
#include "tokens.h"
#include "lexer.h"
#include "ast.h"
#include "parser.h"
#include "symbols.h"
#include "semantics.h"
#include "ir.h"
#include "ir_generator.h"
#include "ir_validator.h"
#include "llvm_backend.h"
#include "toolchain.h"
#include "driver.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void test_common_checked_math(void) {
    size_t out = 0u;
    assert(CM_MAX_SOURCE_BYTES == 1048576u);
    assert(CM_MAX_NESTING == 128u);
    assert(CM_MAX_PARAMS == 6u);
    assert(CM_TOOL_TIMEOUT_SEC == 15);
    assert(strcmp(CM_TARGET_TRIPLE, "x86_64-pc-linux-gnu") == 0);
    assert(strcmp(CM_VERSION, "cminorcc 2.0.0-c17 (C Minor SRS 1.0)") == 0);

    assert(cm_checked_add(10u, 20u, &out) && out == 30u);
    assert(cm_checked_add(SIZE_MAX, 0u, &out) && out == SIZE_MAX);
    assert(!cm_checked_add(SIZE_MAX, 1u, &out));
    assert(!cm_checked_add(SIZE_MAX / 2u + 1u, SIZE_MAX / 2u + 1u, &out));

    assert(cm_checked_mul(0u, SIZE_MAX, &out) && out == 0u);
    assert(cm_checked_mul(SIZE_MAX, 0u, &out) && out == 0u);
    assert(cm_checked_mul(100u, 200u, &out) && out == 20000u);
    assert(!cm_checked_mul(SIZE_MAX, 2u, &out));
    assert(!cm_checked_mul((size_t)1u << (sizeof(size_t) * 4u),
                           (size_t)1u << (sizeof(size_t) * 4u), &out));
}

static void test_arena(void) {
    CmArena arena;
    cm_arena_init(&arena, 128u); /* must clamp up to CM_ARENA_MIN_CHUNK_SIZE */
    assert(arena.default_chunk_size == CM_ARENA_MIN_CHUNK_SIZE);

    size_t sizes[] = {1u, 3u, 7u, 17u, 65u, 1024u, 4096u, 9000u};
    for (size_t i = 0u; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        unsigned char *p = cm_arena_alloc(&arena, sizes[i]);
        assert(p != NULL);
        assert(((uintptr_t)p % CM_ARENA_ALIGN) == 0u);
        memset(p, (int)(0xA0u + i), sizes[i]);
    }

    int *zeros = cm_arena_calloc(&arena, 64u, sizeof(int));
    assert(zeros != NULL);
    assert(((uintptr_t)zeros % CM_ARENA_ALIGN) == 0u);
    for (size_t i = 0u; i < 64u; i++) {
        assert(zeros[i] == 0);
    }

    assert(cm_arena_alloc(&arena, 0u) != NULL);
    assert(cm_arena_calloc(&arena, SIZE_MAX, 2u) == NULL);
    assert(cm_arena_alloc_array(&arena, SIZE_MAX, sizeof(int)) == NULL);
    assert(cm_arena_alloc(&arena, SIZE_MAX) == NULL);

    const char non_nul[5] = {'h', 'e', 'l', 'l', 'o'};
    char *s1 = cm_arena_strndup(&arena, non_nul, 5u);
    assert(s1 != NULL && strcmp(s1, "hello") == 0);
    char *s2 = cm_arena_strndup(&arena, "abc", 10u);
    assert(s2 != NULL && strcmp(s2, "abc") == 0);
    char *s3 = cm_arena_strdup(&arena, "cminorcc");
    assert(s3 != NULL && strcmp(s3, "cminorcc") == 0);
    assert(cm_arena_strndup(&arena, NULL, 3u) == NULL);
    assert(cm_arena_strdup(&arena, NULL) == NULL);

    cm_arena_destroy(&arena);
    cm_arena_destroy(&arena); /* idempotent */

    /* Zero-initialized arena without explicit init */
    CmArena zero_arena = {0};
    char *s4 = cm_arena_strdup(&zero_arena, "lazy-init");
    assert(s4 != NULL && strcmp(s4, "lazy-init") == 0);
    cm_arena_destroy(&zero_arena);
}

static void test_strbuf(void) {
    CmStrBuf sb;
    cm_sb_init(&sb);
    assert(strcmp(cm_sb_cstr(&sb), "") == 0);

    char *empty = cm_sb_take(&sb);
    assert(empty != NULL && strcmp(empty, "") == 0);
    free(empty);

    assert(cm_sb_append(&sb, "alpha"));
    assert(cm_sb_append_char(&sb, ':'));
    assert(cm_sb_append_n(&sb, "beta-ignored", 4u));
    assert(cm_sb_appendf(&sb, "=%d/%s", 42, "ok"));
    assert(strcmp(cm_sb_cstr(&sb), "alpha:beta=42/ok") == 0);

    /* Force several capacity doublings */
    for (int i = 0; i < 300; i++) {
        assert(cm_sb_appendf(&sb, " item_%03d", i));
    }
    assert(sb.len > 2500u);

    char *taken = cm_sb_take(&sb);
    assert(taken != NULL);
    assert(strncmp(taken, "alpha:beta=42/ok item_000", 25u) == 0);
    assert(sb.data == NULL && sb.len == 0u && sb.cap == 0u);
    free(taken);

    cm_sb_destroy(&sb);
    cm_sb_destroy(&sb);
}

static void test_diagnostics(void) {
    CmDiagList diags;
    cm_diags_init(&diags);
    assert(cm_diags_count(&diags) == 0u);

    /* Verify all 15 diagnostic code names */
    assert(strcmp(cm_diag_code_name(CM_DIAG_LEXICAL_ERROR), "LEXICAL_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_SYNTAX_ERROR), "SYNTAX_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_NAME_ERROR), "NAME_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_TYPE_ERROR), "TYPE_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_CALL_ERROR), "CALL_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_RETURN_ERROR), "RETURN_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_CONTROL_FLOW_ERROR), "CONTROL_FLOW_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_UNSUPPORTED_FEATURE), "UNSUPPORTED_FEATURE") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_UNSUPPORTED_PREPROCESSING_DIRECTIVE),
                  "UNSUPPORTED_PREPROCESSING_DIRECTIVE") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_UNSUPPORTED_LINE_SPLICING),
                  "UNSUPPORTED_LINE_SPLICING") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_LIMIT_ERROR), "LIMIT_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_IO_ERROR), "IO_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_BACKEND_ERROR), "BACKEND_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_COMMAND_ERROR), "COMMAND_ERROR") == 0);
    assert(strcmp(cm_diag_code_name(CM_DIAG_INTERNAL_ERROR), "INTERNAL_ERROR") == 0);

    /* Lifetime independence test */
    char *dyn_path = malloc(16u);
    char *dyn_msg = malloc(32u);
    assert(dyn_path && dyn_msg);
    strcpy(dyn_path, "sample.cm");
    strcpy(dyn_msg, "unexpected token");

    CmSpan s1 = {dyn_path, {0u, 3u, 7u}, {1u, 3u, 8u}};
    CmSpan s2 = {dyn_path, {2u, 3u, 9u}, {5u, 3u, 12u}};
    CmSpan joined = cm_span_through(s1, s2);
    assert(joined.start.line == 3u && joined.start.column == 7u);
    assert(joined.end.line == 3u && joined.end.column == 12u);

    assert(cm_diags_add(&diags, CM_DIAG_SYNTAX_ERROR, joined, dyn_msg));
    free(dyn_path);
    free(dyn_msg);

    assert(cm_diags_add_simple(&diags, CM_DIAG_IO_ERROR, "missing.cm", "No such file"));
    assert(cm_diags_add_simple(&diags, CM_DIAG_BACKEND_ERROR, NULL, "llc failed"));
    assert(cm_diags_count(&diags) == 3u);

    CmStrBuf out;
    cm_sb_init(&out);
    assert(cm_diags_format(&diags, &out));
    const char *expected =
        "sample.cm:3:7: error [SYNTAX_ERROR]: unexpected token\n"
        "missing.cm: error [IO_ERROR]: No such file\n"
        "cminorcc: error [BACKEND_ERROR]: llc failed\n";
    assert(strcmp(cm_sb_cstr(&out), expected) == 0);

    cm_sb_destroy(&out);
    cm_diags_destroy(&diags);
}

static void write_exact_file(const char *path, const char *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    if (len > 0u) {
        assert(fwrite(data, 1u, len, fp) == len);
    }
    assert(fclose(fp) == 0);
}

static void test_source(void) {
    CmDiagList diags;
    CmSource src;

    /* 1. From memory: valid + embedded NUL */
    cm_diags_init(&diags);
    const char mem_data[] = {'i', 'n', 't', '\0', 'x'};
    assert(cm_source_from_memory("mem.cm", mem_data, sizeof(mem_data), &src, &diags) == CM_OK);
    assert(src.len == sizeof(mem_data));
    assert(strcmp(src.path, "mem.cm") == 0);
    assert(memcmp(src.data, mem_data, sizeof(mem_data)) == 0);
    assert(src.data[src.len] == '\0');
    cm_source_destroy(&src);
    assert(cm_diags_count(&diags) == 0u);
    cm_diags_destroy(&diags);

    /* 2. From memory: exact CM_MAX_SOURCE_BYTES succeeds */
    char *big = malloc(CM_MAX_SOURCE_BYTES + 1u);
    assert(big != NULL);
    memset(big, ' ', CM_MAX_SOURCE_BYTES + 1u);

    cm_diags_init(&diags);
    assert(cm_source_from_memory("exact.cm", big, CM_MAX_SOURCE_BYTES, &src, &diags) == CM_OK);
    assert(src.len == CM_MAX_SOURCE_BYTES);
    cm_source_destroy(&src);
    assert(cm_diags_count(&diags) == 0u);
    cm_diags_destroy(&diags);

    /* 3. From memory: CM_MAX_SOURCE_BYTES + 1 rejected with LIMIT_ERROR at 1:1 */
    cm_diags_init(&diags);
    assert(cm_source_from_memory("over.cm", big, CM_MAX_SOURCE_BYTES + 1u, &src, &diags) == CM_ERR_LIMIT);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == CM_DIAG_LIMIT_ERROR);
    assert(diags.items[0].has_span);
    assert(diags.items[0].span.start.line == 1u && diags.items[0].span.start.column == 1u);
    cm_diags_destroy(&diags);

    /* 4. File tests in temporary directory */
    char dir_tmpl[] = "/tmp/cminor-foundation-XXXXXX";
    char *tmpdir = mkdtemp(dir_tmpl);
    assert(tmpdir != NULL);

    char file_ok[256];
    char file_over[256];
    char file_missing[256];
    char fifo_path[256];
    snprintf(file_ok, sizeof(file_ok), "%s/ok.cm", tmpdir);
    snprintf(file_over, sizeof(file_over), "%s/over.cm", tmpdir);
    snprintf(file_missing, sizeof(file_missing), "%s/missing.cm", tmpdir);
    snprintf(fifo_path, sizeof(fifo_path), "%s/pipe.cm", tmpdir);

    const char *sample = "int main(void) { return 0; }\n";
    write_exact_file(file_ok, sample, strlen(sample));
    write_exact_file(file_over, big, CM_MAX_SOURCE_BYTES + 1u);
    assert(mkfifo(fifo_path, 0600) == 0);
    free(big);

    /* Valid file */
    cm_diags_init(&diags);
    assert(cm_source_load_file(file_ok, &src, &diags) == CM_OK);
    assert(src.len == strlen(sample));
    assert(strcmp(src.data, sample) == 0);
    cm_source_destroy(&src);
    cm_diags_destroy(&diags);

    /* Oversized file */
    cm_diags_init(&diags);
    assert(cm_source_load_file(file_over, &src, &diags) == CM_ERR_LIMIT);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == CM_DIAG_LIMIT_ERROR);
    assert(diags.items[0].has_span);
    assert(diags.items[0].span.start.line == 1u && diags.items[0].span.start.column == 1u);
    cm_diags_destroy(&diags);

    /* Missing file */
    cm_diags_init(&diags);
    assert(cm_source_load_file(file_missing, &src, &diags) == CM_ERR_IO);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == CM_DIAG_IO_ERROR);
    cm_diags_destroy(&diags);

    /* Directory rejected */
    cm_diags_init(&diags);
    assert(cm_source_load_file(tmpdir, &src, &diags) == CM_ERR_IO);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == CM_DIAG_IO_ERROR);
    cm_diags_destroy(&diags);

    /* FIFO rejected immediately without blocking */
    cm_diags_init(&diags);
    assert(cm_source_load_file(fifo_path, &src, &diags) == CM_ERR_IO);
    assert(cm_diags_count(&diags) == 1u);
    assert(diags.items[0].code == CM_DIAG_IO_ERROR);
    cm_diags_destroy(&diags);

    unlink(file_ok);
    unlink(file_over);
    unlink(fifo_path);
    rmdir(tmpdir);
}

int main(void) {
    test_common_checked_math();
    test_arena();
    test_strbuf();
    test_diagnostics();
    test_source();
    puts("foundation tests: ALL PASSED");
    return 0;
}
