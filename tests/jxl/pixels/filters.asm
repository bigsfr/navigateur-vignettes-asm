BITS 64
default rel
global JxlVDcPlanes,JxlVGaborish,JxlVEpfOne,JxlVSigmaOne,JxlVToBgraSDR
%include "jxl_vardct_filters.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
