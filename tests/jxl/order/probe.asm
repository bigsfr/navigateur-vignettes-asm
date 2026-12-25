BITS 64
default rel
global JxlVNaturalOrder,JxlVScatterOrder
%include "jxl_vardct_order.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
