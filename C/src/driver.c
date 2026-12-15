#define _XOPEN_SOURCE 700

#include "driver.h"

#include "ast.h"
#include "common.h"
#include "diagnostics.h"
#include "ir.h"
#include "ir_generator.h"
#include "ir_validator.h"
#include "lexer.h"
#include "llvm_backend.h"
#include "parser.h"
#include "semantics.h"
#include "source.h"
#include "strbuf.h"
#include "symbols.h"
#include "toolchain.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef enum CmDriverMode {
    CM_MODE_COMPILE = 0,
    CM_MODE_CHECK,
    CM_MODE_DUMP_TOKENS,
    CM_MODE_DUMP_AST,
    CM_MODE_DUMP_SYMBOLS,
    CM_MODE_DUMP_IR,
    CM_MODE_EMIT_BACKEND_IR,
    CM_MODE_CAPABILITIES,
    CM_MODE_HELP,
    CM_MODE_VERSION
} CmDriverMode;

static int cm_command_error(const char *fmt, const char *arg1, const char *arg2) {
    CmDiagList diags;
    CmStrBuf msg;
    cm_diags_init(&diags);
    cm_sb_init(&msg);

    if (arg1 && arg2) {
        (void)cm_sb_appendf(&msg, fmt, arg1, arg2);
    } else if (arg1) {
        (void)cm_sb_appendf(&msg, fmt, arg1);
    } else {
        (void)cm_sb_append(&msg, fmt);
    }

    if (msg.failed) {
        fputs("cminorcc: error [LIMIT_ERROR]: available memory exhausted\n", stderr);
    } else {
        (void)cm_diags_add_simple(&diags, CM_DIAG_COMMAND_ERROR, NULL, cm_sb_cstr(&msg));
        cm_diags_print_stderr(&diags);
    }

    cm_sb_destroy(&msg);
    cm_diags_destroy(&diags);
    return 2;
}

static bool cm_is_metadata_mode(CmDriverMode mode) {
    return mode == CM_MODE_CAPABILITIES || mode == CM_MODE_HELP || mode == CM_MODE_VERSION;
}

static const char *cm_mode_flag_name(CmDriverMode mode) {
    switch (mode) {
    case CM_MODE_CHECK:
        return "--check";
    case CM_MODE_DUMP_TOKENS:
        return "--dump-tokens";
    case CM_MODE_DUMP_AST:
        return "--dump-ast";
    case CM_MODE_DUMP_SYMBOLS:
        return "--dump-symbols";
    case CM_MODE_DUMP_IR:
        return "--dump-ir";
    case CM_MODE_EMIT_BACKEND_IR:
        return "--emit-backend-ir";
    case CM_MODE_CAPABILITIES:
        return "--capabilities";
    case CM_MODE_HELP:
        return "--help";
    case CM_MODE_VERSION:
        return "--version";
    case CM_MODE_COMPILE:
        return "";
    }
    return "";
}

static const char *cm_mode_action_name(CmDriverMode mode) {
    const char *flag = cm_mode_flag_name(mode);
    if (flag[0] == '-' && flag[1] == '-') {
        return flag + 2;
    }
    return flag;
}

static const char *cm_source_suffix(const char *path) {
    if (!path) {
        return NULL;
    }
    const char *slash = strrchr(path, '/');
    const char *base = slash ? (slash + 1) : path;
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base) {
        return NULL;
    }
    return dot;
}

static bool cm_has_valid_source_extension(const char *path) {
    const char *suffix = cm_source_suffix(path);
    if (!suffix) {
        return false;
    }
    return strcmp(suffix, ".cm") == 0 || strcmp(suffix, ".c") == 0;
}

static bool cm_build_default_asm_path(const char *source_path, CmStrBuf *out) {
    const char *suffix = cm_source_suffix(source_path);
    if (!suffix) {
        return false;
    }
    size_t prefix_len = (size_t)(suffix - source_path);
    return cm_sb_append_n(out, source_path, prefix_len) && cm_sb_append(out, ".s");
}

