; Shared include list for the bounded VarDCT native path.
; Container and Modular must already be included.
%define JXL_VARDCT_NATIVE 1
%ifdef JXL_DC_PREVIEW_EXPERIMENT
%define JXL_VARDCT_THUMB 1
%endif
%include "jxl_vardct_header.inc"
%include "jxl_entropy.inc"
%include "jxl_vardct_dc_prefix.inc"
%include "jxl_vardct_dc_group.inc"
%include "jxl_vardct_ac_global.inc"
%include "jxl_vardct_ac_group.inc"
%include "jxl_vardct_order.inc"
%include "jxl_vardct_pixels.inc"
%include "jxl_vardct_filters.inc"
%include "jxl_vardct_decode.inc"

%ifdef JXL_DC_PREVIEW_EXPERIMENT
%include "jxl_vardct_toc.inc"
%include "jxl_vardct_thumb.inc"
%endif
