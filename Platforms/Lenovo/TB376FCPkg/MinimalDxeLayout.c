/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MinimalDxeLayout.h"

static int
md_overlap(MD_RANGE a, MD_RANGE b)
{
  /* Called only after containment has established non-wrapping endpoints. */
  return a.base < b.base + b.size && b.base < a.base + a.size;
}

int
md_sec_layout(const MD_SEC_CONTEXT *c, uint64_t context_address,
              uint64_t code_address, uint64_t vector_address,
              uint64_t fv_header_size, MD_LAYOUT *out)
{
  MD_LAYOUT layout;
  MD_RANGE live[6];
  size_t i, j;
  if (!c || !out || !context_address || !code_address || !vector_address ||
      !fv_header_size || !c->ImageBase ||
      !md_layout(c->ImageBase, c->ImageSize, c->ArenaOffset, c->ArenaSize,
                 4096, &layout)) return 0;
  live[0] = layout.arena;
  live[1] = (MD_RANGE){c->StackBase, c->StackSize};
  live[2] = (MD_RANGE){c->FvBase, c->FvSize};
  live[3] = (MD_RANGE){c->Trace, 4 * sizeof(uint64_t)};
  live[4] = (MD_RANGE){context_address, sizeof(*c)};
  live[5] = (MD_RANGE){vector_address, 2048};
  if ((context_address & 7) || (c->Trace & 7) || (c->FvBase & 7) ||
      (vector_address & 2047) || ((c->StackBase | c->StackSize) & 4095) ||
      c->StackSize < 65536 ||
      layout.free_memory.size < 1048576 || c->FvSize < fv_header_size)
    return 0;
  for (i = 0; i < 6; ++i)
    if (!md_contains(layout.image, live[i])) return 0;
  if ((c->StackBase + c->StackSize) & 15) return 0;
  for (i = 0; i < 6; ++i)
    for (j = i + 1; j < 6; ++j)
      if (md_overlap(live[i], live[j])) return 0;
  /* The entry witness may belong to the vector range, but not mutable objects. */
  if (!md_contains(layout.image, (MD_RANGE){code_address, 1})) return 0;
  for (i = 0; i < 5; ++i)
    if (md_overlap(live[i], (MD_RANGE){code_address, 1})) return 0;
  *out = layout;
  return 1;
}

int
md_sec_layout_v2(const MD_SEC_CONTEXT_V2 *c, uint64_t address,
                 uint64_t code, uint64_t vectors, uint64_t header, MD_LAYOUT *out)
{
  MD_LAYOUT l;
  MD_RANGE live[10], external;
  size_t i, j;
  const MD_SEC_CONTEXT *v;
  if (!c || !out || c->Bytes != sizeof(*c) ||
      c->ExternalCount > MD_MAX_EXTERNAL) return 0;
  int no_fdt = c->Magic == MD_SEC_V3_MAGIC && c->Version == 3 &&
      c->Flags == (MD_SEC_CHECKPOINT | MD_SEC_CHECKPOINT_NO_FDT);
  if (!no_fdt && (c->Magic != MD_SEC_V2_MAGIC || c->Version != 2 ||
                  (c->Flags & ~MD_SEC_CHECKPOINT))) return 0;
  if (no_fdt) {
    if (c->Fdt.base || c->Fdt.size || c->Initrd.base || c->Initrd.size ||
        c->ExternalCount) return 0;
    for (i = 0; i < MD_MAX_EXTERNAL; ++i)
      if (c->External[i].base || c->External[i].size) return 0;
  }
  v = &c->Legacy;
  if (!md_layout(v->ImageBase, v->ImageSize, v->ArenaOffset, v->ArenaSize, 4096, &l) ||
      !v->ImageBase || !header || (address & 7) || (code & 3) ||
      (vectors & 2047) || (v->Trace & 7) || (v->FvBase & 7) ||
      ((v->StackBase | v->StackSize) & 4095) || v->StackSize < 65536 ||
      l.free_memory.size < 1048576 || v->FvSize < header ||
      !md_contains(c->Sec, (MD_RANGE){code, 4}) ||
      !md_contains(c->Sec, (MD_RANGE){vectors, 2048}) ||
      !md_contains(c->Fd, (MD_RANGE){v->FvBase, v->FvSize})) return 0;
  live[0] = l.arena;
  live[1] = (MD_RANGE){v->StackBase, v->StackSize};
  live[2] = (MD_RANGE){address, sizeof(*c)};
  live[3] = (MD_RANGE){v->Trace, 32};
  live[4] = c->Sec; live[5] = c->Kernel; live[6] = c->Wrapper;
  live[7] = c->PeFile; live[8] = c->Fd;
  for (i = 0; i < 9; ++i) {
    if (!md_contains(l.image, live[i])) return 0;
    for (j = 0; j < i; ++j) if (md_overlap(live[i], live[j])) return 0;
  }
  for (i = 0; i < c->ExternalCount + 2; ++i) {
    external = i == 0 ? c->Fdt : i == 1 ? c->Initrd : c->External[i - 2];
    if (!external.size) {
      if (external.base || (i == 0 && !no_fdt) || i >= 2) return 0;
      continue;
    }
    if (!md_contains(external, external) || md_overlap(l.image, external)) return 0;
  }
  *out = l;
  return 1;
}

int
md_contains(MD_RANGE outer, MD_RANGE inner)
{
  if (outer.size == 0 || inner.size == 0 || outer.base > UINT64_MAX - outer.size ||
      inner.base > UINT64_MAX - inner.size || inner.base < outer.base)
    return 0;
  return inner.base + inner.size <= outer.base + outer.size;
}

int
md_allocate(MD_ALLOCATOR *allocator, uint64_t size, uint64_t alignment, MD_RANGE *out)
{
  uint64_t current, aligned, padding;
  MD_RANGE result;
  if (!allocator || !out || !size || !alignment || (alignment & (alignment - 1)) ||
      !allocator->range.size || allocator->range.base > UINT64_MAX - allocator->range.size ||
      allocator->used > allocator->range.size)
    return 0;
  current = allocator->range.base + allocator->used;
  if (current > UINT64_MAX - (alignment - 1)) return 0;
  aligned = (current + alignment - 1) & ~(alignment - 1);
  padding = aligned - current;
  if (padding > allocator->range.size - allocator->used ||
      size > allocator->range.size - allocator->used - padding)
    return 0;
  result = (MD_RANGE){aligned, size};
  allocator->used += padding + size;
  *out = result;
  return 1;
}

int
md_layout(uint64_t image_base, uint64_t image_size, uint64_t arena_offset,
          uint64_t arena_size, uint64_t reserved_size, MD_LAYOUT *out)
{
  MD_LAYOUT x;
  if (!out || (image_base | image_size | arena_offset | arena_size | reserved_size) & 4095 ||
      !image_size || !arena_size || !reserved_size || reserved_size >= arena_size ||
      image_base > UINT64_MAX - image_size || arena_offset > image_size ||
      arena_size > image_size - arena_offset)
    return 0;
  x.image = (MD_RANGE){image_base, image_size};
  x.arena = (MD_RANGE){image_base + arena_offset, arena_size};
  x.reserved = (MD_RANGE){x.arena.base, reserved_size};
  x.free_memory = (MD_RANGE){x.arena.base + reserved_size, arena_size - reserved_size};
  if (!md_contains(x.image, x.arena)) return 0;
  *out = x;
  return 1;
}
