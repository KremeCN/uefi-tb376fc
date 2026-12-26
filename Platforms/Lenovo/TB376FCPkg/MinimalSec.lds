/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* SEC-private variant of BaseTools/Scripts/GccBase.lds (BSD-2-Clause-Patent).
 * These symbols bound linked payload only, NOT GenFw-generated PE tails.
 * Keep the bootstrap gate closed until the complete loaded image is proven.
 */
PHDRS {
  text PT_LOAD FLAGS(5);
  data PT_LOAD FLAGS(6);
  dynamic PT_DYNAMIC FLAGS(4);
}
SECTIONS {
  . = PECOFF_HEADER_SIZE;
  .text : ALIGN(CONSTANT(COMMONPAGESIZE)) {
    MinimalSecLinkedStart = .;
    KEEP(*(.entry))
    *(.text .text.* .stub .gnu.linkonce.t.*)
    *(.rodata .rodata.* .gnu.linkonce.r.*)
    *(.got .got.*)
    *:AutoGen.obj(.data.g*Guid)
  } :text
  .data ALIGN(ALIGNOF(.text)) : ALIGN(CONSTANT(COMMONPAGESIZE)) {
    *(.data .data.* .gnu.linkonce.d.*)
    MinimalSecBssStart = .;
    *(.bss .bss.* COMMON)
    MinimalSecBssEnd = .;
    KEEP(*(.prmexportdescriptor))
  } :data
  .eh_frame ALIGN(CONSTANT(COMMONPAGESIZE)) : { KEEP(*(.eh_frame)) }
  .dynamic : { *(.dynamic) } :data :dynamic
  .rela (INFO) : { *(.rela .rela.*) }
  .hii : ALIGN(CONSTANT(COMMONPAGESIZE)) {
    KEEP(*(.hii))
    MinimalSecLinkedEnd = .;
  } :data
  .got : { *(.got) }
  ASSERT(SIZEOF(.got) == 0, "Unexpected GOT entries detected!")
  .got.plt (INFO) : { *(.got.plt) }
  ASSERT(SIZEOF(.got.plt) == 0 || SIZEOF(.got.plt) == 0xc || SIZEOF(.got.plt) == 0x18, "Unexpected GOT/PLT entries detected!")
  .build-id (INFO) : { *(.note.gnu.build-id) }
  /DISCARD/ : {
    *(.note.GNU-stack) *(.gnu_debuglink) *(.interp)
    *(.dynsym) *(.dynstr) *(.hash .gnu.hash) *(.comment)
  }
}
