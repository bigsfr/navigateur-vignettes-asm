BITS 64
default rel
global JxlVarDctDecodeRaw
%include "jxl_container.inc"
%include "jxl_vardct_header.inc"
%include "jxl_entropy.inc"
%include "jxl_modular.inc"
%include "jxl_vardct_dc_prefix.inc"
%include "jxl_vardct_dc_group.inc"
%include "jxl_vardct_ac_global.inc"
%include "jxl_vardct_ac_group.inc"
%include "jxl_vardct_order.inc"
%include "jxl_vardct_pixels.inc"
%include "jxl_vardct_filters.inc"
%include "jxl_vardct_decode.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
