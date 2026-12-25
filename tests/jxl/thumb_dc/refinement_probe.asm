BITS 64
default rel
global JxlE_SetWindow,JxlVAcGlobal,JxlVdcAcMetadataIndexed,JxlVarDctProbe,JxlVdcGlobalPrefix,JxlVdcGroupIndexed,JxlE_InitReader,JxlE_SetWork,JxlVDcPlanes,JxlVToBgraSDR
%define JXL_VARDCT_THUMB 1
%define JXL_AC_PERM_EXPERIMENT 1
%include "jxl_container.inc"
%include "jxl_vardct_header.inc"
%include "jxl_entropy.inc"
%include "jxl_modular.inc"
%include "jxl_vardct_dc_prefix.inc"
%include "jxl_vardct_dc_group.inc"
%include "jxl_vardct_ac_global.inc"
%include "jxl_vardct_filters.inc"
%include "jxl_vardct_toc.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
