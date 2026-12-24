; Harnais ELF v38 : logique dragdrop.inc testee hors Windows.
; Stubs minimaux des API Win32 utilisees par dragdrop.inc, appels en
; convention Win64 (rcx,rdx,r8,r9) comme dans l'exe.
BITS 64
default rel
%define HEAP_ZERO_MEMORY 8
%define ENTRY_SIZE 384
%define E_PATH 32

global _start
global GlobalAlloc, GlobalLock, GlobalUnlock, GlobalFree
global MultiByteToWideChar, GetProcessHeap, HeapAlloc, HeapFree
global lstrcpyA, DoDragDrop, LogLine, LogFmt2
global entries, selIndex, count, scanQuiesce

section .data
pathTest db "C:\photos\chat.jpg",0
msgPass db "DRAG V38 PASS",10
msgPassLen equ $-msgPass
msgFail db "DRAG V38 FAIL",10
msgFailLen equ $-msgFail
align 8
allocFlip dq 0

section .bss
entries resb 384
selIndex resd 1
count resd 1
scanQuiesce resd 1
buf1 resb 4096
buf2 resb 4096
heapBuf resb 256
fmtEtc resb 32
medium resb 24
ppv resq 1
fetched resd 1

section .text
; --- stubs ---
GlobalAlloc:                    ; ecx=flags rdx=taille -> buffer alterne zeroe
    mov rax,[allocFlip]
    xor qword [allocFlip],1
    test rax,rax
    jnz .b2
    lea rax,[buf1]
    jmp .zero
.b2:
    lea rax,[buf2]
.zero:
    push rdi
    push rcx
    mov rdi,rax
    mov rcx,rdx
    xor eax,eax
    rep stosb
    pop rcx
    pop rdi
    test qword [allocFlip],1
    jz .ret2
    lea rax,[buf1]
    ret
.ret2:
    lea rax,[buf2]
    ret
GlobalLock:
    mov rax,rcx
    ret
GlobalUnlock:
    mov eax,1
    ret
GlobalFree:
    xor eax,eax
    ret
GetProcessHeap:
    mov eax,1
    ret
HeapAlloc:
    lea rax,[heapBuf]
    ret
HeapFree:
    mov eax,1
    ret
lstrcpyA:
    mov rax,rcx
.loop:
    mov dl,[rdx]
    mov [rcx],dl
    inc rcx
    inc rdx
    test dl,dl
    jnz .loop
    ret
LogLine:
    ret
LogFmt2:
    ret
DoDragDrop:
    mov eax,0x00040101
    ret
; MultiByteToWideChar(cp,flags,src,-1,dst,dstlen) ASCII -> UTF-16
MultiByteToWideChar:
    mov r10,[rsp+40]            ; dst (apres retour : [rsp+8+32])
    xor eax,eax
.count:
    cmp byte [r8+rax],0
    je .counted
    inc rax
    jmp .count
.counted:
    inc rax                     ; zero final inclus
    test r10,r10
    jz .ret
    xor ecx,ecx
.conv:
    movzx edx,byte [r8+rcx]
    mov [r10+rcx*2],dx
    inc rcx
    cmp rcx,rax
    jb .conv
.ret:
    ret

%include "dragdrop.inc"

section .text
; CHECK : eax doit valoir %1 sinon incrementer r15 (echecs)
%macro CHECK 1
    cmp eax,%1
    je %%ok
    inc r15
%%ok:
%endmacro

_start:
    and rsp,-16
    xor r15d,r15d

    ; --- seuil de drag ---
    xor ecx,ecx
    xor edx,edx
    call DragThresholdExceeded
    CHECK 0
    mov ecx,4
    mov edx,4
    call DragThresholdExceeded
    CHECK 0
    mov ecx,5
    xor edx,edx
    call DragThresholdExceeded
    CHECK 1
    xor ecx,ecx
    mov edx,-5
    call DragThresholdExceeded
    CHECK 1
    mov ecx,-4
    mov edx,3
    call DragThresholdExceeded
    CHECK 0
    mov ecx,-9
    mov edx,-9
    call DragThresholdExceeded
    CHECK 1

    ; --- QueryContinueDrag / GiveFeedback ---
    lea rcx,[dragDropSrc]
    mov edx,1                   ; Echap
    mov r8d,1
    call DropSrc_QueryContinueDrag
    CHECK 0x00040101
    lea rcx,[dragDropSrc]
    xor edx,edx
    xor r8d,r8d                 ; bouton relache
    call DropSrc_QueryContinueDrag
    CHECK 0x00040100
    lea rcx,[dragDropSrc]
    xor edx,edx
    mov r8d,1                   ; bouton enfonce
    call DropSrc_QueryContinueDrag
    CHECK 0
    lea rcx,[dragDropSrc]
    mov edx,1
    call DropSrc_GiveFeedback
    CHECK 0x00040102

    ; --- BuildHDrop : DROPFILES + UTF-16 + double zero ---
    lea rcx,[pathTest]
    call BuildHDrop
    test rax,rax
    jnz .built
    inc r15
    jmp .afterbuild
