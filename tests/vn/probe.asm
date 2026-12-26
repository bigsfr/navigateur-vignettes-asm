bits 64
default rel
global DecodeVnHgNative,DecodeVnTlgNative,DecodeVnMoreNative,DecodeVnNative,PcxPsdInflate,PcxPsdInflateStrict
section .text
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "pcxpsd.inc"
%include "vn_native.inc"
%include "vn_more.inc"
%include "vn_tlg.inc"
%include "vn_hg.inc"
section .note.GNU-stack noalloc noexec nowrite progbits
