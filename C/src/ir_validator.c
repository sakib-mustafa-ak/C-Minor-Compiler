#include "ir_validator.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct CmIdPtrEntry {
    bool occupied;
    int32_t key;
    const void *val;
} CmIdPtrEntry;

typedef struct CmIdPtrMap {
    CmIdPtrEntry *entries;
    size_t cap;
    size_t count;
} CmIdPtrMap;

typedef struct CmStrIdxEntry {
    bool occupied;
    const char *key;
    size_t val;
} CmStrIdxEntry;

typedef struct CmStrIdxMap {
    CmStrIdxEntry *entries;
    size_t cap;
    size_t count;
} CmStrIdxMap;

typedef struct CmTempDefEntry {
    bool occupied;
    uint32_t temp_id;
    size_t block_idx;
    size_t inst_idx;
} CmTempDefEntry;

typedef struct CmTempDefMap {
    CmTempDefEntry *entries;
    size_t cap;
    size_t count;
} CmTempDefMap;

typedef struct CmPairEntry {
    bool occupied;
    int32_t slot_id;
    size_t block_idx;
} CmPairEntry;

typedef struct CmPairSet {
    CmPairEntry *entries;
    size_t cap;
    size_t count;
} CmPairSet;

typedef struct CmDfsItem {
    size_t node;
    bool expanded;
} CmDfsItem;

typedef struct CmValCtx {
    CmDiagList *diags;
    CmResult result;
    bool failed;
    CmIdPtrMap fn_by_id;
    CmStrIdxMap fn_names;
    CmIdPtrMap global_identities;
} CmValCtx;

typedef struct CmFnVal {
    CmValCtx *ctx;
    const CmIrFunction *fn;
    CmIdPtrMap slots;
    CmStrIdxMap block_by_label;
    size_t entry_idx;
    size_t *succ_count;
    size_t *succs;
    size_t *pred_count;
    size_t *pred_offset;
    size_t *pred_list;
    size_t *rpo;
    size_t *rpo_rank;
    size_t *idom;
    bool *has_idom;
    size_t *entered;
    size_t *exited;
    CmTempDefMap temp_defs;
    CmPairSet merge_writes;
    uint32_t *visited_gen;
    size_t *bfs_queue;
    uint32_t gen;
} CmFnVal;

static bool cm_val_fail(CmValCtx *ctx, CmResult err, const char *fn_name,
                        const char *fmt, ...) {
    if (!ctx->failed) {
        ctx->failed = true;
        ctx->result = err;
        if (ctx->diags != NULL) {
            char msg_buf[512];
            va_list ap;
            va_start(ap, fmt);
            vsnprintf(msg_buf, sizeof(msg_buf), fmt, ap);
            va_end(ap);

            if (fn_name && fn_name[0] != '\0') {
                char full_buf[640];
                snprintf(full_buf, sizeof(full_buf), "%s: %s", fn_name, msg_buf);
                (void)cm_diags_add_simple(ctx->diags, CM_DIAG_INTERNAL_ERROR, NULL, full_buf);
            } else {
                (void)cm_diags_add_simple(ctx->diags, CM_DIAG_INTERNAL_ERROR, NULL, msg_buf);
            }
        }
    }
    return false;
}

static bool cm_val_oom(CmValCtx *ctx) {
    return cm_val_fail(ctx, CM_ERR_OOM, NULL, "out of memory while validating IR");
}

static uint64_t cm_hash_u64(uint64_t x) {
    x ^= x >> 33u;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33u;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33u;
    return x;
}

static uint64_t cm_hash_str(const char *s) {
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; p++) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t cm_hash_pair(int32_t a, size_t b) {
    uint64_t h = cm_hash_u64((uint64_t)(uint32_t)a);
    h ^= cm_hash_u64((uint64_t)b) + 0x9e3779b97f4a7c15ULL + (h << 6u) + (h >> 2u);
    return h;
}

/* ---- Hash Map: int32_t -> const void * ---- */

static void cm_id_map_destroy(CmIdPtrMap *m) {
    free(m->entries);
    memset(m, 0, sizeof(*m));
}

static bool cm_id_map_rehash(CmValCtx *ctx, CmIdPtrMap *m, size_t new_cap) {
    size_t bytes = 0u;
    if (!cm_checked_mul(new_cap, sizeof(CmIdPtrEntry), &bytes)) {
        return cm_val_oom(ctx);
    }
    CmIdPtrEntry *next = calloc(1u, bytes);
    if (!next) {
        return cm_val_oom(ctx);
    }
    size_t mask = new_cap - 1u;
    for (size_t i = 0u; i < m->cap; i++) {
        if (!m->entries[i].occupied) {
            continue;
        }
        size_t idx = (size_t)cm_hash_u64((uint64_t)(uint32_t)m->entries[i].key) & mask;
        while (next[idx].occupied) {
            idx = (idx + 1u) & mask;
        }
        next[idx] = m->entries[i];
    }
    free(m->entries);
    m->entries = next;
    m->cap = new_cap;
    return true;
}