.built:
    mov r14,rax
    cmp dword [rax],20          ; pFiles
    je .f1
    inc r15
.f1:
    cmp dword [rax+16],1        ; fWide
    je .f2
    inc r15
.f2:
    cmp word [rax+20],'C'
    je .f3
    inc r15
.f3:
    cmp word [rax+22],':'
    je .f4
    inc r15
.f4:
    ; "C:\photos\chat.jpg" = 18 car. : zero a 20+36, double zero a 20+38
    cmp word [rax+56],0
    je .f5
    inc r15
.f5:
    cmp word [rax+58],0
    je .f6
    inc r15
.f6:
    lea rcx,[dragDataObj]
    cmp qword [rcx+24],60       ; 20 + (18+1+1)*2
    je .f7
    inc r15
.f7:
    mov [rcx+16],r14
    mov dword [rcx+8],1

    ; --- QueryGetData / GetData ---
    lea rdi,[fmtEtc]
    mov word [rdi],15
    mov qword [rdi+8],0
    mov dword [rdi+16],1
    mov dword [rdi+20],-1
    mov dword [rdi+24],1
    lea rcx,[dragDataObj]
    lea rdx,[fmtEtc]
    call DataObj_QueryGetData
    CHECK 0
    lea rdi,[fmtEtc]
    mov word [rdi],1            ; CF_TEXT refuse
    lea rcx,[dragDataObj]
    lea rdx,[fmtEtc]
    call DataObj_QueryGetData
    CHECK 0x80040064
    lea rdi,[fmtEtc]
    mov word [rdi],15
    lea rcx,[dragDataObj]
    lea rdx,[fmtEtc]
    lea r8,[medium]
    call DataObj_GetData
    CHECK 0
    cmp dword [medium],1        ; TYMED_HGLOBAL
    je .m1
    inc r15
.m1:
    mov rax,[medium+8]
    cmp rax,r14                 ; copie distincte de l'original
    jne .m2
    inc r15
.m2:
    cmp dword [rax],20
    je .m3
    inc r15
.m3:
    cmp word [rax+20],'C'
    je .m4
    inc r15
.m4:
    cmp qword [medium+16],0     ; pUnkForRelease NULL
    je .afterbuild
    inc r15
.afterbuild:

    ; --- QueryInterface ---
    lea rcx,[dragDataObj]
    lea rdx,[iidIDataObject]
    lea r8,[ppv]
    call DataObj_QueryInterface
    CHECK 0
    lea rax,[dragDataObj]
    cmp [ppv],rax
    je .q1
    inc r15
.q1:
    lea rcx,[dragDataObj]
    lea rdx,[iidIDropSource]
    lea r8,[ppv]
    call DataObj_QueryInterface
    CHECK 0x80004002
    cmp qword [ppv],0
    je .q2
    inc r15
.q2:

    ; --- EnumFormatEtc ---
    lea rcx,[dragDataObj]
    mov edx,1
    lea r8,[ppv]
    call DataObj_EnumFormatEtc
    CHECK 0
    mov r14,[ppv]
    mov rcx,r14
    mov edx,1
    lea r8,[fmtEtc]
    lea r9,[fetched]
    call EnumFmt_Next
    CHECK 0
    cmp word [fmtEtc],15
    je .e1
    inc r15
.e1:
    cmp dword [fetched],1
    je .e2
    inc r15
.e2:
    mov rcx,r14
    mov edx,1
    lea r8,[fmtEtc]
    lea r9,[fetched]
    call EnumFmt_Next
    CHECK 1                     ; S_FALSE : un seul format
    mov rcx,r14
    call EnumFmt_Reset
    CHECK 0
    mov rcx,r14
    mov edx,1
    lea r8,[fmtEtc]
    lea r9,[fetched]
    call EnumFmt_Next
    CHECK 0

    ; --- verdict ---
    test r15,r15
    jnz .fail
    mov eax,1
    mov edi,1
    lea rsi,[msgPass]
    mov edx,msgPassLen
    syscall
    xor edi,edi
    mov eax,60
    syscall
.fail:
    mov eax,1
    mov edi,1
    lea rsi,[msgFail]
    mov edx,msgFailLen
    syscall
    mov rdi,r15
    mov eax,60
    syscall
