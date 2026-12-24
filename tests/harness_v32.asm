; Harnais Linux v32 : memes sources assembleur que main.asm (Windows).
; Decodeurs purs, convention Win64 (rcx,rdx,r8,r9) conservee.
default rel
section .text
global DecodeJpegNative
global DecodePngNative
global DecodeGifNative
global DecodeWebpNative
global DecodeSvgNative
global AvifParse
global AvifIsAvif
%include "decoders.inc"
%include "webp.inc"
%include "vp8.inc"
%include "avif.inc"
%include "svg.inc"