static bool cm_id_map_insert(CmValCtx *ctx, CmIdPtrMap *m, int32_t key, const void *val,
                             bool *out_dup) {
    *out_dup = false;
    if (m->cap == 0u || (m->count + 1u) * 2u > m->cap) {
        size_t next_cap = (m->cap == 0u) ? 32u : m->cap * 2u;
        if (next_cap <= m->cap || !cm_id_map_rehash(ctx, m, next_cap)) {
            return false;
        }
    }
    size_t mask = m->cap - 1u;
    size_t idx = (size_t)cm_hash_u64((uint64_t)(uint32_t)key) & mask;
    while (m->entries[idx].occupied) {
        if (m->entries[idx].key == key) {
            *out_dup = true;
            return true;
        }
        idx = (idx + 1u) & mask;
    }
    m->entries[idx].occupied = true;
    m->entries[idx].key = key;
    m->entries[idx].val = val;
    m->count++;
    return true;
}

static const void *cm_id_map_find(const CmIdPtrMap *m, int32_t key) {
    if (m->cap == 0u) {
        return NULL;
    }
    size_t mask = m->cap - 1u;
    size_t idx = (size_t)cm_hash_u64((uint64_t)(uint32_t)key) & mask;
    while (m->entries[idx].occupied) {
        if (m->entries[idx].key == key) {
            return m->entries[idx].val;
        }
        idx = (idx + 1u) & mask;
    }
    return NULL;
}

/* ---- Hash Map: const char * -> size_t ---- */

static void cm_str_map_destroy(CmStrIdxMap *m) {
    free(m->entries);
    memset(m, 0, sizeof(*m));
}

static bool cm_str_map_rehash(CmValCtx *ctx, CmStrIdxMap *m, size_t new_cap) {
    size_t bytes = 0u;
    if (!cm_checked_mul(new_cap, sizeof(CmStrIdxEntry), &bytes)) {
        return cm_val_oom(ctx);
    }
    CmStrIdxEntry *next = calloc(1u, bytes);
    if (!next) {
        return cm_val_oom(ctx);
    }
    size_t mask = new_cap - 1u;
    for (size_t i = 0u; i < m->cap; i++) {
        if (!m->entries[i].occupied) {
            continue;
        }
        size_t idx = (size_t)cm_hash_str(m->entries[i].key) & mask;
        while (next[idx].occupied) {
            idx = (idx + 1u) & mask;
        }
        next[idx] = m->entries[i];
    }
    free(m->entries);
    m->entries = next;
    m->cap = new_cap;
    return true;
}

static bool cm_str_map_insert(CmValCtx *ctx, CmStrIdxMap *m, const char *key, size_t val,
                              bool *out_dup) {
    *out_dup = false;
    if (m->cap == 0u || (m->count + 1u) * 2u > m->cap) {
        size_t next_cap = (m->cap == 0u) ? 32u : m->cap * 2u;
        if (next_cap <= m->cap || !cm_str_map_rehash(ctx, m, next_cap)) {
            return false;
        }
    }
    size_t mask = m->cap - 1u;
    size_t idx = (size_t)cm_hash_str(key) & mask;
    while (m->entries[idx].occupied) {
        if (strcmp(m->entries[idx].key, key) == 0) {
            *out_dup = true;
            return true;
        }
        idx = (idx + 1u) & mask;
    }
    m->entries[idx].occupied = true;
    m->entries[idx].key = key;
    m->entries[idx].val = val;
    m->count++;
    return true;
}

static bool cm_str_map_find(const CmStrIdxMap *m, const char *key, size_t *out_val) {
    if (m->cap == 0u || !key) {
        return false;
    }
    size_t mask = m->cap - 1u;
    size_t idx = (size_t)cm_hash_str(key) & mask;
    while (m->entries[idx].occupied) {
        if (strcmp(m->entries[idx].key, key) == 0) {
            *out_val = m->entries[idx].val;
            return true;
        }
        idx = (idx + 1u) & mask;
    }
    return false;
}

/* ---- Hash Map: uint32_t temp_id -> (block_idx, inst_idx) ---- */

static void cm_temp_map_destroy(CmTempDefMap *m) {
    free(m->entries);
    memset(m, 0, sizeof(*m));
}

static bool cm_temp_map_rehash(CmValCtx *ctx, CmTempDefMap *m, size_t new_cap) {
    size_t bytes = 0u;
    if (!cm_checked_mul(new_cap, sizeof(CmTempDefEntry), &bytes)) {
        return cm_val_oom(ctx);
    }
    CmTempDefEntry *next = calloc(1u, bytes);
    if (!next) {
        return cm_val_oom(ctx);
    }
    size_t mask = new_cap - 1u;
    for (size_t i = 0u; i < m->cap; i++) {
        if (!m->entries[i].occupied) {
            continue;
        }
        size_t idx = (size_t)cm_hash_u64((uint64_t)m->entries[i].temp_id) & mask;
        while (next[idx].occupied) {
            idx = (idx + 1u) & mask;
        }
        next[idx] = m->entries[i];
    }
    free(m->entries);
    m->entries = next;
    m->cap = new_cap;
    return true;
}

