; SysV test wrapper only: function below runs the unmodified Vp8Convert
; from either full V85 or V86 source in the very same process ABI.
default rel
global probe
%include "webp.inc"
%include "vp8.inc"
section .text
probe:
 push rbp
 mov rbp,rsp
 sub rsp,704
 mov [rbp-364],rdi
 mov [rbp-372],rsi
 mov [rbp-380],rdx
 mov [rbp-48],r8
 mov [rbp-56],r9
 mov rax,[rbp+16]
 mov [rbp-80],rax
 mov rax,[rbp+24]
 mov [rbp-88],rax
 lea rax,[rbp-656]
 mov [rbp-24],rax
 mov [rax+16],rcx
 call Vp8Convert
 leave
 ret
section .note.GNU-stack noalloc noexec nowrite progbits
