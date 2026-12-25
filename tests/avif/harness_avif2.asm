; Harnais Linux phase 2 AVIF (avif.inc + avif2.inc, meme code que Windows).
; Usage : harness_avif2 <entree.bin> <sortie.bin>
; Entree (little-endian) : u32 op, puis selon op :
;  1 EC : u32 disable, u32 tile_len, tile, u32 nseq,
;         nseq fois { u32 cdf_id, u32 N, u16 cdf[N+1] si premiere fois
;                     pour cet id, sinon rien } ; N=0 => read_bool,
;         N=100+n => read_literal(n)
;         Sortie : symboles u32[nseq], i64 maxbits, u32 err,
;                  puis pour chaque id vu : u32 id, u32 N, u16 cdf[N+1]
;  2 intra : u32 w,h,mode,availU,availL,corner, above[w], left[h]
;         Sortie : u32 code, dst[w*h]
;  3 transform : u32 kind (0 identite,1 wht4), u32 w,h,shift, i32[w*h]
;         Sortie : u32 code, i32[w*h]
;  4 residu : u32 w,h, dst[w*h], i32 residu[w*h]
;         Sortie : u32 code, dst[w*h]
;  5 yuv : u32 w,h,matrix,full,mono, Y[w*h], U[ceil(w/2)*ceil(h/2)],
;          V[idem] ; Sortie : u32 code, BGRA[w*h*4]
;  6 coverage : fichier AVIF brut ; Sortie : u32 parse_status,
;          u32 masque, info[8192] (v55 grain)
;  8 yuv16 : u32 w,h,matrix,full,mono,depth,subx,suby, puis 3 plans
;          uint16 w*h chacun (strides=w) ; Sortie : u32 code, BGRA
;          (v55 : conversion Av1YuvToBgra16 directe, GBR inclus)
;  7 fuzz EC : u32 tile_len, tile ; decode 2000 symboles CDF fixe
;          Sortie : u32 checksum, i64 maxbits, u32 exitcheck
BITS 64
default rel
section .bss
alignb 64
inbuf resb 67108864
outbuf resb 67108864
info resb 8192
ecstate resb 64
cdfstore resb 32*40             ; par id : u32 N, u16 cdf[17], pad
cdfseen resb 32
dstbuf resb 16384
coeffbuf resd 4096
params resb 128
section .text
global _start
%include "../../avif.inc"
%include "../../avif2.inc"

; r12=in ptr curseur, r13=out ptr curseur, rbp=in len, rbx=fd sortie
_start:
    mov rax,[rsp]
    cmp rax,3
    jb .fail
    mov r12,[rsp+16]
    mov r13,[rsp+24]
    mov rax,2
    mov rdi,r12
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    xor ebp,ebp
.readloop:
    cmp rbp,67108864
    jae .readdone
    mov rax,0
    mov rdi,rbx
    lea rsi,[inbuf]
    add rsi,rbp
    mov rdx,1048576
    mov rcx,67108864
    sub rcx,rbp
    cmp rdx,rcx
    jbe .readgo
    mov rdx,rcx
.readgo:
    syscall
    test rax,rax
    jle .readdone
    add rbp,rax
    jmp .readloop
.readdone:
    mov rax,3
    mov rdi,rbx
    syscall
    ; ouvrir sortie tot (rbx)
    mov rax,2
    mov rdi,r13
    mov esi,0x241
    mov edx,0x1A4
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    lea r12,[inbuf]             ; curseur entree
    lea r13,[outbuf]            ; curseur sortie
    mov eax,[r12]
    add r12,4
    cmp eax,1
    je op_ec
    cmp eax,2
    je op_intra
    cmp eax,3
    je op_tx
    cmp eax,4
    je op_res
    cmp eax,5
    je op_yuv
    cmp eax,6
    je op_cov
    cmp eax,7
    je op_fuzz
    cmp eax,8
    je op_yuv16
    jmp .fail
.fail:
    mov edi,1
    mov rax,60
    syscall

; ecrit outbuf..r13 puis exit 0
write_out:
    lea rsi,[outbuf]
    mov rdx,r13
    sub rdx,rsi
    mov rax,1
    mov rdi,rbx
    syscall
    mov rax,3
    mov rdi,rbx
    syscall
    xor edi,edi
    mov rax,60
    syscall