static bool cm_temp_map_insert(CmValCtx *ctx, CmTempDefMap *m, uint32_t temp_id,
                               size_t block_idx, size_t inst_idx, bool *out_dup) {
    *out_dup = false;
    if (m->cap == 0u || (m->count + 1u) * 2u > m->cap) {
        size_t next_cap = (m->cap == 0u) ? 64u : m->cap * 2u;
        if (next_cap <= m->cap || !cm_temp_map_rehash(ctx, m, next_cap)) {
            return false;
        }
    }
    size_t mask = m->cap - 1u;
    size_t idx = (size_t)cm_hash_u64((uint64_t)temp_id) & mask;
    while (m->entries[idx].occupied) {
        if (m->entries[idx].temp_id == temp_id) {
            *out_dup = true;
            return true;
        }
        idx = (idx + 1u) & mask;
    }
    m->entries[idx].occupied = true;
    m->entries[idx].temp_id = temp_id;
    m->entries[idx].block_idx = block_idx;
    m->entries[idx].inst_idx = inst_idx;
    m->count++;
    return true;
}

static const CmTempDefEntry *cm_temp_map_find(const CmTempDefMap *m, uint32_t temp_id) {
    if (m->cap == 0u) {
        return NULL;
    }
    size_t mask = m->cap - 1u;
    size_t idx = (size_t)cm_hash_u64((uint64_t)temp_id) & mask;
    while (m->entries[idx].occupied) {
        if (m->entries[idx].temp_id == temp_id) {
            return &m->entries[idx];
        }
        idx = (idx + 1u) & mask;
    }
    return NULL;
}

/* ---- Hash Set: (int32_t slot_id, size_t block_idx) ---- */

static void cm_pair_set_destroy(CmPairSet *s) {
    free(s->entries);
    memset(s, 0, sizeof(*s));
}

static bool cm_pair_set_rehash(CmValCtx *ctx, CmPairSet *s, size_t new_cap) {
    size_t bytes = 0u;
    if (!cm_checked_mul(new_cap, sizeof(CmPairEntry), &bytes)) {
        return cm_val_oom(ctx);
    }
    CmPairEntry *next = calloc(1u, bytes);
    if (!next) {
        return cm_val_oom(ctx);
    }
    size_t mask = new_cap - 1u;
    for (size_t i = 0u; i < s->cap; i++) {
        if (!s->entries[i].occupied) {
            continue;
        }
        size_t idx = (size_t)cm_hash_pair(s->entries[i].slot_id, s->entries[i].block_idx) & mask;
        while (next[idx].occupied) {
            idx = (idx + 1u) & mask;
        }
        next[idx] = s->entries[i];
    }
    free(s->entries);
    s->entries = next;
    s->cap = new_cap;
    return true;
}

static bool cm_pair_set_insert(CmValCtx *ctx, CmPairSet *s, int32_t slot_id, size_t block_idx) {
    if (s->cap == 0u || (s->count + 1u) * 2u > s->cap) {
        size_t next_cap = (s->cap == 0u) ? 64u : s->cap * 2u;
        if (next_cap <= s->cap || !cm_pair_set_rehash(ctx, s, next_cap)) {
            return false;
        }
    }
    size_t mask = s->cap - 1u;
    size_t idx = (size_t)cm_hash_pair(slot_id, block_idx) & mask;
    while (s->entries[idx].occupied) {
        if (s->entries[idx].slot_id == slot_id && s->entries[idx].block_idx == block_idx) {
            return true;
        }
        idx = (idx + 1u) & mask;
    }
    s->entries[idx].occupied = true;
    s->entries[idx].slot_id = slot_id;
    s->entries[idx].block_idx = block_idx;
    s->count++;
    return true;
}

static bool cm_pair_set_contains(const CmPairSet *s, int32_t slot_id, size_t block_idx) {
    if (s->cap == 0u) {
        return false;
    }
    size_t mask = s->cap - 1u;
    size_t idx = (size_t)cm_hash_pair(slot_id, block_idx) & mask;
    while (s->entries[idx].occupied) {
        if (s->entries[idx].slot_id == slot_id && s->entries[idx].block_idx == block_idx) {
            return true;
        }
        idx = (idx + 1u) & mask;
    }
    return false;
}

/* ---- Function Validator ---- */

static void cm_fn_val_destroy(CmFnVal *fv) {
    cm_id_map_destroy(&fv->slots);
    cm_str_map_destroy(&fv->block_by_label);
    cm_temp_map_destroy(&fv->temp_defs);
    cm_pair_set_destroy(&fv->merge_writes);
    free(fv->succ_count);
    free(fv->succs);
    free(fv->pred_count);
    free(fv->pred_offset);
    free(fv->pred_list);
    free(fv->rpo);
    free(fv->rpo_rank);
    free(fv->idom);
    free(fv->has_idom);
    free(fv->entered);
    free(fv->exited);
    free(fv->visited_gen);
    free(fv->bfs_queue);
}

