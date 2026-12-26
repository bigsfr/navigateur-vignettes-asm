; Harnais Linux a pages de garde du decodeur SVG (meme svg.inc).
; Usage : harness_guard <fichier> <thumb> <mode> <outCap> <workCap>
; mode 0 : buffers colles a une page PROT_NONE en FIN (overflow)
; mode 1 : buffers colles a une page PROT_NONE en DEBUT (underflow)
; in/out/work/info chacun entre deux pages de garde. En-tete 128 o
; sur stdout (meme format que harness.asm), pas de pixels.
; Tout acces hors [ptr, ptr+cap) = SIGSEGV immediat.
BITS 64
default rel
section .bss
alignb 64
tmpbuf resb 17825792
hdr resb 128
info resb 128
args resq 16
section .text
global _start
%include "../../decoders.inc"
%include "../../jpeg-perf-v42.inc"
%include "../../jpeg-perf-v43.inc"
%include "../../svg.inc"

; alloc_guard(rcx=size, rdx=mode) -> rax ptr (0 si echec)
; mmap size arrondi page + 2 pages garde, mprotect gardes PROT_NONE.
alloc_guard:
    push rbx
    push r12
    push r13
    mov rbx,rcx               ; size
    mov r12,rdx               ; mode
    mov rax,rcx
    add rax,4095
    and rax,-4096
    mov r13,rax               ; rounded
    lea rsi,[rax+8192]
    xor edi,edi
    mov edx,3                 ; PROT_READ|WRITE
    mov r10,0x22              ; MAP_PRIVATE|ANONYMOUS
    mov r8,-1
    xor r9d,r9d
    mov eax,9                 ; mmap
    syscall
    cmp rax,-4096
    ja .fail
    mov rbx,rax               ; base (size perdue, r13=rounded)
    ; garde debut
    mov rdi,rax
    mov esi,4096
    xor edx,edx               ; PROT_NONE
    mov eax,10                ; mprotect
    syscall
    ; garde fin
    lea rdi,[rbx+4096]
    add rdi,r13
    mov esi,4096
    xor edx,edx
    mov eax,10
    syscall
    ; ptr selon mode : 0 = fin colle (base+4096+rounded-sizeOrig)
    ; on a perdu sizeOrig : recalcule via args? non : passe size dans
    ; [args+80] par l'appelant avant call.
    cmp r12,0
    jne .start
    lea rax,[rbx+4096]
    add rax,r13
    sub rax,[args+80]
    jmp .done
.start:
    lea rax,[rbx+4096]
.done:
    pop r13
    pop r12
    pop rbx
    ret
.fail:
    xor eax,eax
    pop r13
    pop r12
    pop rbx
    ret

_start:
    cmp qword [rsp],6
    jb .fail
    mov rax,[rsp+16]
    mov [args],rax             ; fichier
    mov rcx,[rsp+24]
    call atoi
    mov [hdr+32],rax           ; thumb
    mov rcx,[rsp+32]
    call atoi
    mov [args+8],rax           ; mode
    mov rcx,[rsp+40]
    call atoi
    mov [args+16],rax          ; outCap
    mov rcx,[rsp+48]
    call atoi
    mov [args+24],rax          ; workCap
    ; lire fichier dans tmpbuf
    mov eax,2
    mov rdi,[args]
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov [args+32],rax
    xor ebp,ebp
.readloop:
    xor eax,eax
    mov rdi,[args+32]
    lea rsi,[tmpbuf]
    add rsi,rbp
    mov edx,1048576
    syscall
    test rax,rax
    jle .readdone
    add rbp,rax
    cmp rbp,17825792
    jb .readloop
.readdone:
    mov [args+40],rbp          ; len
    mov eax,3
    mov rdi,[args+32]
    syscall
    ; inbuf garde, taille max(len,1)
    mov rcx,rbp
    test rcx,rcx
    jnz .in1
    mov ecx,1
.in1:
    mov [args+80],rcx
    mov rdx,[args+8]
    call alloc_guard
    test rax,rax
    jz .fail
    mov [args+48],rax          ; inPtr
    ; copie tmpbuf -> inPtr (len octets)
    xor ecx,ecx
.copy:
    cmp rcx,[args+40]
    jae .copydone
    lea rax,[tmpbuf]
    mov al,[rax+rcx]
    mov rdx,[args+48]
    mov [rdx+rcx],al
    inc rcx
    jmp .copy
