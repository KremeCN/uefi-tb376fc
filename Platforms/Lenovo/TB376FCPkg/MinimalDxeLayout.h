/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef TB376FC_MINIMAL_DXE_LAYOUT_H
#define TB376FC_MINIMAL_DXE_LAYOUT_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
  uint64_t base;
  uint64_t size;
} MD_RANGE;

typedef struct {
  MD_RANGE image;
  MD_RANGE arena;
  MD_RANGE reserved;
  MD_RANGE free_memory;
} MD_LAYOUT;

/* All sizes and offsets are loader-supplied; no physical base is assumed. */
int md_layout(uint64_t image_base, uint64_t image_size,
              uint64_t arena_offset, uint64_t arena_size,
              uint64_t reserved_size, MD_LAYOUT *out);
typedef struct {
  MD_RANGE range;
  uint64_t used;
} MD_ALLOCATOR;

int md_allocate(MD_ALLOCATOR *allocator, uint64_t size, uint64_t alignment, MD_RANGE *out);
int md_contains(MD_RANGE outer, MD_RANGE inner);

typedef struct {
  uint64_t ImageBase, ImageSize, ArenaOffset, ArenaSize;
  uint64_t StackBase, StackSize, FvBase, FvSize, Trace;
} MD_SEC_CONTEXT;

#define MD_SEC_V2_MAGIC UINT64_C(0x32434553444d4254)
#define MD_SEC_V3_MAGIC UINT64_C(0x33434553444d4254)
#define MD_SEC_CHECKPOINT 1u
#define MD_SEC_CHECKPOINT_NO_FDT 2u
#define MD_MAX_EXTERNAL 16u
/* V1 remains a nine-word legacy ABI; production entry requires V2.
 * V3 reuses exactly 480 bytes and accepts only CHECKPOINT|CHECKPOINT_NO_FDT,
 * with every external range/count zero. It cannot authorize production. */
typedef struct {
  MD_SEC_CONTEXT Legacy;
  uint64_t Magic, Version, Bytes, Flags;
  MD_RANGE Sec, Kernel, Wrapper, PeFile, Fd;
  MD_RANGE Fdt, Initrd;
  uint64_t ExternalCount;
  MD_RANGE External[MD_MAX_EXTERNAL];
} MD_SEC_CONTEXT_V2;
int md_sec_layout_v2(const MD_SEC_CONTEXT_V2 *c, uint64_t context_address,
                     uint64_t code_address, uint64_t vector_address,
                     uint64_t fv_header_size, MD_LAYOUT *out);

/* Legacy diagnostic only: not sufficient to authorize production SEC. */
int md_sec_layout(const MD_SEC_CONTEXT *context, uint64_t context_address,
                  uint64_t code_address, uint64_t vector_address,
                  uint64_t fv_header_size, MD_LAYOUT *out);
#endif
