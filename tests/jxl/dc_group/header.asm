BITS 64
default rel
global JxlVarDctProbe
%include "jxl_container.inc"
%include "jxl_vardct_header.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
