; OpenEXR ZIP byte-stage primitives (independent implementation).
; Exact Adler-32 (RFC1950), inverse modulo-256 prefix sum, even/odd interleave.
; All lengths bounded by caller; no overread and only Win64 volatile registers.
section .text
align 16
; rcx=data, rdx=length -> eax Adler-32. Even length not required.
Exr93Adler:
 mov r8d,1                     ; A
 xor r9d,r9d                   ; B
 test rdx,rdx
 jz .done
 vpxor ymm3,ymm3,ymm3
.batch:
 mov r10d,4096                 ; keep accumulator bounded, modulo once per batch
 cmp rdx,r10
 cmovb r10,rdx
 sub rdx,r10
.vector:
 cmp r10,32
 jb .scalar
 vmovdqu ymm0,[rcx]
 ; sum of 32 bytes to update A; B increments by 32*oldA + weighted sum.
 vpsadbw ymm1,ymm0,ymm3
 vextracti128 xmm2,ymm1,1
 vpaddq xmm1,xmm1,xmm2
 vpsrldq xmm2,xmm1,8
 vpaddq xmm1,xmm1,xmm2
 vmovq rax,xmm1
 mov r11,r8
 shl r11,5
 add r9,r11
 add r8,rax
 ; weights 32,31,...,1. Pair products cannot saturate int16:
 ; maximum 255*(32+31)=16065. Sum in dwords, max 134640.
 vpmaddubsw ymm0,ymm0,[ExrAdlerWeight93]
 vpmaddwd ymm0,ymm0,[ExrAdlerOnes93]
 vextracti128 xmm2,ymm0,1
 vpaddd xmm0,xmm0,xmm2
 vphaddd xmm0,xmm0,xmm0
 vphaddd xmm0,xmm0,xmm0
 vmovd eax,xmm0
 add r9,rax
 add rcx,32
 sub r10,32
 jmp .vector
.scalar:
 test r10,r10
 jz .mod
 movzx eax,byte [rcx]
 add r8,rax
 add r9,r8
 inc rcx
 dec r10
 jmp .scalar
.mod:
 ; 64-bit accumulators suffice even for full 4096-byte batches.
 push rdx
 mov r11d,65521
 mov rax,r8
 xor edx,edx
 div r11
 mov r8,rdx
 mov rax,r9
 xor edx,edx
 div r11
 mov r9,rdx
 pop rdx
 test rdx,rdx
 jnz .batch
.done:
 mov eax,r9d
 shl eax,16
 or eax,r8d
 vzeroupper
 ret
align 16
; rcx=mutable byte stream, rdx=length. First byte unchanged.
Exr93Unpredict:
 cmp rdx,2
 jb .done
 movzx eax,byte [rcx]
 inc rcx
 dec rdx
.vector:
 cmp rdx,16
 jb .scalar
 vmovdqu xmm0,[rcx]
 vpxor xmm0,xmm0,[ExrDeltaBias93]  ; subtract 128 modulo 256
 ; inclusive prefix sum in one 128-bit lane, exactly modulo 256.
 vpslldq xmm2,xmm0,1
 vpaddb xmm0,xmm0,xmm2
 vpslldq xmm2,xmm0,2
 vpaddb xmm0,xmm0,xmm2
 vpslldq xmm2,xmm0,4
 vpaddb xmm0,xmm0,xmm2
 vpslldq xmm2,xmm0,8
 vpaddb xmm0,xmm0,xmm2
 vmovd xmm1,eax
 vpbroadcastb xmm1,xmm1
 vpaddb xmm0,xmm0,xmm1
 vpextrb eax,xmm0,15           ; carry from previous vector to next
 vmovdqu [rcx],xmm0
 add rcx,16
 sub rdx,16
 jmp .vector
.scalar:
 test rdx,rdx
 jz .done
 add al,[rcx]
 sub al,128
 mov [rcx],al
 inc rcx
 dec rdx
 jmp .scalar
.done:
 vzeroupper
 ret
align 16
; rcx=shuffled source, rdx=even byte count, r8=disjoint destination.
Exr93Unshuffle:
 shr rdx,1                     ; equal-sized even/odd halves for HALF/FLOAT
 lea r9,[rcx+rdx]
.vector:
 cmp rdx,32
 jb .scalar
 vmovdqu ymm0,[rcx]
 vmovdqu ymm1,[r9]
 vpunpcklbw ymm2,ymm0,ymm1
 vpunpckhbw ymm3,ymm0,ymm1
 vperm2i128 ymm0,ymm2,ymm3,0x20
 vperm2i128 ymm1,ymm2,ymm3,0x31
 vmovdqu [r8],ymm0
 vmovdqu [r8+32],ymm1
 add rcx,32
 add r9,32
 add r8,64
 sub rdx,32
 jmp .vector
.scalar:
 test rdx,rdx
 jz .done
 movzx eax,byte [rcx]
 movzx r10d,byte [r9]
 shl r10d,8
 or eax,r10d
 mov [r8],ax
 inc rcx
 inc r9
 add r8,2
 dec rdx
 jmp .scalar
.done:
 vzeroupper
 ret
section .rdata align=32
align 32
ExrAdlerWeight93: db 32,31,30,29,28,27,26,25,24,23,22,21,20,19,18,17,16,15,14,13,12,11,10,9,8,7,6,5,4,3,2,1
ExrAdlerOnes93: times 16 dw 1
ExrDeltaBias93: times 16 db 0x80
section .text
