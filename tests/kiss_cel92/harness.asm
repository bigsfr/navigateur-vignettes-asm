bits 64
default rel
global DecodeKissCel92,KissCelHeader92
section .text
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "retro_misc.inc"
section .note.GNU-stack noalloc noexec nowrite progbits
