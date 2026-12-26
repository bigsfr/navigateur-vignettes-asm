%include "tests/profile/probe.asm"
global CacheAsyncPush,CacheAsyncTake,CacheAsyncRelease,TestDrain
%ifdef ADAPTIVE
global cacheAsyncBytes,CacheAsyncTrim
%endif
section .text
TestDrain:
 BEGIN
 mov [rsp+200],rcx
 lea rcx,[rcx+CA_ENTRY]
 mov rax,[rsp+200]
%ifdef ADAPTIVE
 mov rdx,[rax+CA_PTR]
 mov r8,[rax+CA_CAP]
%else
 lea rdx,[rax+CA_SCRATCH]
%endif
 cmp dword [rcx+376],0x4a584c44
 jne .normal
 call DCCacheStore
 jmp .done
.normal:
 call CacheStore
.done:
 END
section .note.GNU-stack noalloc noexec nowrite progbits