static bool cm_realpath_like(const char *path, CmStrBuf *out) {
    if (!path || path[0] == '\0') {
        return false;
    }
    char *direct = realpath(path, NULL);
    if (direct) {
        bool ok = cm_sb_append(out, direct);
        free(direct);
        return ok;
    }

    if (path[0] == '/') {
        if (!cm_sb_append_char(out, '/')) {
            return false;
        }
    } else {
        char *cwd = realpath(".", NULL);
        if (!cwd) {
            return false;
        }
        bool ok = cm_sb_append(out, cwd);
        free(cwd);
        if (!ok) {
            return false;
        }
    }

    const char *p = path;
    while (*p != '\0') {
        while (*p == '/') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const char *seg_start = p;
        while (*p != '\0' && *p != '/') {
            p++;
        }
        size_t seg_len = (size_t)(p - seg_start);
        if (seg_len == 1u && seg_start[0] == '.') {
            continue;
        }
        if (seg_len == 2u && seg_start[0] == '.' && seg_start[1] == '.') {
            if (out->len > 1u) {
                while (out->len > 1u && out->data[out->len - 1u] != '/') {
                    out->len--;
                }
                if (out->len > 1u) {
                    out->len--;
                }
                out->data[out->len] = '\0';
            }
            continue;
        }

        if (out->len > 1u && !cm_sb_append_char(out, '/')) {
            return false;
        }
        if (!cm_sb_append_n(out, seg_start, seg_len)) {
            return false;
        }

        char *resolved = realpath(cm_sb_cstr(out), NULL);
        if (resolved) {
            out->len = 0u;
            if (out->data) {
                out->data[0] = '\0';
            }
            bool ok = cm_sb_append(out, resolved);
            free(resolved);
            if (!ok) {
                return false;
            }
        }
    }
    return true;
}

static bool cm_paths_refer_same(const char *a, const char *b) {
    if (!a || !b) {
        return false;
    }
    if (strcmp(a, b) == 0) {
        return true;
    }

    struct stat sa;
    struct stat sb;
    if (stat(a, &sa) == 0 && stat(b, &sb) == 0) {
        if (sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino) {
            return true;
        }
    }

    CmStrBuf ra;
    CmStrBuf rb;
    cm_sb_init(&ra);
    cm_sb_init(&rb);

    bool same = false;
    if (cm_realpath_like(a, &ra) && cm_realpath_like(b, &rb)) {
        same = (strcmp(cm_sb_cstr(&ra), cm_sb_cstr(&rb)) == 0);
    }

    cm_sb_destroy(&ra);
    cm_sb_destroy(&rb);
    return same;
}

