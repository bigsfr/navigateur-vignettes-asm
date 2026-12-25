bits 64
default rel
global DecodeThumb,BuildExtHash,RouteForName,CacheStore,DCCacheStore,ScratchBuf
global ProfileInit,ProfileLog,ProfileReset,ProfileJobReset,ProfileAccumulate,ProfileCommit,ProfileQuantile,ProfileWindowStart,ProfilePaint,ProfileFormat
global profileEnabled,profileStats,profileJobs,profileViews,profileFirstN,profileFullN
global qpcFreq,generation,scanGen,thumbSize,threadWorkCap,threadPixCap,threadFileBufCap,cacheReady,dcCacheReady,cacheDir,cacheHits,dcCacheHits,cacheStores,dcCacheStores
global hLog,visStart,visEnd,paintVisReady,paintVisTotal
global TestDecode, TestStore, TestRoute
%include "main.asm"
section .text
%macro BEGIN 0
 push rbp
 mov rbp,rsp
 push rbx
 push rsi
 push rdi
 push r12
 push r13
 push r14
 push r15
 sub rsp,232
 vmovdqu [rsp+32],xmm6
 vmovdqu [rsp+48],xmm7
 vmovdqu [rsp+64],xmm8
 vmovdqu [rsp+80],xmm9
 vmovdqu [rsp+96],xmm10
 vmovdqu [rsp+112],xmm11
 vmovdqu [rsp+128],xmm12
 vmovdqu [rsp+144],xmm13
 vmovdqu [rsp+160],xmm14
 vmovdqu [rsp+176],xmm15
%endmacro
%macro END 0
 vmovdqu xmm6,[rsp+32]
 vmovdqu xmm7,[rsp+48]
 vmovdqu xmm8,[rsp+64]
 vmovdqu xmm9,[rsp+80]
 vmovdqu xmm10,[rsp+96]
 vmovdqu xmm11,[rsp+112]
 vmovdqu xmm12,[rsp+128]
 vmovdqu xmm13,[rsp+144]
 vmovdqu xmm14,[rsp+160]
 vmovdqu xmm15,[rsp+176]
 vzeroupper
 add rsp,232
 pop r15
 pop r14
 pop r13
 pop r12
 pop rdi
 pop rsi
 pop rbx
 pop rbp
 ret
%endmacro
TestRoute:
 BEGIN
 call RouteForName
 END
TestDecode:
 BEGIN
 call DecodeThumb
 END
TestStore:
 BEGIN
 mov [rsp+200],rcx
 call ScratchBuf
 mov rdx,rax
 mov rcx,[rsp+200]
 cmp dword [rcx+376],0x4a584c44
 jne .normal
 call DCCacheStore
 jmp .done
.normal:
 call CacheStore
.done:
 END
section .note.GNU-stack noalloc noexec nowrite progbits
