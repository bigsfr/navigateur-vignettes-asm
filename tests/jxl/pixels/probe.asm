BITS 64
default rel
global JxlVReconstructBlock
%include "jxl_vardct_pixels.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
