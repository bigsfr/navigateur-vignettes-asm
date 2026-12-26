bits 64
default rel
global DecodePngThumbNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
section .note.GNU-stack noalloc noexec nowrite progbits
section .text
global TestUnfilterRow
TestUnfilterRow:
    mov eax,r8d
    mov r8,rdx
    mov r9,rcx
    mov rcx,rdi
    mov rdx,rsi
    jmp PngUnfilterRow