.copydone:
    ; out garde
    mov rcx,[args+16]
    test rcx,rcx
    jnz .out1
    mov ecx,1
.out1:
    mov [args+80],rcx
    mov [args+88],rcx          ; outCap effectif (>=1)
    mov rdx,[args+8]
    call alloc_guard
    test rax,rax
    jz .fail
    mov [args+56],rax          ; outPtr
    ; work garde
    mov rcx,[args+24]
    test rcx,rcx
    jnz .work1
    mov ecx,1
.work1:
    mov [args+80],rcx
    mov [args+96],rcx
    mov rdx,[args+8]
    call alloc_guard
    test rax,rax
    jz .fail
    mov [args+64],rax          ; workPtr
    ; info garde (128 o)
    mov qword [args+80],128
    mov rdx,[args+8]
    call alloc_guard
    test rax,rax
    jz .fail
    mov [args+72],rax          ; infoPtr
    ; zero info + pose pointeurs/caps
    xor ecx,ecx
.zinfo:
    cmp rcx,128
    jae .zdone
    mov byte [rax+rcx],0
    inc rcx
    jmp .zinfo
.zdone:
    mov rax,[args+72]
    mov rcx,[args+56]
    mov [rax+16],rcx
    mov rcx,[args+64]
    mov [rax+24],rcx
    mov rcx,[args+96]
    mov [rax+32],rcx           ; workSize
    mov rcx,[args+88]
    mov [rax+48],rcx           ; outCap
    mov qword [hdr+80],1
    mov rbx,0x1122334455667788
    mov rbp,0x2233445566778899
    mov rdi,0x33445566778899AA
    mov rsi,0x445566778899AABB
    mov r12,0x5566778899AABBCC
    mov r13,0x66778899AABBCCDD
    mov r14,0x778899AABBCCDDEE
    mov r15,0x8899AABBCCDDEEFF
    mov rcx,[args+48]
    mov rdx,[args+40]
    mov r8,[hdr+32]
    mov r9,[args+72]
    call DecodeSvgNative
    mov [hdr],rax
    mov rax,0x1122334455667788
    cmp rbx,rax
    jne .regsbad
    mov rax,0x2233445566778899
    cmp rbp,rax
    jne .regsbad
    mov rax,0x33445566778899AA
    cmp rdi,rax
    jne .regsbad
    mov rax,0x445566778899AABB
    cmp rsi,rax
    jne .regsbad
    mov rax,0x5566778899AABBCC
    cmp r12,rax
    jne .regsbad
    mov rax,0x66778899AABBCCDD
    cmp r13,rax
    jne .regsbad
    mov rax,0x778899AABBCCDDEE
    cmp r14,rax
    jne .regsbad
    mov rax,0x8899AABBCCDDEEFF
    cmp r15,rax
    jne .regsbad
    jmp .regsok
.regsbad:
    mov qword [hdr+80],0
.regsok:
    mov rax,[args+72]
    mov eax,[rax]
    mov [hdr+8],rax
    mov rax,[args+72]
    mov eax,[rax+4]
    mov [hdr+16],rax
    mov rax,[args+72]
    mov eax,[rax+8]
    mov [hdr+24],rax
    mov rax,[args+72]
    mov eax,[rax+12]
    mov [hdr+40],rax
    mov rax,[args+72]
    mov eax,[rax+40]
    mov [hdr+48],rax
    mov rax,[args+72]
    mov rax,[rax+56]
    mov [hdr+56],rax
    mov rax,[args+72]
    mov eax,[rax+64]
    mov [hdr+64],rax
    mov rax,[args+72]
    mov eax,[rax+44]
    mov [hdr+72],rax
    mov rax,[args+72]
    mov eax,[rax+88]
    mov [hdr+88],rax           ; V84 reason subsidiary code
    mov eax,1
    mov edi,1
    lea rsi,[hdr]
    mov edx,128
    syscall
    xor edi,edi
    mov eax,60
    syscall
.fail:
    mov edi,1
    mov eax,60
    syscall
atoi:
    xor eax,eax
.loop:
    movzx edx,byte [rcx]
    test edx,edx
    jz .done
    cmp edx,'0'
    jb .done
    cmp edx,'9'
    ja .done
    imul rax,10
    lea rax,[rax+rdx-48]
    inc rcx
    jmp .loop
.done:
    ret