static bool cm_fn_check_slots(CmFnVal *fv) {
    CmValCtx *ctx = fv->ctx;
    const CmIrFunction *fn = fv->fn;
    size_t param_slots = 0u;

    for (size_t i = 0u; i < fn->slot_count; i++) {
        const CmIrSlot *slot = &fn->slots[i];
        bool kind_ok = (slot->kind == CM_IR_SLOT_PARAM ||
                        slot->kind == CM_IR_SLOT_LOCAL ||
                        slot->kind == CM_IR_SLOT_MERGE);
        if (!kind_ok || slot->identity == 0 || !slot->name ||
            ((slot->identity < 0) != (slot->kind == CM_IR_SLOT_MERGE))) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                               "invalid slot %" PRId32, slot->identity);
        }

        bool dup = false;
        if (!cm_id_map_insert(ctx, &fv->slots, slot->identity, slot, &dup)) {
            return false;
        }
        if (dup) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                               "duplicate slot %" PRId32, slot->identity);
        }

        if (slot->identity > 0) {
            if (!cm_id_map_insert(ctx, &ctx->global_identities, slot->identity, slot, &dup)) {
                return false;
            }
            if (dup) {
                return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                                   "reused declaration identity %" PRId32, slot->identity);
            }
        }
        if (slot->kind == CM_IR_SLOT_PARAM) {
            param_slots++;
        }
    }

    if (fn->param_count > CM_MAX_PARAMS || fn->param_count != param_slots) {
        return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                           "parameter list disagrees with parameter storage");
    }

    for (size_t i = 0u; i < fn->param_count; i++) {
        int32_t pid = fn->parameters[i];
        const CmIrSlot *slot = (const CmIrSlot *)cm_id_map_find(&fv->slots, pid);
        if (!slot || slot->kind != CM_IR_SLOT_PARAM) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                               "parameter list disagrees with parameter storage");
        }
        for (size_t j = 0u; j < i; j++) {
            if (fn->parameters[j] == pid) {
                return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                                   "duplicate parameter slot %" PRId32, pid);
            }
        }
    }

    return true;
}

