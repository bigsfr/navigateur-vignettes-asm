BITS 64
default rel
global DecodeHeifJpeg81
global DecodeJpegNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "heif_jpeg_v81.inc"
section .note.GNU-stack noalloc noexec nowrite progbits
