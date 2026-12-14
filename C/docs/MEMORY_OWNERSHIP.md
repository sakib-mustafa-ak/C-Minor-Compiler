# C Minor Compiler — Memory Ownership & Safety Policy

## 1. Ownership Rules by Structure
- **`CmArena` (`arena.h` / `arena.c`):**
  - Linked list of heap chunks (`>= CM_ARENA_MIN_CHUNK_SIZE = 4096` bytes).
  - Every allocation is 16-byte aligned (`CM_ARENA_ALIGN = 16`).
  - All size/count computations use `cm_checked_add` and `cm_checked_mul`; integer overflow or `malloc` failure returns `NULL` cleanly without crashing.
  - Individual arena allocations are never freed separately; `cm_arena_destroy` frees all chunks idempotently.
- **`CmStrBuf` (`strbuf.h` / `strbuf.c`):**
  - Owns a growable heap NUL-terminated buffer (`data`, `len`, `cap`) with sticky `failed` flag on overflow or OOM.
  - `cm_sb_take(sb)` transfers heap ownership to the caller (who must `free()` it) and resets `sb`. `cm_sb_destroy(sb)` frees the buffer idempotently.
- **`CmDiagList` (`diagnostics.h` / `diagnostics.c`):**
  - Owns an internal `CmArena` that deep-copies every diagnostic's `path` and `message` string, plus a heap-allocated `items` array.
  - Callers may safely destroy `CmSource` or temporary buffers immediately after emitting diagnostics. `cm_diags_destroy` frees all arena strings and `items`.
- **`CmSource` (`source.h` / `source.c`):**
  - Owns heap-allocated `path` and `data` buffers; `cm_source_destroy` frees both idempotently.
- **Downstream Stage Containers (`CmTokenList`, `CmAstProgram`, `CmSemanticModel`, `CmIrModule`):**
  - Each container owns a `CmArena` holding its nodes/strings/tables and provides a dedicated `*_destroy` function that releases the arena and any top-level arrays.
  - Downstream stages must avoid cyclic ownership and must release all memory on both success and error paths.

## 2. Sanitizer & Bounds Verification
- Every test suite must pass under `BUILD=asan`:
  `-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined` with `ASAN_OPTIONS=detect_leaks=1`.
- Release builds compile with `-O2` (with glibc `_FORTIFY_SOURCE` enabled on Ubuntu 24.04), verifying exact buffer bounds on system calls such as `read()` and `vsnprintf()`.