; ---- op1 EC ----
op_ec:
    mov r14d,[r12]              ; disable
    mov r15d,[r12+4]            ; tile_len
    lea rax,[r12+8]             ; tile ptr
    push rax
    lea rcx,[ecstate]
    mov rdx,rax
    mov r8,r15
    mov r9,r14
    call Av1EcInit
    pop rax
    lea r12,[rax+r15]           ; apres tuile
    mov r14d,[r12]              ; nseq
    add r12,4
    xor r15d,r15d               ; i
.ec_loop:
    cmp r15d,r14d
    jae .ec_done
    mov esi,[r12]               ; cdf_id
    mov edi,[r12+4]             ; N
    add r12,8
    cmp edi,0
    je .ec_bool
    cmp edi,100
    jae .ec_lit
    ; cdf id < 32
    lea rax,[cdfseen]
    cmp byte [rax+rsi],0
    jne .ec_have
    mov byte [rax+rsi],1
    lea rax,[cdfstore]
    mov ecx,esi
    imul ecx,40
    add rax,rcx
    mov [rax],edi               ; N stocke
    xor ecx,ecx
.ec_copy:
    cmp ecx,edi
    ja .ec_have2
    movzx edx,word [r12+rcx*2]
    mov [rax+4+rcx*2],dx
    inc ecx
    jmp .ec_copy
.ec_have2:
    lea r12,[r12+rdi*2+2]
.ec_have:
    lea rax,[cdfstore]
    mov ecx,esi
    imul ecx,40
    add rax,rcx
    lea rdx,[rax+4]
    mov r8d,edi
    lea rcx,[ecstate]
    call Av1EcReadSymbol
    mov [r13],eax
    add r13,4
    inc r15d
    jmp .ec_loop
.ec_bool:
    lea rcx,[ecstate]
    call Av1EcReadBool
    mov [r13],eax
    add r13,4
    inc r15d
    jmp .ec_loop
.ec_lit:
    lea edx,[rdi-100]
    lea rcx,[ecstate]
    call Av1EcReadLiteral
    mov [r13],eax
    add r13,4
    inc r15d
    jmp .ec_loop
.ec_done:
    lea rax,[ecstate]
    mov rax,[rax+EC_MAXBITS]
    mov [r13],rax
    add r13,8
    lea rax,[ecstate]
    mov eax,[rax+EC_ERR]
    mov [r13],eax
    add r13,4
    xor esi,esi                 ; dump cdfs vus
.ec_dump:
    cmp esi,32
    jae write_out
    lea rax,[cdfseen]
    cmp byte [rax+rsi],0
    je .ec_dump_next
    mov [r13],esi
    add r13,4
    lea rax,[cdfstore]
    mov ecx,esi
    imul ecx,40
    add rax,rcx
    mov ecx,[rax]
    mov [r13],ecx
    add r13,4
    xor edx,edx
.ec_dump_cdf:
    cmp edx,ecx
    ja .ec_dump_next
    movzx edi,word [rax+4+rdx*2]
    mov [r13],di
    add r13,2
    inc edx
    jmp .ec_dump_cdf
.ec_dump_next:
    inc esi
    jmp .ec_dump

; ---- op2 intra ----
op_intra:
    lea rax,[params]
    lea rcx,[dstbuf]
    mov [rax+IP_DST],rcx
    mov ecx,[r12]               ; w
    mov [rax+IP_W],ecx
    mov [rax+IP_STRIDE],ecx
    mov ecx,[r12+4]
    mov [rax+IP_H],ecx
    mov ecx,[r12+8]
    mov [rax+IP_MODE],ecx
    mov ecx,[r12+12]
    mov [rax+IP_AVAILU],ecx
    mov ecx,[r12+16]
    mov [rax+IP_AVAILL],ecx
    mov ecx,[r12+20]
    mov [rax+IP_CORNER],ecx
    lea rcx,[r12+24]
    mov [rax+IP_ABOVE],rcx
    mov ecx,[r12]
    lea rcx,[r12+24+rcx]
    mov [rax+IP_LEFT],rcx
    lea rcx,[params]
    call Av1IntraPred
    mov [r13],eax
    add r13,4
    mov eax,[r12]
    imul eax,[r12+4]
    lea rsi,[dstbuf]
    xor ecx,ecx
