BITS 64
default rel
global JxlVAcGlobal,JxlVAcGroup,JxlE_InitReader,JxlE_SetWork,JxlE_SetWindow
%include "jxl_entropy.inc"
%include "jxl_vardct_ac_global.inc"
%include "jxl_vardct_ac_group.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
