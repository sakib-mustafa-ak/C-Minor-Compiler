#include "arena.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct CmArenaChunk {
    struct CmArenaChunk *next;
    size_t cap;
    size_t used;
    max_align_t align_pad;
    unsigned char data[];
};

static size_t cm_align_padding(const unsigned char *ptr) {
    uintptr_t addr = (uintptr_t)ptr;
    size_t misalign = (size_t)(addr & (CM_ARENA_ALIGN - 1u));
    return (misalign == 0u) ? 0u : (CM_ARENA_ALIGN - misalign);
}

void cm_arena_init(CmArena *arena, size_t chunk_size) {
    if (!arena) {
        return;
    }
    arena->head = NULL;
    arena->default_chunk_size =
        (chunk_size < CM_ARENA_MIN_CHUNK_SIZE) ? CM_ARENA_MIN_CHUNK_SIZE : chunk_size;
    arena->total_allocated = 0u;
}

void *cm_arena_alloc(CmArena *arena, size_t size) {
    if (!arena) {
        return NULL;
    }

    size_t req = (size == 0u) ? 1u : size;
    CmArenaChunk *head = arena->head;
    if (head != NULL) {
        size_t pad = cm_align_padding(head->data + head->used);
        size_t aligned_used = 0u;
        size_t new_used = 0u;
        if (cm_checked_add(head->used, pad, &aligned_used) &&
            cm_checked_add(aligned_used, req, &new_used) &&
            new_used <= head->cap) {
            head->used = new_used;
            arena->total_allocated += req;
            return head->data + aligned_used;
        }
    }

    size_t base_cap =
        (arena->default_chunk_size >= CM_ARENA_MIN_CHUNK_SIZE)
            ? arena->default_chunk_size
            : CM_ARENA_MIN_CHUNK_SIZE;
    size_t min_needed = 0u;
    if (!cm_checked_add(req, CM_ARENA_ALIGN, &min_needed)) {
        return NULL;
    }

    size_t chunk_cap = (min_needed > base_cap) ? min_needed : base_cap;
    size_t header_size = offsetof(CmArenaChunk, data);
    size_t total_bytes = 0u;
    if (!cm_checked_add(header_size, chunk_cap, &total_bytes)) {
        return NULL;
    }

    CmArenaChunk *chunk = malloc(total_bytes);
    if (!chunk) {
        return NULL;
    }
    chunk->next = arena->head;
    chunk->cap = chunk_cap;
    chunk->used = 0u;
    arena->head = chunk;

    size_t pad = cm_align_padding(chunk->data);
    chunk->used = pad + req;
    arena->total_allocated += req;
    return chunk->data + pad;
}

void *cm_arena_calloc(CmArena *arena, size_t count, size_t elem_size) {
    size_t total = 0u;
    if (!cm_checked_mul(count, elem_size, &total)) {
        return NULL;
    }
    void *ptr = cm_arena_alloc(arena, total);
    if (!ptr) {
        return NULL;
    }
    if (total > 0u) {
        memset(ptr, 0, total);
    }
    return ptr;
}

void *cm_arena_alloc_array(CmArena *arena, size_t count, size_t elem_size) {
    size_t total = 0u;
    if (!cm_checked_mul(count, elem_size, &total)) {
        return NULL;
    }
    return cm_arena_alloc(arena, total);
}

char *cm_arena_strndup(CmArena *arena, const char *s, size_t n) {
    if (!arena || !s) {
        return NULL;
    }
    size_t len = 0u;
    while (len < n && s[len] != '\0') {
        len++;
    }
    size_t alloc_len = 0u;
    if (!cm_checked_add(len, 1u, &alloc_len)) {
        return NULL;
    }
    char *dst = cm_arena_alloc(arena, alloc_len);
    if (!dst) {
        return NULL;
    }
    if (len > 0u) {
        memcpy(dst, s, len);
    }
    dst[len] = '\0';
    return dst;
}

char *cm_arena_strdup(CmArena *arena, const char *s) {
    if (!arena || !s) {
        return NULL;
    }
    return cm_arena_strndup(arena, s, strlen(s));
}

void cm_arena_destroy(CmArena *arena) {
    if (!arena) {
        return;
    }
    CmArenaChunk *chunk = arena->head;
    while (chunk != NULL) {
        CmArenaChunk *next = chunk->next;
        free(chunk);
        chunk = next;
    }
    arena->head = NULL;
    arena->total_allocated = 0u;
}
