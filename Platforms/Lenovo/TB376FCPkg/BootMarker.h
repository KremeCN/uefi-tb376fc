/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef TB376FC_STAGE_MARKER_H
#define TB376FC_STAGE_MARKER_H
#include <Uefi.h>

/* Experimental inherited BGRX surface. Caller must supply a writable mapping
 * of the previously tested pages, with the appropriate visibility attributes.
 * No framebuffer discovery, ownership claim or display hardware programming. */
STATIC inline VOID
Tb376fcStageMarker (volatile UINT8 *Base, UINT32 Color)
{
  UINTN Row, Column;
  for (Row = 32; Row < 48; ++Row) {
    for (Column = 32; Column < 48; ++Column) {
      UINTN Offset = Row * 14016 + Column * 4;
      Base[Offset] = (UINT8)Color;
      Base[Offset + 1] = (UINT8)(Color >> 8);
      Base[Offset + 2] = (UINT8)(Color >> 16);
    }
  }
}
#endif