static bool cm_fn_check_cfg(CmFnVal *fv) {
    CmValCtx *ctx = fv->ctx;
    const CmIrFunction *fn = fv->fn;
    size_t nblocks = fn->block_count;

    if (nblocks == 0u || !fn->entry || fn->entry[0] == '\0') {
        return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name, "missing entry block");
    }

    for (size_t i = 0u; i < nblocks; i++) {
        const CmIrBlock *blk = &fn->blocks[i];
        if (!blk->label || blk->label[0] == '\0') {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name, "empty block label");
        }
        if ((blk->inst_count > 0u && !blk->instructions) || !blk->has_terminator) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                               "%s: missing terminator or instructions", blk->label);
        }
        bool dup = false;
        if (!cm_str_map_insert(ctx, &fv->block_by_label, blk->label, i, &dup)) {
            return false;
        }
        if (dup) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                               "duplicate block label '%s'", blk->label);
        }
    }

    if (!cm_str_map_find(&fv->block_by_label, fn->entry, &fv->entry_idx)) {
        return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name, "missing entry block");
    }

    fv->succ_count = calloc(nblocks, sizeof(size_t));
    fv->succs = calloc(nblocks * 2u, sizeof(size_t));
    fv->pred_count = calloc(nblocks, sizeof(size_t));
    fv->pred_offset = calloc(nblocks + 1u, sizeof(size_t));
    if (!fv->succ_count || !fv->succs || !fv->pred_count || !fv->pred_offset) {
        return cm_val_oom(ctx);
    }

    for (size_t i = 0u; i < nblocks; i++) {
        const CmIrBlock *blk = &fn->blocks[i];
        const CmIrTerm *term = &blk->terminator;

        switch (term->kind) {
        case CM_IR_TERM_JUMP: {
            size_t tgt = 0u;
            if (!term->as.jump.target ||
                !cm_str_map_find(&fv->block_by_label, term->as.jump.target, &tgt)) {
                return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                                   "%s: unknown branch target", blk->label);
            }
            if (tgt == fv->entry_idx) {
                return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                                   "%s: branch to function entry", blk->label);
            }
            fv->succ_count[i] = 1u;
            fv->succs[i * 2u] = tgt;
            fv->pred_count[tgt]++;
            break;
        }

        case CM_IR_TERM_BRANCH: {
            size_t t_nz = 0u;
            size_t t_z = 0u;
            if (!term->as.branch.nonzero || !term->as.branch.zero ||
                !cm_str_map_find(&fv->block_by_label, term->as.branch.nonzero, &t_nz) ||
                !cm_str_map_find(&fv->block_by_label, term->as.branch.zero, &t_z)) {
                return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                                   "%s: unknown branch target", blk->label);
            }
            if (t_nz == fv->entry_idx || t_z == fv->entry_idx) {
                return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                                   "%s: branch to function entry", blk->label);
            }
            fv->succ_count[i] = 2u;
            fv->succs[i * 2u] = t_nz;
            fv->succs[i * 2u + 1u] = t_z;
            fv->pred_count[t_nz]++;
            fv->pred_count[t_z]++;
            break;
        }

        case CM_IR_TERM_RETURN:
            if (term->as.ret.has_value != (fn->result == CM_CAT_INT)) {
                return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                                   "%s: return category disagrees with function signature",
                                   blk->label);
            }
            fv->succ_count[i] = 0u;
            break;

        default:
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                               "%s: invalid terminator kind", blk->label);
        }
    }

    size_t total_edges = 0u;
    for (size_t i = 0u; i < nblocks; i++) {
        fv->pred_offset[i] = total_edges;
        total_edges += fv->pred_count[i];
    }
    fv->pred_offset[nblocks] = total_edges;

    if (total_edges > 0u) {
        fv->pred_list = malloc(total_edges * sizeof(size_t));
        size_t *cursor = malloc(nblocks * sizeof(size_t));
        if (!fv->pred_list || !cursor) {
            free(cursor);
            return cm_val_oom(ctx);
        }
        memcpy(cursor, fv->pred_offset, nblocks * sizeof(size_t));
        for (size_t i = 0u; i < nblocks; i++) {
            for (size_t s = 0u; s < fv->succ_count[i]; s++) {
                size_t tgt = fv->succs[i * 2u + s];
                fv->pred_list[cursor[tgt]++] = i;
            }
        }
        free(cursor);
    }

    bool *visited = calloc(nblocks, sizeof(bool));
    size_t *postorder = malloc(nblocks * sizeof(size_t));
    fv->rpo = malloc(nblocks * sizeof(size_t));
    fv->rpo_rank = malloc(nblocks * sizeof(size_t));
    size_t stack_cap = nblocks * 4u;
    if (stack_cap < 16u) {
        stack_cap = 16u;
    }
    CmDfsItem *stack = malloc(stack_cap * sizeof(CmDfsItem));
    if (!visited || !postorder || !fv->rpo || !fv->rpo_rank || !stack) {
        free(visited);
        free(postorder);
        free(stack);
        return cm_val_oom(ctx);
    }

    size_t sp = 0u;
    size_t po_count = 0u;
    stack[sp].node = fv->entry_idx;
    stack[sp].expanded = false;
    sp++;

    while (sp > 0u) {
        CmDfsItem item = stack[--sp];
        if (item.expanded) {
            postorder[po_count++] = item.node;
        } else if (!visited[item.node]) {
            visited[item.node] = true;
            if (sp + 3u > stack_cap) {
                size_t next_cap = stack_cap * 2u;
                CmDfsItem *next_stack = realloc(stack, next_cap * sizeof(CmDfsItem));
                if (!next_stack) {
                    free(visited);
                    free(postorder);
                    free(stack);
                    return cm_val_oom(ctx);
                }
                stack = next_stack;
                stack_cap = next_cap;
            }
            stack[sp].node = item.node;
            stack[sp].expanded = true;
            sp++;
            for (size_t s = 0u; s < fv->succ_count[item.node]; s++) {
                stack[sp].node = fv->succs[item.node * 2u + s];
                stack[sp].expanded = false;
                sp++;
            }
        }
    }

    free(visited);
    free(stack);

    if (po_count != nblocks) {
        free(postorder);
        return cm_val_fail(ctx, CM_ERR_INTERNAL, fn->name,
                           "function contains unreachable blocks");
    }

    for (size_t i = 0u; i < nblocks; i++) {
        size_t blk_idx = postorder[nblocks - 1u - i];
        fv->rpo[i] = blk_idx;
        fv->rpo_rank[blk_idx] = i;
    }

    free(postorder);
    return true;
}

static size_t cm_dom_meet(const CmFnVal *fv, size_t left, size_t right) {
    while (left != right) {
        if (fv->rpo_rank[left] > fv->rpo_rank[right]) {
            left = fv->idom[left];
        } else {
            right = fv->idom[right];
        }
    }
    return left;
}

