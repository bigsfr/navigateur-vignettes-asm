BITS 64
default rel
global JxlVdcGlobalPrefix,JxlE_InitReader,JxlE_SetWork,JxlVarDctProbe
%include "jxl_container.inc"
%include "jxl_vardct_header.inc"
%include "jxl_entropy.inc"
%include "jxl_vardct_dc_prefix.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
