#ifndef CMINOR_SYMBOLS_H
#define CMINOR_SYMBOLS_H

#include "arena.h"
#include "ast.h"
#include "common.h"
#include "diagnostics.h"

typedef enum CmScopeKind {
    CM_SCOPE_FILE = 0,
    CM_SCOPE_PROTOTYPE,
    CM_SCOPE_FUNCTION,
    CM_SCOPE_BLOCK
} CmScopeKind;

typedef enum CmSymbolKind {
    CM_SYM_FUNCTION = 0,
    CM_SYM_PARAMETER,
    CM_SYM_LOCAL
} CmSymbolKind;

typedef enum CmRefRole {
    CM_REF_VARIABLE = 0,
    CM_REF_CALL
} CmRefRole;

typedef struct CmSignature {
    CmCategory result;
    size_t arity;
} CmSignature;

typedef struct CmScope CmScope;
typedef struct CmSymbol CmSymbol;

struct CmScope {
    uint32_t identity;
    CmScopeKind kind;
    CmSpan span;
    CmScope *parent;
    CmSymbol **bindings;
    size_t binding_count;
    size_t binding_cap;
};

struct CmSymbol {
    int32_t identity;
    const char *name;
    CmSymbolKind kind;
    CmCategory declared_type;
    CmScope *scope;
    CmSpan span;
    bool has_signature;
    CmSignature signature;
    CmAstNode **declarations;
    size_t declaration_count;
    size_t declaration_cap;
    CmAstNode *definition;
};

typedef struct CmReference {
    CmAstNode *name;
    CmSymbol *symbol;
    CmScope *scope;
    CmRefRole role;
} CmReference;

typedef struct CmExprInfo {
    bool present;
    CmCategory category;
    bool modifiable_lvalue;
    CmSymbol *symbol;
} CmExprInfo;

typedef struct CmSemanticModel {
    CmArena arena;
    const CmAstProgram *program;
    CmScope **scopes;
    size_t scope_count;
    size_t scope_cap;
    CmSymbol **symbols;
    size_t symbol_count;
    size_t symbol_cap;
    CmReference **references;
    size_t reference_count;
    size_t reference_cap;
    /* O(1) tables indexed by AST node->id (length = node_count) */
    uint32_t node_count;
    CmExprInfo *expr_info;
    CmSymbol **decl_symbol;
    CmReference **ref_by_node;
    CmAstNode **jump_target;
} CmSemanticModel;

#endif /* CMINOR_SYMBOLS_H */