static bool cm_fn_compute_dominance(CmFnVal *fv) {
    CmValCtx *ctx = fv->ctx;
    size_t nblocks = fv->fn->block_count;

    fv->idom = calloc(nblocks, sizeof(size_t));
    fv->has_idom = calloc(nblocks, sizeof(bool));
    fv->entered = calloc(nblocks, sizeof(size_t));
    fv->exited = calloc(nblocks, sizeof(size_t));
    size_t *head_child = malloc(nblocks * sizeof(size_t));
    size_t *next_sib = malloc(nblocks * sizeof(size_t));
    CmDfsItem *stack = malloc((nblocks * 2u + 2u) * sizeof(CmDfsItem));
    if (!fv->idom || !fv->has_idom || !fv->entered || !fv->exited ||
        !head_child || !next_sib || !stack) {
        free(head_child);
        free(next_sib);
        free(stack);
        return cm_val_oom(ctx);
    }

    fv->idom[fv->entry_idx] = fv->entry_idx;
    fv->has_idom[fv->entry_idx] = true;

    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t r = 1u; r < nblocks; r++) {
            size_t b = fv->rpo[r];
            size_t start = fv->pred_offset[b];
            size_t end = fv->pred_offset[b + 1u];
            bool found_first = false;
            size_t common = 0u;

            for (size_t p = start; p < end; p++) {
                size_t pred = fv->pred_list[p];
                if (!fv->has_idom[pred]) {
                    continue;
                }
                if (!found_first) {
                    common = pred;
                    found_first = true;
                } else {
                    common = cm_dom_meet(fv, common, pred);
                }
            }

            if (found_first && (!fv->has_idom[b] || fv->idom[b] != common)) {
                fv->idom[b] = common;
                fv->has_idom[b] = true;
                changed = true;
            }
        }
    }

    for (size_t i = 0u; i < nblocks; i++) {
        head_child[i] = SIZE_MAX;
        next_sib[i] = SIZE_MAX;
    }
    for (size_t r = 1u; r < nblocks; r++) {
        size_t b = fv->rpo[r];
        size_t parent = fv->idom[b];
        next_sib[b] = head_child[parent];
        head_child[parent] = b;
    }

    size_t sp = 0u;
    size_t timer = 0u;
    stack[sp].node = fv->entry_idx;
    stack[sp].expanded = false;
    sp++;

    while (sp > 0u) {
        CmDfsItem item = stack[--sp];
        if (item.expanded) {
            fv->exited[item.node] = timer;
        } else {
            fv->entered[item.node] = timer++;
            stack[sp].node = item.node;
            stack[sp].expanded = true;
            sp++;
            for (size_t child = head_child[item.node]; child != SIZE_MAX;
                 child = next_sib[child]) {
                stack[sp].node = child;
                stack[sp].expanded = false;
                sp++;
            }
        }
    }

    free(head_child);
    free(next_sib);
    free(stack);
    return true;
}

static bool cm_fn_dominates(const CmFnVal *fv, size_t source, size_t target) {
    return fv->entered[source] <= fv->entered[target] &&
           fv->entered[target] < fv->exited[source];
}

static bool cm_fn_register_inst(CmFnVal *fv, size_t blk_idx, size_t inst_idx,
                                const CmIrInst *inst) {
    CmValCtx *ctx = fv->ctx;
    const char *fn_name = fv->fn->name;
    const char *label = fv->fn->blocks[blk_idx].label;
    bool defines_temp = false;
    uint32_t def_temp = 0u;

    switch (inst->kind) {
    case CM_IR_INST_READ: {
        const CmIrSlot *slot = (const CmIrSlot *)cm_id_map_find(&fv->slots, inst->as.read.slot);
        if (!slot) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: unknown slot %" PRId32, label, inst->as.read.slot);
        }
        defines_temp = true;
        def_temp = inst->as.read.result_temp;
        break;
    }

    case CM_IR_INST_WRITE: {
        const CmIrSlot *slot = (const CmIrSlot *)cm_id_map_find(&fv->slots, inst->as.write.slot);
        if (!slot) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: unknown slot %" PRId32, label, inst->as.write.slot);
        }
        if (slot->kind == CM_IR_SLOT_MERGE) {
            if (!cm_pair_set_insert(ctx, &fv->merge_writes, slot->identity, blk_idx)) {
                return false;
            }
        }
        return true;
    }

    case CM_IR_INST_UNARY:
        if (!cm_ir_unary_op_str(inst->as.unary.op)) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: invalid unary operator", label);
        }
        defines_temp = true;
        def_temp = inst->as.unary.result_temp;
        break;

    case CM_IR_INST_BINARY:
        if (!cm_ir_binary_op_str(inst->as.binary.op)) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: invalid binary operator", label);
        }
        defines_temp = true;
        def_temp = inst->as.binary.result_temp;
        break;

    case CM_IR_INST_CALL: {
        const CmIrFunction *target =
            (const CmIrFunction *)cm_id_map_find(&ctx->fn_by_id, inst->as.call.function_id);
        if (!target) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: unknown callee #%" PRId32, label, inst->as.call.function_id);
        }
        if (inst->as.call.arg_count != target->param_count ||
            (inst->as.call.arg_count > 0u && !inst->as.call.args)) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: call arity disagrees with %s", label, target->name);
        }
        if (inst->as.call.has_result != (target->result == CM_CAT_INT)) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: call result disagrees with %s", label, target->name);
        }
        defines_temp = inst->as.call.has_result;
        def_temp = inst->as.call.result_temp;
        break;
    }

    default:
        return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                           "%s: invalid instruction kind", label);
    }

    if (defines_temp) {
        if (def_temp == 0u) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: invalid temporary identity 0", label);
        }
        bool dup = false;
        if (!cm_temp_map_insert(ctx, &fv->temp_defs, def_temp, blk_idx, inst_idx, &dup)) {
            return false;
        }
        if (dup) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: duplicate temporary definition t%" PRIu32, label, def_temp);
        }
    }

    return true;
}