.intra_copy:
    cmp ecx,eax
    jae .intra_done
    mov dl,[rsi+rcx]
    mov [r13+rcx],dl
    inc ecx
    jmp .intra_copy
.intra_done:
    add r13,rax
    jmp write_out

; ---- op3 transform ----
op_tx:
    mov r14d,[r12]              ; kind
    mov r15d,[r12+4]            ; w
    mov esi,[r12+8]             ; h
    mov edi,[r12+12]            ; shift
    lea rax,[r12+16]
    mov ecx,r15d
    imul ecx,esi
    lea rdx,[coeffbuf]
    xor r8d,r8d
.tx_copyin:
    cmp r8d,ecx
    jae .tx_go
    mov r9d,[rax+r8*4]
    mov [rdx+r8*4],r9d
    inc r8d
    jmp .tx_copyin
.tx_go:
    push rcx
    cmp r14d,1
    je .tx_wht
    lea rcx,[coeffbuf]
    mov edx,r15d
    mov r8d,esi
    mov r9d,edi
    call Av1InvIdentity
    jmp .tx_out
.tx_wht:
    lea rcx,[coeffbuf]
    mov edx,edi
    mov r8d,32767               ; clamp hi 8/10 bits (v51)
    call Av1InvWht4
.tx_out:
    mov [r13],eax
    add r13,4
    pop rcx
    lea rax,[coeffbuf]
    xor edx,edx
.tx_copyout:
    cmp edx,ecx
    jae .tx_done
    mov esi,[rax+rdx*4]
    mov [r13+rdx*4],esi
    inc edx
    jmp .tx_copyout
.tx_done:
    lea r13,[r13+rcx*4]
    jmp write_out

; ---- op4 residu ----
op_res:
    mov r14d,[r12]              ; w
    mov r15d,[r12+4]            ; h
    lea rax,[r12+8]
    lea rdx,[dstbuf]
    mov ecx,r14d
    imul ecx,r15d
    xor esi,esi
.res_copyin:
    cmp esi,ecx
    jae .res_go
    mov dil,[rax+rsi]
    mov [rdx+rsi],dil
    inc esi
    jmp .res_copyin
.res_go:
    lea rax,[params]
    lea rcx,[dstbuf]
    mov [rax],rcx
    mov [rax+8],r14d
    mov [rax+12],r14d
    mov [rax+16],r15d
    mov ecx,r14d
    imul ecx,r15d
    lea rcx,[r12+8+rcx]         ; residu apres dst
    mov [rax+24],rcx
    push rcx
    lea rcx,[params]
    call Av1AddResidual
    mov [r13],eax
    add r13,4
    pop rcx
    mov ecx,r14d
    imul ecx,r15d
    lea rax,[dstbuf]
    xor edx,edx
.res_copyout:
    cmp edx,ecx
    jae .res_done
    mov sil,[rax+rdx]
    mov [r13+rdx],sil
    inc edx
    jmp .res_copyout
.res_done:
    add r13,rcx
    jmp write_out

; ---- op5 yuv ----
op_yuv:
    lea rax,[params]
    mov ecx,[r12]
    mov [rax+12],ecx            ; w
    mov [rax+8],ecx             ; ystride
    mov ecx,[r12+4]
    mov [rax+16],ecx            ; h
    mov ecx,[r12+8]
    mov [rax+44],ecx            ; matrix
    mov ecx,[r12+12]
    mov [rax+48],ecx            ; full
    mov ecx,[r12+16]
    mov [rax+68],ecx            ; mono
    lea rcx,[r12+20]
    mov [rax],rcx               ; y
    mov ecx,[r12]
    imul ecx,[r12+4]
    lea rcx,[r12+20+rcx]
    mov [rax+24],rcx            ; u
    mov ecx,[r12]
    inc ecx
    shr ecx,1
    mov [rax+40],ecx            ; cstride
    mov edx,[r12+4]
    inc edx
    shr edx,1
    imul ecx,edx                ; taille chroma
    add rcx,[rax+24]
    mov [rax+32],rcx            ; v
    lea rcx,[dstbuf]
    mov [rax+56],rcx
    mov ecx,[r12]
    shl ecx,2
    mov [rax+64],ecx            ; dststride
    lea rcx,[params]
    call Av1Yuv420ToBgra
    mov [r13],eax
    add r13,4
    mov ecx,[r12]
    imul ecx,[r12+4]
    shl ecx,2
    lea rax,[dstbuf]
    xor edx,edx
