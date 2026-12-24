; Harnais ELF Linux du decodeur JP2 v46 (jp2.inc, autre agent).
; Usage : harness_jp2 <entree> <sortie> <thumb> <outCap> <workCap> [guard]
; Sortie : en-tete 160 o = rc qword, info 128 o (INF_* decoders.inc),
;          inlen qword, outCap qword, workCap qword,
;          puis BGRA outW*outH*4 si rc=1 (borne a outCap).
; Exit 0 si E/S ok quel que soit rc decodeur (1/0/2/3/4 dans l'en-tete),
; 1 si erreur E/S du harnais. Crash/timeout = echec de test.
; Mode guard : entree, sortie BGRA et work colles a une page PROT_NONE
; apres leur fin exacte (mmap+mprotect) : toute lecture/ecriture hors
; bornes = SIGSEGV. Sans guard : mmap zero + 4 Kio de mou apres chaque
; buffer (residu type VirtualAlloc arrondi de main.asm).
; ABI visee : DecodeJp2Native(rcx=buf, rdx=len, r8d=thumb, r9=info)
;             -> eax 1 ok / 0 echec / 2 outCap / 3 workSize / 4 sans decodeur
; BudgetInit/BudgetCharge : copies conformes decoders.inc (stubs ici,
; jp2.inc ne doit pas les redefinir). INF_* definis ci-dessous.
; jp2.inc absent : assembler avec -DJP2_PATH='"stub_jp2.inc"' pour
; prouver le harnais seul (voir test_jp2.py --stub).
BITS 64
default rel

%define INF_SRCW 0
%define INF_SRCH 4
%define INF_OUTW 8
%define INF_OUTH 12
%define INF_OUTPTR 16
%define INF_WORKPTR 24
%define INF_WORKSIZE 32
%define INF_SCALE 40
%define INF_FMT 44
%define INF_OUTCAP 48
%define INF_WORKNEED 56
%define INF_DETAIL 64
%define INF_BUDGET 72
%define INF_DEADLINE 80
%define INF_DIAG0 88
%define INF_DIAG1 96
%define BUDGET_UNITS 300000000
%define BUDGET_TICKS 10000000000

section .bss
alignb 64
inbuf  resb 67108864            ; entree temporaire (64 Mio max)
info   resb 128
hdr    resb 160
inlen  resq 1
thumb  resq 1
outcap resq 1
workcap resq 1
guard  resq 1
inptr  resq 1
outptr resq 1
workptr resq 1
outpath resq 1

section .text
global _start

; --- BudgetInit(rcx=info) : copie decoders.inc, preserve sauf rax
BudgetInit:
    cmp qword [rcx+INF_BUDGET],0
    jne .done
    push rcx
    push rdx
    mov qword [rcx+INF_BUDGET],BUDGET_UNITS
    rdtsc
    shl rdx,32
    or rax,rdx
    mov rdx,BUDGET_TICKS
    add rax,rdx
    mov rcx,[rsp+8]
    mov [rcx+INF_DEADLINE],rax
    pop rdx
    pop rcx
.done:
    ret

; --- BudgetCharge(rcx=info, rdx=unites) -> eax 1/0 : copie decoders.inc
BudgetCharge:
    push rcx
    push rdx
    push r8
    push r9
    mov rax,[rcx+INF_BUDGET]
    mov r8,rax
    sub rax,rdx
    mov [rcx+INF_BUDGET],rax
    test rax,rax
    js .over
    mov r9,rax
    shr r8,20
    shr r9,20
    cmp r8,r9
    je .ok
    cmp qword [rcx+INF_DEADLINE],0
    je .ok
    mov r8,rcx
    rdtsc
    shl rdx,32
    or rax,rdx
    cmp rax,[r8+INF_DEADLINE]
    jae .over2
.ok:
    mov eax,1
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret
.over2:
    mov rcx,r8
.over:
    mov byte [rcx+INF_DETAIL],33
    xor eax,eax
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret

%ifndef JP2_PATH
%define JP2_PATH "../../jp2.inc"
%endif
%include JP2_PATH

; atoi64(rcx=chaine) -> rax
atoi64:
    xor eax,eax
.loop:
    movzx edx,byte [rcx]
    test edx,edx
    jz .done
    sub edx,48
    cmp edx,9
    ja .done
    imul rax,rax,10
    add rax,rdx
    inc rcx
    jmp .loop
.done:
    ret

; alloc_buf(rcx=taille utile) -> rax ptr (0 si echec)
; guard : fin utile = debut page PROT_NONE ; sinon debut de mmap zero.
alloc_buf:
    push rbx
    push r12
    mov r12,rcx                 ; taille utile
    mov rax,rcx
    add rax,4095
    and rax,-4096
    jnz .rounded
    mov rax,4096
.rounded:
    mov rbx,rax                 ; taille arrondie
    lea rsi,[rbx+4096]          ; + page garde / mou
    xor edi,edi
    mov edx,3                   ; PROT_READ|PROT_WRITE
    mov r10,0x22                ; MAP_PRIVATE|MAP_ANONYMOUS
    mov r8,-1
    xor r9d,r9d
    mov rax,9                   ; mmap
    syscall
    cmp rax,-4095
    jae .fail                   ; -errno
    cmp qword [guard],0
    je .plain
    lea rdi,[rax+rbx]           ; page apres la zone arrondie
    push rax
    mov esi,4096
    xor edx,edx                 ; PROT_NONE
    mov rax,10                  ; mprotect
    syscall
    pop rax
    add rax,rbx
    sub rax,r12                 ; fin utile collee a la garde
    pop r12
    pop rbx
    ret
.plain:
    pop r12
    pop rbx
    ret
.fail:
    xor eax,eax
    pop r12
    pop rbx
    ret

_start:
    mov rax,[rsp]
    cmp rax,6
    jb .fail
    mov r12,[rsp+16]            ; entree
    mov rax,[rsp+24]
    mov [outpath],rax
    mov rcx,[rsp+32]
    call atoi64
    mov [thumb],rax
    mov rcx,[rsp+40]
    call atoi64
    mov [outcap],rax
    mov rcx,[rsp+48]
    call atoi64
    mov [workcap],rax
    mov qword [guard],0
    cmp qword [rsp],7
    jb .noguardarg
    mov rax,[rsp+56]
    cmp dword [rax],'guar'
    jne .noguardarg
    mov qword [guard],1
.noguardarg:
    ; lecture entree dans inbuf
    mov rax,2                   ; open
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
    mov rax,0                   ; read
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
    mov [inlen],rbp
    mov rax,3                   ; close
    mov rdi,rbx
    syscall
    ; buffers (guard ou non)
    mov rcx,rbp
    call alloc_buf
    test rax,rax
    jz .fail
    mov [inptr],rax
    mov rcx,[outcap]
    call alloc_buf
    test rax,rax
    jz .fail
    mov [outptr],rax
    mov rcx,[workcap]
    call alloc_buf
    test rax,rax
    jz .fail
    mov [workptr],rax
    ; copie entree vers buffer (eventuellement garde)
    mov rsi,rbp
    lea rdi,[inbuf]
    mov rdx,[inptr]
    xor ecx,ecx
.copy:
    cmp rcx,rsi
    jae .copied
    mov al,[rdi+rcx]
    mov [rdx+rcx],al
    inc rcx
    jmp .copy
.copied:
    ; info zero (bss) + pointeurs/caps ; budget 0 -> BudgetInit decodeur
    lea rax,[info]
    mov rcx,[outptr]
    mov [rax+INF_OUTPTR],rcx
    mov rcx,[workptr]
    mov [rax+INF_WORKPTR],rcx
    mov rcx,[workcap]
    mov [rax+INF_WORKSIZE],rcx
    mov rcx,[outcap]
    mov [rax+INF_OUTCAP],rcx
    ; appel decodeur, ABI Win64
    mov rcx,[inptr]
    mov rdx,[inlen]
    mov r8,[thumb]
    lea r9,[info]
    call DecodeJp2Native
    movsxd rax,eax
    mov [hdr],rax               ; rc
    lea rsi,[info]
    lea rdi,[hdr+8]
    mov ecx,128
.copyinfo:
    dec ecx
    mov al,[rsi+rcx]
    mov [rdi+rcx],al
    test ecx,ecx
    jnz .copyinfo
    mov rax,[inlen]
    mov [hdr+136],rax
    mov rax,[outcap]
    mov [hdr+144],rax
    mov rax,[workcap]
    mov [hdr+152],rax
    ; sortie
    mov rax,2
    mov rdi,[outpath]
    mov esi,0x241               ; O_WRONLY|O_CREAT|O_TRUNC
    mov edx,0x1A4
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    mov rax,1                   ; write en-tete
    mov rdi,rbx
    lea rsi,[hdr]
    mov rdx,160
    syscall
    cmp rax,160
    jne .fail
    cmp qword [hdr],1
    jne .close
    lea rax,[info]
    mov eax,[rax+INF_OUTW]
    lea rcx,[info]
    mov ecx,[rcx+INF_OUTH]
    imul rax,rcx
    shl rax,2                   ; octets BGRA annonces
    cmp rax,[outcap]
    jbe .pixok
    mov rax,[outcap]            ; decodeur menteur : borne, python signale
.pixok:
    test rax,rax
    jz .close
    mov rdx,rax
    mov rax,1
    mov rdi,rbx
    mov rsi,[outptr]
    syscall
.close:
    mov rax,3
    mov rdi,rbx
    syscall
    xor edi,edi
    mov rax,60                  ; exit 0
    syscall
.fail:
    mov edi,1
    mov rax,60
    syscall