static bool cm_fn_check_operand(CmFnVal *fv, size_t blk_idx, size_t inst_idx, CmIrOperand op) {
    CmValCtx *ctx = fv->ctx;
    const char *fn_name = fv->fn->name;
    const char *label = fv->fn->blocks[blk_idx].label;

    if (op.kind == CM_IR_OP_CONSTANT) {
        /* int32_t guarantees signed 32-bit bounds [-2^31, 2^31 - 1]. */
        return true;
    }
    if (op.kind == CM_IR_OP_TEMP) {
        if (op.as.temp_id == 0u) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: invalid temporary t0", label);
        }
        const CmTempDefEntry *def = cm_temp_map_find(&fv->temp_defs, op.as.temp_id);
        if (!def) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: undefined temporary t%" PRIu32, label, op.as.temp_id);
        }
        bool available = (def->block_idx == blk_idx)
                             ? (def->inst_idx < inst_idx)
                             : cm_fn_dominates(fv, def->block_idx, blk_idx);
        if (!available) {
            return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                               "%s: temporary t%" PRIu32 " is not available", label, op.as.temp_id);
        }
        return true;
    }
    return cm_val_fail(ctx, CM_ERR_INTERNAL, fn_name,
                       "%s: invalid integer operand", label);
}

static bool cm_fn_check_merge_read(CmFnVal *fv, int32_t slot_id,
                                   size_t blk_idx, size_t inst_idx) {
    const CmIrBlock *blk = &fv->fn->blocks[blk_idx];
    for (size_t i = 0u; i < inst_idx; i++) {
        if (blk->instructions[i].kind == CM_IR_INST_WRITE &&
            blk->instructions[i].as.write.slot == slot_id) {
            return true;
        }
    }

    if (fv->gen == UINT32_MAX) {
        memset(fv->visited_gen, 0, fv->fn->block_count * sizeof(uint32_t));
        fv->gen = 1u;
    } else {
        fv->gen++;
    }
    uint32_t g = fv->gen;

    size_t head = 0u;
    size_t tail = 0u;
    fv->visited_gen[blk_idx] = g;
    fv->bfs_queue[tail++] = blk_idx;

    while (head < tail) {
        size_t point = fv->bfs_queue[head++];
        if (point == fv->entry_idx) {
            return cm_val_fail(fv->ctx, CM_ERR_INTERNAL, fv->fn->name,
                               "%s: merge slot %" PRId32 " may be read before a write",
                               blk->label, slot_id);
        }
        size_t start = fv->pred_offset[point];
        size_t end = fv->pred_offset[point + 1u];
        for (size_t p = start; p < end; p++) {
            size_t pred = fv->pred_list[p];
            if (!cm_pair_set_contains(&fv->merge_writes, slot_id, pred) &&
                fv->visited_gen[pred] != g) {
                fv->visited_gen[pred] = g;
                fv->bfs_queue[tail++] = pred;
            }
        }
    }

    return true;
}