.yuv_copyout:
    cmp edx,ecx
    jae .yuv_done
    mov sil,[rax+rdx]
    mov [r13+rdx],sil
    inc edx
    jmp .yuv_copyout
.yuv_done:
    add r13,rcx
    jmp write_out

; ---- op8 yuv16 (v55) : Av1YuvToBgra16 direct ----
op_yuv16:
    lea rax,[params]
    mov ecx,[r12]
    mov [rax+12],ecx            ; w
    mov [rax+8],ecx             ; ystride (echantillons)
    mov [rax+40],ecx            ; cstride
    mov ecx,[r12+4]
    mov [rax+16],ecx            ; h
    mov ecx,[r12+8]
    mov [rax+44],ecx            ; matrix
    mov ecx,[r12+12]
    mov [rax+48],ecx            ; full
    mov ecx,[r12+16]
    mov [rax+68],ecx            ; mono
    mov ecx,[r12+20]
    mov [rax+72],ecx            ; depth
    mov ecx,[r12+24]
    mov [rax+76],ecx            ; subx
    mov ecx,[r12+28]
    mov [rax+80],ecx            ; suby
    lea rcx,[r12+32]
    mov [rax],rcx               ; plan0
    mov ecx,[r12]
    imul ecx,[r12+4]
    lea rcx,[r12+32+rcx*2]
    mov [rax+24],rcx            ; plan1
    mov ecx,[r12]
    imul ecx,[r12+4]
    lea rcx,[rcx+rcx]           ; 2*w*h echantillons
    lea rcx,[r12+32+rcx*2]
    mov [rax+32],rcx            ; plan2
    lea rcx,[dstbuf]
    mov [rax+56],rcx
    mov ecx,[r12]
    shl ecx,2
    mov [rax+64],ecx            ; dststride
    lea rcx,[params]
    call Av1YuvToBgra16
    mov [r13],eax
    add r13,4
    mov ecx,[r12]
    imul ecx,[r12+4]
    shl ecx,2
    lea rax,[dstbuf]
    xor edx,edx
.y16_copyout:
    cmp edx,ecx
    jae .y16_done
    mov sil,[rax+rdx]
    mov [r13+rdx],sil
    inc edx
    jmp .y16_copyout
.y16_done:
    add r13,rcx
    jmp write_out

; ---- op6 coverage : entree = u32 op + fichier AVIF ----
op_cov:
    lea rcx,[inbuf+4]
    lea rdx,[rbp-4]
    lea r8,[info]
    call AvifParse
    mov [r13],eax
    add r13,4
    lea rcx,[info]
    call Avif2Coverage
    mov [r13],eax
    add r13,4
    lea rax,[info]
    xor ecx,ecx
.cov_copy:
    cmp ecx,8192
    jae .cov_done
    mov dl,[rax+rcx]
    mov [r13+rcx],dl
    inc ecx
    jmp .cov_copy
.cov_done:
    add r13,8192
    jmp write_out

; ---- op7 fuzz EC ----
op_fuzz:
    mov r15d,[r12]              ; tile_len
    lea rcx,[ecstate]
    lea rdx,[r12+4]
    mov r8,r15
    xor r9d,r9d
    call Av1EcInit
    ; CDF fixe 8 symboles dans params
    lea rax,[params]
    mov word [rax],4000
    mov word [rax+2],8000
    mov word [rax+4],12000
    mov word [rax+6],16000
    mov word [rax+8],20000
    mov word [rax+10],24000
    mov word [rax+12],28000
    mov word [rax+14],32768
    mov word [rax+16],0
    xor r14d,r14d               ; checksum
    xor esi,esi
.fuzz_loop:
    cmp esi,2000
    jae .fuzz_done
    lea rcx,[ecstate]
    lea rdx,[params]
    mov r8d,8
    push rsi
    call Av1EcReadSymbol
    pop rsi
    imul r14d,r14d,31
    add r14d,eax
    inc esi
    jmp .fuzz_loop
.fuzz_done:
    mov [r13],r14d
    add r13,4
    lea rax,[ecstate]
    mov rax,[rax+EC_MAXBITS]
    mov [r13],rax
    add r13,8
    lea rcx,[ecstate]
    call Av1EcExitCheck
    mov [r13],eax
    add r13,4
    jmp write_out
