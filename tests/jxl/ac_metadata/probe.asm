BITS 64
default rel
global JxlVdcAcMetadata
%include "jxl_modular.inc"
%include "jxl_vardct_dc_group.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