static int cm_print_help(void) {
    const char *help_text =
        "usage: cminorcc [-h] [--check | --dump-tokens | --dump-ast |\n"
        "                --dump-symbols | --dump-ir | --emit-backend-ir |\n"
        "                --capabilities | --version]\n"
        "                [--backend BACKEND] [-o PATH] [source]\n\n"
        "Compile C Minor source to GNU x86-64 assembly.\n\n"
        "positional arguments:\n"
        "  source              input .cm or .c file\n\n"
        "options:\n"
        "  -h, --help          show this help message\n"
        "  --check             validate through semantic analysis\n"
        "  --dump-tokens       print tokens and source spans\n"
        "  --dump-ast          print the parsed syntax tree\n"
        "  --dump-symbols      print scopes, declarations and references\n"
        "  --dump-ir           print validated student three-address IR\n"
        "  --emit-backend-ir   emit textual LLVM IR\n"
        "  --capabilities      report supported language and backend\n"
        "  --version           print the compiler version\n"
        "  --backend BACKEND   select the LLVM backend (default: llvm)\n"
        "  -o PATH             write assembly or emitted LLVM IR to PATH\n";
    if (fputs(help_text, stdout) == EOF || fflush(stdout) != 0) {
        fprintf(stderr, "cminorcc: error [IO_ERROR]: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

static int cm_print_version(void) {
    if (printf("%s\n", CM_VERSION) < 0 || fflush(stdout) != 0) {
        fprintf(stderr, "cminorcc: error [IO_ERROR]: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

static int cm_print_capabilities(void) {
    CmDiagList diags;
    CmStrBuf llvm_ver;
    cm_diags_init(&diags);
    cm_sb_init(&llvm_ver);

    if (cm_llvm_version(&llvm_ver, &diags) != CM_OK) {
        cm_diags_print_stderr(&diags);
        cm_sb_destroy(&llvm_ver);
        cm_diags_destroy(&diags);
        return 1;
    }

    int rc = 0;
    if (printf(
            "Language: course C Minor, SRS 1.0\n"
            "Target: %s, System V AMD64 ABI, ELF\n"
            "Backend: llvm (llc), %s\n"
            "Input: one self-contained .cm or .c file; ASCII source; LF or CRLF\n"
            "Supported: signed 32-bit int, void functions, decimal literals 0..2147483647,\n"
            "  locals and nested scopes, prototypes, direct calls and recursion,\n"
            "  assignment, arithmetic, comparisons, short-circuit logic, blocks,\n"
            "  if/else, while, for, break, continue and return\n"
            "Excluded: preprocessing (disabled), source splicing, nondecimal/quoted literals,\n"
            "  other scalar types, arrays, pointers, aggregates, globals, external functions,\n"
            "  variadics, casts, bitwise/shift/compound assignment operators and advanced statements\n"
            "Limits: %u source bytes, %u active parser nesting levels,\n"
            "  %u int parameters per function, %d-second timeout per external tool.\n"
            "  No separate token, function-count, local-count or line-length caps within the source limit.\n"
            "Optional extensions: none\n",
            CM_TARGET_TRIPLE,
            cm_sb_cstr(&llvm_ver),
            CM_MAX_SOURCE_BYTES,
            CM_MAX_NESTING,
            CM_MAX_PARAMS,
            CM_TOOL_TIMEOUT_SEC) < 0 ||
        fflush(stdout) != 0) {
        fprintf(stderr, "cminorcc: error [IO_ERROR]: %s\n", strerror(errno));
        rc = 1;
    }

    cm_sb_destroy(&llvm_ver);
    cm_diags_destroy(&diags);
    return rc;
}

static int cm_write_stdout_buf(const CmStrBuf *buf, CmDiagList *diags) {
    if (buf->len > 0u) {
        size_t written = fwrite(buf->data, 1u, buf->len, stdout);
        if (written != buf->len) {
            (void)cm_diags_add_simple(diags, CM_DIAG_IO_ERROR, NULL, strerror(errno));
            return 1;
        }
    }
    if (fflush(stdout) != 0) {
        (void)cm_diags_add_simple(diags, CM_DIAG_IO_ERROR, NULL, strerror(errno));
        return 1;
    }
    return 0;
}

static int cm_execute_pipeline(CmDriverMode mode,
                               const char *source_path,
                               const char *dest_path) {
    int exit_code = 1;
    CmDiagList diags;
    CmSource src;
    CmTokenList tokens;
    CmAstProgram ast;
    CmSemanticModel model;
    CmIrModule ir_mod;
    CmStrBuf out_buf;

    bool has_src = false;
    bool has_tokens = false;
    bool has_ast = false;
    bool has_model = false;
    bool has_ir = false;

    cm_diags_init(&diags);
    cm_sb_init(&out_buf);
    memset(&src, 0, sizeof(src));
    memset(&tokens, 0, sizeof(tokens));
    memset(&ast, 0, sizeof(ast));
    memset(&model, 0, sizeof(model));
    memset(&ir_mod, 0, sizeof(ir_mod));

    if (cm_source_load_file(source_path, &src, &diags) != CM_OK) {
        goto fail;
    }
    has_src = true;

    if (cm_lex(&src, &tokens, &diags) != CM_OK) {
        goto fail;
    }
    has_tokens = true;

    if (mode == CM_MODE_DUMP_TOKENS) {
        if (cm_tokens_dump(&tokens, &out_buf) != CM_OK) {
            (void)cm_diags_add_simple(&diags, CM_DIAG_LIMIT_ERROR, source_path,
                                      "available memory exhausted");
            goto fail;
        }
        if (cm_write_stdout_buf(&out_buf, &diags) != 0) {
            goto fail;
        }
        exit_code = 0;
        goto cleanup;
    }

    if (cm_parse(&tokens, &ast, &diags) != CM_OK) {
        goto fail;
    }
    has_ast = true;

    if (mode == CM_MODE_DUMP_AST) {
        if (cm_ast_dump(&ast, &out_buf) != CM_OK) {
            (void)cm_diags_add_simple(&diags, CM_DIAG_LIMIT_ERROR, source_path,
                                      "available memory exhausted");
            goto fail;
        }
        if (cm_write_stdout_buf(&out_buf, &diags) != 0) {
            goto fail;
        }
        exit_code = 0;
        goto cleanup;
    }

    if (cm_analyze(&ast, &model, &diags) != CM_OK) {
        goto fail;
    }
    has_model = true;

    if (mode == CM_MODE_CHECK) {
        exit_code = 0;
        goto cleanup;
    }

    if (mode == CM_MODE_DUMP_SYMBOLS) {
        if (cm_symbols_dump(&model, &out_buf) != CM_OK) {
            (void)cm_diags_add_simple(&diags, CM_DIAG_LIMIT_ERROR, source_path,
                                      "available memory exhausted");
            goto fail;
        }
        if (cm_write_stdout_buf(&out_buf, &diags) != 0) {
            goto fail;
        }
        exit_code = 0;
        goto cleanup;
    }

    if (cm_ir_generate(&model, &ir_mod, &diags) != CM_OK) {
        goto fail;
    }
    has_ir = true;

    if (cm_ir_validate(&ir_mod, &diags) != CM_OK) {
        goto fail;
    }

    if (mode == CM_MODE_DUMP_IR) {
        if (cm_ir_dump(&ir_mod, &out_buf) != CM_OK) {
            (void)cm_diags_add_simple(&diags, CM_DIAG_LIMIT_ERROR, source_path,
                                      "available memory exhausted");
            goto fail;
        }
        if (cm_write_stdout_buf(&out_buf, &diags) != 0) {
            goto fail;
        }
        exit_code = 0;
        goto cleanup;
    }

    if (cm_llvm_emit(&ir_mod, &out_buf, &diags) != CM_OK) {
        goto fail;
    }

    if (mode == CM_MODE_EMIT_BACKEND_IR) {
        if (dest_path == NULL) {
            if (cm_write_stdout_buf(&out_buf, &diags) != 0) {
                goto fail;
            }
        } else {
            if (cm_write_text_atomic(cm_sb_cstr(&out_buf), out_buf.len, dest_path, &diags) != CM_OK) {
                goto fail;
            }
        }
    } else {
        if (cm_emit_assembly(cm_sb_cstr(&out_buf), out_buf.len, dest_path, &diags) != CM_OK) {
            goto fail;
        }
    }

    exit_code = 0;
    goto cleanup;

fail:
    if (cm_diags_count(&diags) == 0u && !diags.oom) {
        (void)cm_diags_add_simple(&diags, CM_DIAG_INTERNAL_ERROR, source_path,
                                  "compilation failed");
    }
    cm_diags_print_stderr(&diags);
    exit_code = 1;

cleanup:
    cm_sb_destroy(&out_buf);
    if (has_ir) {
        cm_ir_destroy(&ir_mod);
    }
    if (has_model) {
        cm_semantics_destroy(&model);
    }
    if (has_ast) {
        cm_ast_destroy(&ast);
    }
    if (has_tokens) {
        cm_tokens_destroy(&tokens);
    }
    if (has_src) {
        cm_source_destroy(&src);
    }
    cm_diags_destroy(&diags);
    return exit_code;
}

typedef struct CmModeOpt {
    const char *flag;
    CmDriverMode mode;
} CmModeOpt;

static bool cm_match_mode_flag(const char *arg, CmDriverMode *mode_out) {
    static const CmModeOpt opts[] = {
        {"--check", CM_MODE_CHECK},
        {"--dump-tokens", CM_MODE_DUMP_TOKENS},
        {"--dump-ast", CM_MODE_DUMP_AST},
        {"--dump-symbols", CM_MODE_DUMP_SYMBOLS},
        {"--dump-ir", CM_MODE_DUMP_IR},
        {"--emit-backend-ir", CM_MODE_EMIT_BACKEND_IR},
        {"--capabilities", CM_MODE_CAPABILITIES},
        {"--help", CM_MODE_HELP},
        {"-h", CM_MODE_HELP},
        {"--version", CM_MODE_VERSION}
    };
    for (size_t i = 0u; i < sizeof(opts) / sizeof(opts[0]); i++) {
        if (strcmp(arg, opts[i].flag) == 0) {
            *mode_out = opts[i].mode;
            return true;
        }
    }
    return false;
}

int cm_driver_main(int argc, char **argv) {
    CmDriverMode mode = CM_MODE_COMPILE;
    bool has_mode = false;
    const char *mode_flag = NULL;
    bool backend_seen = false;
    const char *output_path = NULL;
    const char *source_path = NULL;
    bool end_of_options = false;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!arg) {
            continue;
        }

        if (!end_of_options && strcmp(arg, "--") == 0) {
            end_of_options = true;
            continue;
        }

        if (!end_of_options && arg[0] == '-' && arg[1] != '\0') {
            CmDriverMode parsed_mode = CM_MODE_COMPILE;
            if (cm_match_mode_flag(arg, &parsed_mode)) {
                if (has_mode) {
                    return cm_command_error("argument %s: not allowed with argument %s",
                                            arg, mode_flag);
                }
                has_mode = true;
                mode = parsed_mode;
                mode_flag = arg;
                continue;
            }

            if (strcmp(arg, "--backend") == 0) {
                if (i + 1 >= argc) {
                    return cm_command_error("argument --backend: expected one argument", NULL, NULL);
                }
                const char *backend = argv[++i];
                backend_seen = true;
                if (strcmp(backend, "llvm") != 0) {
                    return cm_command_error(
                        "argument --backend: invalid choice: '%s' (choose from 'llvm')",
                        backend, NULL);
                }
                continue;
            }

            if (strncmp(arg, "--backend=", 10) == 0) {
                const char *backend = arg + 10;
                backend_seen = true;
                if (strcmp(backend, "llvm") != 0) {
                    return cm_command_error(
                        "argument --backend: invalid choice: '%s' (choose from 'llvm')",
                        backend, NULL);
                }
                continue;
            }

            if (strcmp(arg, "-o") == 0) {
                if (i + 1 >= argc) {
                    return cm_command_error("argument -o: expected one argument", NULL, NULL);
                }
                output_path = argv[++i];
                continue;
            }

            return cm_command_error("unrecognized arguments: %s", arg, NULL);
        }

        if (source_path != NULL) {
            return cm_command_error("unrecognized arguments: %s", arg, NULL);
        }
        source_path = arg;
    }

    if (cm_is_metadata_mode(mode)) {
        if (source_path != NULL || output_path != NULL || backend_seen) {
            return cm_command_error(
                "--%s does not take a source, output path or backend selector",
                cm_mode_action_name(mode), NULL);
        }
        if (mode == CM_MODE_HELP) {
            return cm_print_help();
        }
        if (mode == CM_MODE_VERSION) {
            return cm_print_version();
        }
        return cm_print_capabilities();
    }

    if (source_path == NULL) {
        return cm_command_error("one .cm or .c source file is required", NULL, NULL);
    }

    if (!cm_has_valid_source_extension(source_path)) {
        return cm_command_error("source extension must be .cm or .c", NULL, NULL);
    }

    if (output_path != NULL && mode != CM_MODE_COMPILE && mode != CM_MODE_EMIT_BACKEND_IR) {
        return cm_command_error("-o is only valid for assembly or backend IR emission", NULL, NULL);
    }

    if (output_path != NULL && output_path[0] == '\0') {
        return cm_command_error("output path must not be empty", NULL, NULL);
    }

    CmStrBuf default_dest;
    cm_sb_init(&default_dest);
    const char *dest_path = output_path;

    if (mode == CM_MODE_COMPILE && dest_path == NULL) {
        if (!cm_build_default_asm_path(source_path, &default_dest)) {
            cm_sb_destroy(&default_dest);
            fputs("cminorcc: error [LIMIT_ERROR]: available memory exhausted\n", stderr);
            return 1;
        }
        dest_path = cm_sb_cstr(&default_dest);
    }

    if (dest_path != NULL && cm_paths_refer_same(source_path, dest_path)) {
        cm_sb_destroy(&default_dest);
        return cm_command_error("output path must differ from the source file", NULL, NULL);
    }

    int rc = cm_execute_pipeline(mode, source_path, dest_path);
    cm_sb_destroy(&default_dest);
    return rc;
}
