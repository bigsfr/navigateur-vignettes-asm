; Bibliotheque harnais Linux : exporte les decodeurs purs de decoders.inc
; pour harness_caps.c (capacites buffers reelles de main.asm).
; Compiler depuis la racine du projet :
;   nasm -f elf64 tests/png/harness_lib.asm -o tests/png/harness_lib.o
BITS 64
default rel
global DecodePngNative
global DecodeJpegNative
global DecodeGifNative
%include "decoders.inc"
section .note.GNU-stack noalloc noexec nowrite progbits
