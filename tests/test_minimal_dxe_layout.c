/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../Platforms/Lenovo/TB376FCPkg/MinimalDxeLayout.h"

int main(void) {
  MD_LAYOUT layout;
  memset(&layout, 0, sizeof(layout));

  /* Valid 16 MiB image with 8 MiB arena at +2 MiB and 64 KiB reserved prefix */
  assert(md_layout(0x880000000ULL, 0x01000000ULL, 0x00200000ULL, 0x00800000ULL, 0x10000ULL, &layout) == 1);
  assert(layout.image.base == 0x880000000ULL && layout.image.size == 0x01000000ULL);
  assert(layout.arena.base == 0x880200000ULL && layout.arena.size == 0x00800000ULL);
  assert(layout.free_memory.base == 0x880210000ULL && layout.free_memory.size == 0x007f0000ULL);

  /* Reject unaligned, overflowing, or out-of-bounds arena parameters */
  assert(md_layout(0x880000001ULL, 0x01000000ULL, 0x00200000ULL, 0x00800000ULL, 0x10000ULL, &layout) == 0);
  assert(md_layout(UINT64_MAX - 0x1000ULL, 0x4000ULL, 0x1000ULL, 0x1000ULL, 0ULL, &layout) == 0);
  assert(md_layout(0x880000000ULL, 0x00400000ULL, 0x00300000ULL, 0x00200000ULL, 0ULL, &layout) == 0);

  /* Verify V2 SEC context validation accepts 9 pairwise-disjoint image regions + external FDT */
  MD_SEC_CONTEXT_V2 ctx;
  memset(&ctx, 0, sizeof(ctx));
  ctx.Legacy.ImageBase = 0x880000000ULL;
  ctx.Legacy.ImageSize = 0x02000000ULL;
  ctx.Legacy.ArenaOffset = 0x01000000ULL;
  ctx.Legacy.ArenaSize = 0x00800000ULL;
  ctx.Legacy.StackBase = 0x880100000ULL;
  ctx.Legacy.StackSize = 0x00020000ULL;
  ctx.Legacy.FvBase = 0x880400000ULL;
  ctx.Legacy.FvSize = 0x00500000ULL;
  ctx.Legacy.Trace = 0x880080000ULL;
  ctx.Magic = MD_SEC_V2_MAGIC;
  ctx.Version = 2;
  ctx.Bytes = sizeof(ctx);
  ctx.Flags = 0;
  ctx.Kernel = (MD_RANGE){0x880000000ULL, 0x00001000ULL};
  ctx.Wrapper = (MD_RANGE){0x880001000ULL, 0x00004000ULL};
  ctx.PeFile = (MD_RANGE){0x880008000ULL, 0x00008000ULL};
  ctx.Sec = (MD_RANGE){0x880010000ULL, 0x00010000ULL};
  ctx.Fd = (MD_RANGE){0x880400000ULL, 0x00500000ULL};
  ctx.Fdt = (MD_RANGE){0x882000000ULL, 0x00040000ULL};

  assert(md_sec_layout_v2(&ctx, 0x880090000ULL, 0x880011000ULL, 0x880012000ULL, 72ULL, &layout) == 1);

  /* Corrupt magic, overlap stack with FV, or overlap FDT with image must fail closed */
  MD_SEC_CONTEXT_V2 bad = ctx;
  bad.Magic = 0xdeadbeefULL;
  assert(md_sec_layout_v2(&bad, 0x880090000ULL, 0x880011000ULL, 0x880012000ULL, 72ULL, &layout) == 0);

  bad = ctx;
  bad.Legacy.StackBase = ctx.Legacy.FvBase;
  assert(md_sec_layout_v2(&bad, 0x880090000ULL, 0x880011000ULL, 0x880012000ULL, 72ULL, &layout) == 0);

  bad = ctx;
  bad.Fdt.base = 0x880300000ULL;
  assert(md_sec_layout_v2(&bad, 0x880090000ULL, 0x880011000ULL, 0x880012000ULL, 72ULL, &layout) == 0);

  puts("PASS: test_minimal_dxe_layout");
  return 0;
}
