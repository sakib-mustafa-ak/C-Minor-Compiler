#ifndef CMINOR_ARENA_H
#define CMINOR_ARENA_H

#include "common.h"

#define CM_ARENA_MIN_CHUNK_SIZE 4096u
#define CM_ARENA_ALIGN 16u

typedef struct CmArenaChunk CmArenaChunk;

typedef struct CmArena {
    CmArenaChunk *head;
    size_t default_chunk_size;
    size_t total_allocated;
} CmArena;

void cm_arena_init(CmArena *arena, size_t chunk_size);
void *cm_arena_alloc(CmArena *arena, size_t size);
void *cm_arena_calloc(CmArena *arena, size_t count, size_t elem_size);
void *cm_arena_alloc_array(CmArena *arena, size_t count, size_t elem_size);
char *cm_arena_strndup(CmArena *arena, const char *s, size_t n);
char *cm_arena_strdup(CmArena *arena, const char *s);
void cm_arena_destroy(CmArena *arena);

#endif /* CMINOR_ARENA_H */
