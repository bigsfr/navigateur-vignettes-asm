; Harnais Linux ANI/EPS/IAF-RLE : memes sources que main.asm (Windows).
; Decodeurs purs, convention Win64 (rcx,rdx,r8,r9) conservee.
default rel
section .text
global DecodeSff77
global DecodeAniEpsNative
global IafRleExpand
%include "decoders.inc"
%include "jpeg-perf-v42.inc" ; v42 perf JPEG
%include "jpeg-perf-v43.inc"
%include "pcxpsd.inc"
%include "anieps.inc"
