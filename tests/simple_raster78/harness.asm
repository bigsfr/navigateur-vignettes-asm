BITS 64
default rel
global DecodeFarbfeld78,DecodeAai78,DecodeAvs78,DecodeMtv78
section .text
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "retro_misc.inc"
