BITS 64
default rel
global JxlVIdctLarge
%include "jxl_vardct_idct64.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
