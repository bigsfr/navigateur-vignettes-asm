; Harnais Linux ANI/EPS/IAF-RLE : memes sources que main.asm (Windows).
; Decodeurs purs, convention Win64 (rcx,rdx,r8,r9) conservee.
default rel
section .text
global DecodeAniEpsNative
global IafRleExpand
%include "decoders.inc"
%include "anieps.inc"
