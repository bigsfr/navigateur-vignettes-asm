; KiSS Cherry color CEL, no external palette or CNF evaluation.
; Native full raster; exact top-down BGRA, offsets are for scene placement
; and not added to the isolated-cell thumbnail. All other CEL types refused.
%include "kiss_cel92_header.inc"
RM_ENTRY DecodeKissCel92,42,'k'
    mov rcx,[rbp+RM_BUF]
    mov rdx,[rbp+RM_LEN]
    mov r8,rdx
    call KissCelHeader92
    test eax,eax
    jz RMFail
    mov [rbp+RM_W],rdx
    mov [rbp+RM_H],r8
    call RMCheck
    cmp eax,1
    jne RMExit
    push rsi
    push rdi
    mov rsi,[rbp+RM_BUF]
    add rsi,32
    mov rdi,[rbp+RM_OUTCUR]
    mov rcx,[rbp+RM_W]
    imul rcx,[rbp+RM_H]
    rep movsd
    pop rdi
    pop rsi
    jmp RMOk