static bool cm_validate_function(CmValCtx *ctx, const CmIrFunction *fn) {
    CmFnVal fv;
    memset(&fv, 0, sizeof(fv));
    fv.ctx = ctx;
    fv.fn = fn;

    bool ok = false;
    if (!cm_fn_check_slots(&fv) ||
        !cm_fn_check_cfg(&fv) ||
        !cm_fn_compute_dominance(&fv)) {
        goto cleanup;
    }

    for (size_t b = 0u; b < fn->block_count; b++) {
        const CmIrBlock *blk = &fn->blocks[b];
        for (size_t k = 0u; k < blk->inst_count; k++) {
            if (!cm_fn_register_inst(&fv, b, k, &blk->instructions[k])) {
                goto cleanup;
            }
        }
    }

    fv.visited_gen = calloc(fn->block_count, sizeof(uint32_t));
    fv.bfs_queue = malloc(fn->block_count * sizeof(size_t));
    if (!fv.visited_gen || !fv.bfs_queue) {
        cm_val_oom(ctx);
        goto cleanup;
    }

    for (size_t b = 0u; b < fn->block_count; b++) {
        const CmIrBlock *blk = &fn->blocks[b];
        for (size_t k = 0u; k < blk->inst_count; k++) {
            const CmIrInst *inst = &blk->instructions[k];
            switch (inst->kind) {
            case CM_IR_INST_READ: {
                const CmIrSlot *slot =
                    (const CmIrSlot *)cm_id_map_find(&fv.slots, inst->as.read.slot);
                if (slot->kind == CM_IR_SLOT_MERGE &&
                    !cm_fn_check_merge_read(&fv, slot->identity, b, k)) {
                    goto cleanup;
                }
                break;
            }
            case CM_IR_INST_WRITE:
                if (!cm_fn_check_operand(&fv, b, k, inst->as.write.value)) {
                    goto cleanup;
                }
                break;
            case CM_IR_INST_UNARY:
                if (!cm_fn_check_operand(&fv, b, k, inst->as.unary.operand)) {
                    goto cleanup;
                }
                break;
            case CM_IR_INST_BINARY:
                if (!cm_fn_check_operand(&fv, b, k, inst->as.binary.left) ||
                    !cm_fn_check_operand(&fv, b, k, inst->as.binary.right)) {
                    goto cleanup;
                }
                break;
            case CM_IR_INST_CALL:
                for (size_t a = 0u; a < inst->as.call.arg_count; a++) {
                    if (!cm_fn_check_operand(&fv, b, k, inst->as.call.args[a])) {
                        goto cleanup;
                    }
                }
                break;
            }
        }

        if (blk->terminator.kind == CM_IR_TERM_BRANCH) {
            if (!cm_fn_check_operand(&fv, b, blk->inst_count, blk->terminator.as.branch.cond)) {
                goto cleanup;
            }
        } else if (blk->terminator.kind == CM_IR_TERM_RETURN &&
                   blk->terminator.as.ret.has_value) {
            if (!cm_fn_check_operand(&fv, b, blk->inst_count, blk->terminator.as.ret.value)) {
                goto cleanup;
            }
        }
    }

    ok = true;

cleanup:
    cm_fn_val_destroy(&fv);
    return ok;
}

CmResult cm_ir_validate(const CmIrModule *mod, CmDiagList *diags) {
    CmValCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.diags = diags;
    ctx.result = CM_OK;

    if (!mod) {
        cm_val_fail(&ctx, CM_ERR_INTERNAL, NULL, "NULL module passed to cm_ir_validate");
        goto cleanup;
    }
    if (mod->function_count > 0u && !mod->functions) {
        cm_val_fail(&ctx, CM_ERR_INTERNAL, NULL, "IR module has NULL function array");
        goto cleanup;
    }

    const CmIrFunction *main_fn = NULL;
    for (size_t i = 0u; i < mod->function_count; i++) {
        const CmIrFunction *fn = &mod->functions[i];
        if (fn->identity <= 0 || !fn->name || fn->name[0] == '\0') {
            cm_val_fail(&ctx, CM_ERR_INTERNAL, fn->name,
                        "invalid function identity/name");
            goto cleanup;
        }
        if (fn->result != CM_CAT_INT && fn->result != CM_CAT_VOID) {
            cm_val_fail(&ctx, CM_ERR_INTERNAL, fn->name,
                        "invalid function result category");
            goto cleanup;
        }
        if ((fn->param_count > 0u && !fn->parameters) ||
            (fn->slot_count > 0u && !fn->slots) ||
            (fn->block_count > 0u && !fn->blocks)) {
            cm_val_fail(&ctx, CM_ERR_INTERNAL, fn->name,
                        "IR function has NULL internal array");
            goto cleanup;
        }

        bool dup = false;
        if (!cm_id_map_insert(&ctx, &ctx.fn_by_id, fn->identity, fn, &dup)) {
            goto cleanup;
        }
        if (dup) {
            cm_val_fail(&ctx, CM_ERR_INTERNAL, fn->name,
                        "duplicate function identity #%" PRId32, fn->identity);
            goto cleanup;
        }
        if (!cm_str_map_insert(&ctx, &ctx.fn_names, fn->name, i, &dup)) {
            goto cleanup;
        }
        if (dup) {
            cm_val_fail(&ctx, CM_ERR_INTERNAL, fn->name,
                        "duplicate function name '%s'", fn->name);
            goto cleanup;
        }
        if (!cm_id_map_insert(&ctx, &ctx.global_identities, fn->identity, fn, &dup)) {
            goto cleanup;
        }
        if (dup) {
            cm_val_fail(&ctx, CM_ERR_INTERNAL, fn->name,
                        "duplicate global identity #%" PRId32, fn->identity);
            goto cleanup;
        }

        if (strcmp(fn->name, "main") == 0) {
            main_fn = fn;
        }
    }

    if (!main_fn || main_fn->result != CM_CAT_INT || main_fn->param_count != 0u) {
        cm_val_fail(&ctx, CM_ERR_INTERNAL, NULL, "module must define int main(void)");
        goto cleanup;
    }

    for (size_t i = 0u; i < mod->function_count; i++) {
        if (!cm_validate_function(&ctx, &mod->functions[i])) {
            goto cleanup;
        }
    }

cleanup:
    cm_id_map_destroy(&ctx.fn_by_id);
    cm_str_map_destroy(&ctx.fn_names);
    cm_id_map_destroy(&ctx.global_identities);
    return ctx.failed ? ctx.result : CM_OK;
}
